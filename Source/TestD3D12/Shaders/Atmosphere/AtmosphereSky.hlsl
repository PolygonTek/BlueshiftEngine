#include "../Fullscreen/FullscreenTriangle.hlsli"
#include "../ShaderInterop.h"
#include "SkyViewLUT.hlsli"
#include "TransmittanceLUT.hlsli"

#define ATMOSPHERE_SKY_ROOT_SIGNATURE "RootFlags(0), CBV(b0), CBV(b1), " \
    "DescriptorTable(SRV(t0, numDescriptors=3)), " \
    "StaticSampler(s0, addressU=TEXTURE_ADDRESS_CLAMP, addressV=TEXTURE_ADDRESS_CLAMP, addressW=TEXTURE_ADDRESS_CLAMP, filter=FILTER_MIN_MAG_MIP_LINEAR)"

cbuffer CameraCB : register(b0) {
    CameraConstants cameraConstants;
}

cbuffer AtmosphereSkyCB : register(b1) {
    AtmosphereSkyRenderParams skyRenderParams;
}

Texture2D<float4> transmittanceLUT : register(t0);
Texture2D<float4> skyViewLUT[AtmosphereMaxLights] : register(t1);
SamplerState linearClamp : register(s0);

[RootSignature(ATMOSPHERE_SKY_ROOT_SIGNATURE)]
float4 VSMain(uint vertexID : SV_VertexID) : SV_POSITION {
    float4 position = GetFullscreenTriangleVertex(vertexID);
    position.z = cameraConstants.depthClearValue;
    return position;
}

// 매우 밝은 천체 원반이 FP16 scene color 에서 Inf 가 되지 않도록 색 비율을 유지하여 제한한다.
// 32-bit 렌더 타겟에서는 maxSceneLuminance 를 FLT_MAX 로 지정하여 물리 luminance 를 유지할 수 있다.
float3 LimitSkyLuminance(float3 rgb, float scale = 1.0f) {
    const float peak = max(max(rgb.r, rgb.g), rgb.b);
    // 큰 원반 EV 에서 RGB 곱셈이 먼저 오버플로하지 않도록 배율을 제한한 뒤 적용한다.
    return rgb * min(scale, skyRenderParams.maxSceneLuminance / max(peak, FLT_MIN));
}

[RootSignature(ATMOSPHERE_SKY_ROOT_SIGNATURE)]
float4 PSMain(float4 position : SV_POSITION) : SV_TARGET {
    const float2 uv = position.xy * cameraConstants.renderSizeRcp;
    const float3 viewDir = cameraConstants.GetWorldRayDirection(uv);
    const float mu = clamp(dot(skyRenderParams.planetUp, viewDir), -1.0f, 1.0f);
    const bool hitsGround = mu < 0.0f && mu <= skyRenderParams.horizonCosine;
    const float v = SkyViewLUTCoordV(skyRenderParams, mu, hitsGround);
    const float3 viewHorizontal = viewDir - mu * skyRenderParams.planetUp;

    float3 color = 0.0f;

    [unroll]
    for (uint i = 0; i < AtmosphereMaxLights; ++i) {
        [branch]
        if (!(skyRenderParams.lightMask & (1u << i))) {
            continue;
        }

        const AtmosphereDiskLight light = skyRenderParams.lights[i];

        // skyViewLUT 에서 viewDir 방향의 대기 스카이 색을 샘플링하여 색을 더한다.
        color += SampleSkyViewLuminance(skyViewLUT[i], linearClamp, skyRenderParams, light, viewHorizontal, v);

        [branch]
        if (light.luminanceScale > 0.0f) {
            // 현재 픽셀에 대한 viewDir 이 천체 원반의 중심과 얼마나 떨어져 있는지를 단위 구 위에서 계산한다.
            const float chord = length(viewDir - light.direction);

            // 주변 픽셀의 chord 변화량으로 천체 원반 경계의 안티앨리어싱 폭을 정한다.
            const float edgeHalfWidth = max(fwidth(chord), 1.0e-6f) * 0.5f;

            // 1 -> 0 으로 경계에서 부드럽게 변하는 값
            const float coverage = 1.0f - smoothstep(light.chordRadius - edgeHalfWidth, light.chordRadius + edgeHalfWidth, chord);

            // 천체 원반이 보이는 픽셀에서 천체 색을 더한다.
            if (coverage > 0.0f) {
                // 천체의 illuminance 와 viewDir 에서 천체 방향으로 광선이 대기를 통과할 때의 대기 투과율을 곱하여 천체 원반의 색을 계산한다.
                const float3 transmittance = SampleTransmittanceToTop(transmittanceLUT, linearClamp, skyRenderParams.atmosphere, skyRenderParams.transmittanceLUT, skyRenderParams.viewRadius, mu);
                const float3 diskIlluminance = light.illuminance * transmittance;

                color += LimitSkyLuminance(diskIlluminance, light.luminanceScale) * coverage;
            }
        }
    }

    return float4(LimitSkyLuminance(color), 1.0f);
}
