#include "../Fullscreen/FullscreenTriangle.hlsli"
#include "../ShaderInterop.h"
#include "SkyViewLUT.hlsli"
#include "TransmittanceLUT.hlsli"

#define ATMOSPHERE_SKY_ROOT_SIGNATURE "RootFlags(0), CBV(b0), CBV(b1), " \
    "DescriptorTable(SRV(t0, numDescriptors=4)), " \
    "StaticSampler(s0, addressU=TEXTURE_ADDRESS_CLAMP, addressV=TEXTURE_ADDRESS_CLAMP, addressW=TEXTURE_ADDRESS_CLAMP, filter=FILTER_MIN_MAG_MIP_LINEAR), " \
    "StaticSampler(s1, addressU=TEXTURE_ADDRESS_WRAP, addressV=TEXTURE_ADDRESS_CLAMP, addressW=TEXTURE_ADDRESS_CLAMP, filter=FILTER_MIN_MAG_MIP_LINEAR)"

cbuffer CameraCB : register(b0) {
    CameraConstants cameraConstants;
}

cbuffer AtmosphereSkyCB : register(b1) {
    SkyRenderParams skyRenderParams;
}

Texture2D<float4> transmittanceLUT : register(t0);
Texture2D<float4> skyViewLUT[AtmosphereMaxLights] : register(t1);
Texture2D<float4> nightSkyTexture : register(t3);
SamplerState linearClamp : register(s0);
SamplerState nightSkySampler : register(s1);

[RootSignature(ATMOSPHERE_SKY_ROOT_SIGNATURE)]
float4 VSMain(uint vertexID : SV_VertexID) : SV_POSITION {
    float4 position = GetFullscreenTriangleVertex(vertexID);
    position.z = cameraConstants.depthClearValue;
    return position;
}

// 밝은 천체 원반과 별이 FP16 scene color 에서 Inf 가 되지 않도록 색 비율을 유지하여 제한한다.
// 32-bit 렌더 타겟에서는 maxSceneLuminance 를 FLT_MAX 로 지정하여 물리 luminance 를 유지할 수 있다.
float3 LimitSkyLuminance(float3 rgb, float scale = 1.0f) {
    const float peak = max(max(rgb.r, rgb.g), rgb.b);
    // 큰 EV 에서 RGB 곱셈이 먼저 오버플로하지 않도록 배율을 제한한 뒤 적용한다.
    return rgb * min(scale, skyRenderParams.maxSceneLuminance / max(peak, FLT_MIN));
}

// 천구 로컬 단위 방향 dir 에서 대기를 통과한 밤하늘 휘도를 구한다.
bool SampleNightSkyLuminance(Texture2D<float4> nightSkyTexture, SamplerState nightSkySampler, float3 dir, float3 transmittance, out float3 luminance) {
    // 지표면 차폐로 분기하기 전에 파노라마 UV 의 미분값을 구한다.
    float2 uvDx, uvDy;
    const float2 uv = DirectionToEquirectangularUVGrad(dir, uvDx, uvDy);

    [branch]
    if (any(transmittance != 0.0f)) {
        luminance = nightSkyTexture.SampleGrad(nightSkySampler, uv, uvDx, uvDy).rgb * transmittance;
        return true;
    }
    luminance = 0.0f;
    return false;
}

