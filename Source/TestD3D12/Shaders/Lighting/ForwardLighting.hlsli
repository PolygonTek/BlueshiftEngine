#ifndef __FORWARD_LIGHTING_HLSLI__
#define __FORWARD_LIGHTING_HLSLI__

#include "../ShaderInterop.h"
#include "LightCullingCommon.hlsli"
#include "LightAttenuation.hlsli"
#include "AtmosphericLight.hlsli"
#include "ShadowLibrary.hlsli"
#include "../PBR/StandardBRDF.hlsli"

float2 CalcPointLightProjectionUV(ShaderPointLight pointLight, float3 worldPos) {
    const float4 position = float4(worldPos, 1.0f);
    return float2(dot(pointLight.worldToProjectionU, position), dot(pointLight.worldToProjectionV, position));
}

float3 EvaluatePointLight(ShaderPointLight pointLight, inout ShadowSamplingContext shadowSampling, float3 worldPos, in ShadingParams shading) {
    const float3 lightVector = pointLight.origin - worldPos;
    const float lightDistanceSquared = dot(lightVector, lightVector);
    if (lightDistanceSquared <= FLT_MIN) {
        return 0.0f;
    }

    const float attenuation = CalcLightDistanceAttenuation(lightDistanceSquared, pointLight.invRadiusSquared);
    if (attenuation <= 0.0f) {
        return 0.0f;
    }

    const float3 lightDir = lightVector * rsqrt(lightDistanceSquared);
    const float3 lighting = pointLight.intensityRGB * attenuation * EvaluateStandardDirectBRDF(shading, lightDir);
    // 기여가 없는 픽셀의 shadow 테이블/PCF 접근은 생략한다. 그림자 좌표는 depth 기록 당시의 광원 위치로 계산한다.
    [branch]
    if (!any(lighting > 0.0f)) {
        return lighting;
    }
    return lighting * SamplePointShadowVisibility(pointLight.shadowIndexAndFlags & ShaderLocalShadowIndexMask, shadowSampling, worldPos, lightDir);
}

float3 EvaluateSpotLight(ShaderSpotLight spotLight, inout ShadowSamplingContext shadowSampling, float3 worldPos, in ShadingParams shading) {
    const float3 lightVector = spotLight.origin - worldPos;
    const float lightDistanceSquared = dot(lightVector, lightVector);
    if (lightDistanceSquared <= FLT_MIN) {
        return 0.0f;
    }

    const float distanceAttenuation = CalcLightDistanceAttenuation(lightDistanceSquared, spotLight.invRadiusSquared);
    if (distanceAttenuation <= 0.0f) {
        return 0.0f;
    }

    const float3 lightDir = lightVector * rsqrt(lightDistanceSquared);
    const float cosTheta = dot(spotLight.direction, -lightDir);
    const float angularAttenuation = CalcSpotLightAngularAttenuation(cosTheta, spotLight.cosOuterCone, spotLight.invCosConeDifference);
    if (angularAttenuation <= 0.0f) {
        return 0.0f;
    }

    const float3 lighting = spotLight.intensityRGB * (distanceAttenuation * angularAttenuation) * EvaluateStandardDirectBRDF(shading, lightDir);
    // 감쇠나 BRDF 로 기여가 사라진 픽셀에서는 shadow 테이블과 PCF 샘플링을 생략한다.
    [branch]
    if (!any(lighting > 0.0f)) {
        return lighting;
    }
    return lighting * SampleSpotShadowVisibility(spotLight.shadowIndexAndFlags & ShaderLocalShadowIndexMask, shadowSampling, worldPos, lightDir);
}

float3 EvaluateDirectionalLight(ShaderDirectionalLight directionalLight, float3 worldPos, in ShadingParams shading) {
    const float3 lightDir = -directionalLight.direction;
    const float3 intensityRGB = GetDirectionalLightIlluminance(directionalLight, worldPos);
    return intensityRGB * EvaluateStandardDirectBRDF(shading, lightDir);
}

float3 EvaluateShaderLight(uint packedLightRef, inout ShadowSamplingContext shadowSampling, float3 worldPos, in ShadingParams shading) {
    const uint lightType = packedLightRef & ShaderLightType::Mask;
    const uint lightTypeIndex = packedLightRef >> ShaderLightType::BitCount;

    if (lightType == ShaderLightType::Point) {
        const ShaderPointLight pointLight = GetShaderPointLightTable(frameConstants.shaderPointLightTableIndex)[lightTypeIndex];
        return EvaluatePointLight(pointLight, shadowSampling, worldPos, shading);
    }

    if (lightType == ShaderLightType::Spot) {
        const ShaderSpotLight spotLight = GetShaderSpotLightTable(frameConstants.shaderSpotLightTableIndex)[lightTypeIndex];
        return EvaluateSpotLight(spotLight, shadowSampling, worldPos, shading);
    }

    return 0.0f;
}

