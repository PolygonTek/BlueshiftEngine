#include "../Fullscreen/FullscreenTriangle.hlsli"
#include "../ShaderInterop.h"
#include "SkyViewLUT.hlsli"
#include "TransmittanceLUT.hlsli"

#define ATMOSPHERE_SKY_ROOT_SIGNATURE "RootFlags(0), CBV(b0), CBV(b1), " \
    "DescriptorTable(SRV(t0, numDescriptors=2)), " \
    "StaticSampler(s0, addressU=TEXTURE_ADDRESS_CLAMP, addressV=TEXTURE_ADDRESS_CLAMP, addressW=TEXTURE_ADDRESS_CLAMP, filter=FILTER_MIN_MAG_MIP_LINEAR)"

cbuffer CameraCB : register(b0) {
    CameraConstants cameraConstants;
}

cbuffer AtmosphereSkyCB : register(b1) {
    AtmosphereSkyRenderParams skyRenderParams;
}

Texture2D<float4> transmittanceLUT : register(t0);
Texture2D<float4> skyViewLUT : register(t1);
SamplerState linearClamp : register(s0);

[RootSignature(ATMOSPHERE_SKY_ROOT_SIGNATURE)]
float4 VSMain(uint vertexID : SV_VertexID) : SV_POSITION {
    float4 position = GetFullscreenTriangleVertex(vertexID);
    position.z = cameraConstants.depthClearValue;
    return position;
}

// 매우 밝은 태양 원반이 FP16 scene color 에서 Inf 가 되지 않도록 색 비율을 유지하여 제한한다.
// 32-bit 렌더 타겟에서는 maxSceneLuminance 를 FLT_MAX 로 지정하여 물리 luminance 를 유지할 수 있다.
float3 LimitSkyLuminance(float3 rgb) {
    const float peak = max(max(rgb.r, rgb.g), rgb.b);
    return rgb * min(1.0f, skyRenderParams.maxSceneLuminance / max(peak, 1.0e-20f));
}

[RootSignature(ATMOSPHERE_SKY_ROOT_SIGNATURE)]
float4 PSMain(float4 position : SV_POSITION) : SV_TARGET {
    const float2 uv = position.xy * cameraConstants.renderSizeRcp;

    // 현재 픽셀에 대한 viewDir 를 계산하고, skyViewLUT 에서 viewDir 방향의 대기 스카이 색을 샘플링한다.
    const float3 viewDir = cameraConstants.GetWorldRayDirection(uv);
    const float3 luminance = SampleSkyViewLuminance(skyViewLUT, linearClamp, skyRenderParams.skyView, skyRenderParams.planetUp, viewDir, skyRenderParams.sunDirection, skyRenderParams.sunIlluminance);
    float3 color = LimitSkyLuminance(luminance);

    // 모든 픽셀에 동일한 조건으로 분기하여 원반이 꺼져 있으면 fwidth 를 포함한 coverage 계산을 생략한다.
    [branch]
    if (skyRenderParams.sunLuminanceScale > 0.0f) {
        // 현재 픽셀에 대한 viewDir 이 태양 원반의 중심과 얼마나 떨어져 있는지를 단위 구 위에서 계산한다.
        const float chord = length(viewDir - skyRenderParams.sunDirection);

        // 주변 픽셀의 chord 변화량으로 태양 원반 경계의 안티앨리어싱 폭을 정한다.
        const float edgeWidth = max(fwidth(chord), 1.0e-6f);

        // 1 -> 0 으로 경계에서 부드럽게 변하는 값
        const float coverage = 1.0f - smoothstep(skyRenderParams.sunChordRadius - edgeWidth * 0.5f, skyRenderParams.sunChordRadius + edgeWidth * 0.5f, chord);

        // 태양 원반이 보이는 픽셀에서 태양 색을 더한다.
        if (coverage > 0.0f) {
            // 태양의 illuminance 와 viewDir 에서 태양 방향으로 광선이 대기를 통과할 때의 대기 투과율을 곱하여 태양 원반의 색을 계산한다.
            const float mu = dot(skyRenderParams.planetUp, viewDir);
            const float3 transmittance = SampleTransmittanceToSun(transmittanceLUT, linearClamp, skyRenderParams.skyView.atmosphere, skyRenderParams.skyView.transmittanceLut, skyRenderParams.skyView.viewRadius, mu);
            const float3 sunColor = skyRenderParams.sunIlluminance * skyRenderParams.sunLuminanceScale * transmittance;

            color += LimitSkyLuminance(sunColor) * coverage;
        }
    }
    return float4(LimitSkyLuminance(color), 1.0f);
}