[RootSignature(ATMOSPHERE_SKY_ROOT_SIGNATURE)]
float4 PSMain(float4 position : SV_POSITION) : SV_TARGET {
    const float2 uv = position.xy * cameraConstants.renderSizeRcp;
    const float3 viewDir = cameraConstants.GetWorldRayDirection(uv);
    float mu = clamp(dot(skyRenderParams.planetUp, viewDir), -1.0f, 1.0f);
    const float3 viewHorizontal = viewDir - mu * skyRenderParams.planetUp;

    // 시선 방향이 대기 진입점과 교차한다면, r, mu 를 대기 진입점 기준으로 변환한다.
    float r = skyRenderParams.viewRadius;
    const float topRadius = skyRenderParams.atmosphere.topRadius;
    bool hitsAtmosphere = true;
    if (r > topRadius) {
        const float minDistanceToCenter = r * length(viewHorizontal);
        hitsAtmosphere = AtmosphereMoveToEntry(topRadius, minDistanceToCenter, r, mu);
    }

    TransmittanceLUTParams lut = (TransmittanceLUTParams)0;
    lut.sizeRcp = skyRenderParams.transmittanceLutSizeRcp;

    const bool drawNightSky = skyRenderParams.nightSkyLuminanceScale > 0.0f;

    float3 transmittance = 1.0f;
    float3 nightSkyLuminance = 0.0f;

    // 대기 상단까지의 투과율이 적용된 밤하늘 휘도를 구한다.
    [branch]
    if (drawNightSky) {
        [branch]
        if (hitsAtmosphere) {
            transmittance = SampleTransmittanceToTop(transmittanceLUT, linearClamp, skyRenderParams.atmosphere, lut, r, mu);
        }

        const float3 dir = mul((float3x3)skyRenderParams.nightSkyWorldToLocalMatrix, viewDir);
        float3 luminance;
        if (SampleNightSkyLuminance(nightSkyTexture, nightSkySampler, dir, transmittance, luminance)) {
            nightSkyLuminance = LimitSkyLuminance(luminance, skyRenderParams.nightSkyLuminanceScale);
        }
    }

    // 하늘에 라이트가 없다면 밤하늘 휘도만 반환한다.
    if (skyRenderParams.lightMask == 0) {
        return float4(nightSkyLuminance, 1.0f);
    }

    const bool hitsGround = mu < 0.0f && mu <= skyRenderParams.horizonCosine;
    const float v = hitsAtmosphere ? SkyViewLUTCoordV(skyRenderParams, mu, hitsGround) : 0.0f;
    float3 color = 0.0f;

    [unroll]
    for (uint i = 0; i < AtmosphereMaxLights; ++i) {
        [branch]
        if (!(skyRenderParams.lightMask & (1u << i))) {
            continue;
        }

        const AtmosphereDiskLight disk = skyRenderParams.diskLights[i];

        // skyViewLUT 에서 viewDir 방향의 대기 스카이 색을 샘플링하여 색을 더한다.
        [branch]
        if (hitsAtmosphere) {
            color += SampleSkyViewLuminance(skyViewLUT[i], linearClamp, skyRenderParams, disk, viewHorizontal, v);
        }

        [branch]
        if (disk.illuminanceToLuminanceScale > 0.0f) {
            // 현재 픽셀에 대한 viewDir 이 천체 원반의 중심과 얼마나 떨어져 있는지를 단위 구 위에서 계산한다.
            const float chord = length(viewDir - disk.direction);

            // 주변 픽셀의 chord 변화량으로 천체 원반 경계의 안티앨리어싱 폭을 정한다.
            const float edgeHalfWidth = max(fwidth(chord), 1.0e-6f) * 0.5f;

            // 1 -> 0 으로 경계에서 부드럽게 변하는 값
            const float coverage = 1.0f - smoothstep(disk.chordRadius - edgeHalfWidth, disk.chordRadius + edgeHalfWidth, chord);

            // 밤하늘이 없으면 원반이 보이는 픽셀에서만 투과율을 조회한다.
            if (coverage > 0.0f) {
                if (!drawNightSky && hitsAtmosphere) {
                    transmittance = SampleTransmittanceToTop(transmittanceLUT, linearClamp, skyRenderParams.atmosphere, lut, r, mu);
                }

                // 천체의 illuminance 와 viewDir 에서 천체 방향으로 광선이 대기를 통과할 때의 대기 투과율을 곱하여 천체 원반의 색을 계산한다.
                const float3 diskIlluminance = disk.illuminance * transmittance;
                color += LimitSkyLuminance(diskIlluminance, disk.illuminanceToLuminanceScale) * coverage;

                // 원반은 그 뒤의 별만 가린다. 대기 산란광은 그대로 유지한다.
                nightSkyLuminance *= 1.0f - coverage;
            }
        }
    }

    return float4(LimitSkyLuminance(color + nightSkyLuminance), 1.0f);
}