#if SHADER_LIGHT_USE_WAVE_OPS
// 모든 Wave 가 같은 lightRef 만 읽는다면 Wave 당 한번만 읽는다.
uint LoadWaveShaderLightRef(uint lightIndex) {
    uint packedLightRef = 0;
    if (WaveIsFirstLane()) {
        packedLightRef = GetShaderLightRefTable(frameConstants.shaderLightRefTableIndex)[cameraConstants.lightCullingLightRefTableOffset + lightIndex].packedLightRef;
    }
    return WaveReadLaneFirst(packedLightRef);
}
#endif

float3 EvaluateDirectLighting(inout ShadowSamplingContext shadowSampling, float depth, float3 worldPos, in ShadingParams shading) {
#if SHADER_LIGHT_USE_WAVE_OPS
    // Helper lane 은 wave 연산에 참여하지 않으므로 wave 결과에 의존하는 반복문에서 제외한다.
    if (IsHelperLane()) {
        return 0.0f;
    }
#endif

    const uint2 pixelCoord = shadowSampling.pixelCoord;
    float3 directLighting = 0.0f;
    [loop]
    for (uint i = 0; i < cameraConstants.GetDirectionalLightCount(); ++i) {
        const ShadowVisibility visibility = i == cameraConstants.shadowedDirectionalLightIndex ? SampleDirectionalShadowVisibility(shadowSampling, worldPos) : 1.0f;
        directLighting += visibility * EvaluateDirectionalLight(cameraConstants.directionalLights[i], worldPos, shading);
    }

#if SHADER_LIGHT_USE_WAVE_OPS
    const bool useZBin = (cameraConstants.flags & ShaderCameraFlag::UseLightZBin) != 0;
    ShaderLightIterator lightIterator = BeginShaderLightIteration(pixelCoord, depth, useZBin, true);

    const bool hasLights = lightIterator.nextWordIndex < lightIterator.endWordIndex;

    // 모든 lane 이 동일한 반복을 수행하도록 각 lane 의 light mask word 범위를 모두 포함하는 Wave 단위 반복 범위를 구한다.
    const uint laneFirstWordIndex = hasLights ? lightIterator.nextWordIndex : 0xFFFFFFFFu;
    const uint laneEndWordIndex = hasLights ? lightIterator.endWordIndex : 0;
    const uint waveFirstWordIndex = WaveActiveMin(laneFirstWordIndex);
    const uint waveEndWordIndex = WaveActiveMax(laneEndWordIndex);

    [loop]
    for (uint wordIndex = waveFirstWordIndex; wordIndex < waveEndWordIndex; ++wordIndex) {
        // 모든 lane 의 light mask 를 합친다.
        const uint laneLightMask = LoadShaderLightMask(lightIterator, wordIndex, true);
        uint waveLightMask = WaveActiveBitOr(laneLightMask);

        [loop]
        while (waveLightMask != 0) {
            const uint bitIndex = firstbitlow(waveLightMask);
            const uint lightBit = 1u << bitIndex;
            const uint lightIndex = (wordIndex << ShaderLightWordShift) + bitIndex;
            const uint packedLightRef = LoadWaveShaderLightRef(lightIndex);

            // 현재 lane 의 tile 및 Z-bin 에 포함된 light 만 실제로 계산한다.
            if ((laneLightMask & lightBit) != 0) {
                directLighting += EvaluateShaderLight(packedLightRef, shadowSampling, worldPos, shading);
            }

            waveLightMask &= ~lightBit;
        }
    }

    return directLighting;
#else
    const bool useZBin = (cameraConstants.flags & ShaderCameraFlag::UseLightZBin) != 0;
    ShaderLightIterator lightIterator = BeginShaderLightIteration(pixelCoord, depth, useZBin, false);
    ShaderLightRef shaderLightRef;

    [loop]
    while (NextShaderLight(lightIterator, shaderLightRef)) {
        directLighting += EvaluateShaderLight(shaderLightRef.packedLightRef, shadowSampling, worldPos, shading);
    }

    return directLighting;
#endif
}

#endif // __FORWARD_LIGHTING_HLSLI__
