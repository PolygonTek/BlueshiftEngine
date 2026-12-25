#ifndef __OCEAN_SURFACE_COMMON_HLSLI__
#define __OCEAN_SURFACE_COMMON_HLSLI__

#include "../ShaderInterop.h"
#include "OceanInterop.h"
#include "../Common.hlsli"
#include "OceanFieldCommon.hlsli"
#include "../GeometryClipmap.hlsli"
#include "../BindlessResources.hlsli"
#include "../SurfaceOutput.hlsli"
#include "../PBR/BRDFLibrary.hlsli"
#include "../PBR/SpecularAA.hlsli"

#define OCEAN_ROOT_SIGNATURE ROOT_SIGNATURE_GRAPHICS_ROOT_FLAGS \
    ROOT_SIGNATURE_BINDLESS_DESCRIPTOR_TABLES \
    "CBV(b0), " \
    "CBV(b1), " \
    "CBV(b2), " \
    "RootConstants(num32BitConstants=1, b3), " \
    "SRV(t0), " \
    "DescriptorTable(SRV(t1, numDescriptors = 5)), " \
    ROOT_SIGNATURE_COMMON_STATIC_SAMPLERS

DECLARE_COMMON_STATIC_SAMPLERS

cbuffer FrameCB : register(b0) {
    FrameConstants frameConstants;
};

cbuffer CameraCB : register(b1) {
    CameraConstants cameraConstants;
};

cbuffer OceanSurfaceCB : register(b2) {
    OceanSurfaceParams oceanSurfaceParams;
};

cbuffer OceanSurfaceDrawCB : register(b3) {
    uint oceanSurfacePatchInstanceOffset;
};

StructuredBuffer<GeometryClipmapPatch> surfacePatchInstances : register(t0);
Texture2DArray<float4> displacementAndDerivativeMap : register(t1);
Texture2DArray<float> foamHistoryMap : register(t2);
Texture2D<float4> foamDetailMap : register(t3);
Texture2D<float4> sceneColorTexture : register(t4);
Texture2D<float> sceneDepthTexture : register(t5);

#if !defined(OCEAN_PREPASS) || defined(OUTPUT_NORMAL) || defined(OUTPUT_ROUGHNESS)
    #define OCEAN_USE_SURFACE_INPUT 1
#else
    #define OCEAN_USE_SURFACE_INPUT 0
#endif

static const float OceanCascadeLodThreshold = 0.05f;

struct PSInput {
    float4 position : SV_POSITION;
#if OCEAN_USE_SURFACE_INPUT
    float3 worldPos : TEXCOORD0;
    float2 samplePositionXY : TEXCOORD1;
#endif
#ifdef OUTPUT_VELOCITY
    float4 currUnjitteredClipPos : TEXCOORD2;
    float4 prevUnjitteredClipPos : TEXCOORD3;
#endif
};

float GetCascadePatchSize(uint cascadeIndex) {
    return oceanSurfaceParams.cascadePatchSizes[cascadeIndex];
}

// 카메라 거리에 따라 각 cascade 의 기여도를 smoothstep 곡선으로 감쇠한다.
float4 GetOceanCascadeLodWeights(float viewDistance) {
    const float4 fadeStartDistances = oceanSurfaceParams.cascadePatchSizes * oceanSurfaceParams.cascadeFadeScale;
    const float4 fadeFactors = (viewDistance - fadeStartDistances) / fadeStartDistances;
    return 1.0f - smoothstep(0.0f, 1.0f, fadeFactors);
}

// 각 cascade 의 displacement 맵을 정점 해상도에 맞는 mip 에서 샘플링하여 합성한다.
float3 SampleOceanDisplacement(float2 worldPositionXY, float4 cascadeLodWeights, float vertexMipLevelOffset) {
    float3 displacement = 0.0f;

    [unroll]
    for (uint cascadeIndex = 0; cascadeIndex < OceanMaxCascadeCount; ++cascadeIndex) {
        [branch]
        if (cascadeIndex >= oceanSurfaceParams.cascadeCount) {
            break;
        }
        const float cascadeLodWeight = cascadeLodWeights[cascadeIndex];

        if (cascadeLodWeight > OceanCascadeLodThreshold) {
            const float2 uv = worldPositionXY / GetCascadePatchSize(cascadeIndex);
            const float displacementSlice = float(2u * cascadeIndex);
            const float mipLevel = oceanSurfaceParams.cascadeVertexMipLevels[cascadeIndex] + vertexMipLevelOffset;
            displacement += displacementAndDerivativeMap.SampleLevel(linearWrapSampler, float3(uv, displacementSlice), mipLevel).xyz * cascadeLodWeight;
        }
    }
    return displacement * oceanSurfaceParams.displacementScale;
}

// geometry clipmap 은 XY 와 전환 규칙만 제공하고 ocean 이 XYZ 변위와 필터링을 평가한다.
float3 SampleOceanClipmapPosition(float2 positionXY, uint level) {
    const float3 basePosition = float3(positionXY, oceanSurfaceParams.surfaceHeight);
    const float viewDistance = length(cameraConstants.cameraOrigin - basePosition);
    const float4 cascadeLodWeights = GetOceanCascadeLodWeights(viewDistance);
    return basePosition + SampleOceanDisplacement(positionXY, cascadeLodWeights, float(level));
}

[RootSignature(OCEAN_ROOT_SIGNATURE)]
PSInput VSMain(uint vertexID : SV_VertexID, uint instanceID : SV_InstanceID) {
    PSInput result;

    const GeometryClipmapPatch patch = surfacePatchInstances[oceanSurfacePatchInstanceOffset + instanceID];
    const GeometryClipmapVertex vertex = GetGeometryClipmapVertex(vertexID, patch, cameraConstants.cameraOrigin.xy);
    float2 samplePositionXY;
    float3 worldPos;

    // 전환 구간 밖은 한 번만 샘플링한다. 경계에서는 parent 와 같은 좌표/mip/거리 가중치를 사용한다.
    [branch]
    if (vertex.morph <= 0.0f) {
        samplePositionXY = vertex.position;
        worldPos = SampleOceanClipmapPosition(vertex.position, patch.level);
    } else if (vertex.morph >= 1.0f) {
        samplePositionXY = vertex.parentPosition;
        worldPos = SampleOceanClipmapPosition(vertex.parentPosition, patch.level + 1u);
    } else {
        const float3 finePosition = SampleOceanClipmapPosition(vertex.position, patch.level);
        const float3 parentPosition = SampleOceanClipmapPosition(vertex.parentPosition, patch.level + 1u);
        worldPos = MorphGeometryClipmapPosition(finePosition, parentPosition, vertex.morph);
        samplePositionXY = lerp(vertex.position, vertex.parentPosition, vertex.morph);
    }
    const float4 worldPosition4 = float4(worldPos, 1.0f);

    // 변위가 적용된 world position 과 surface sampling 좌표를 pixel shader 로 전달한다.
    result.position = mul(cameraConstants.viewProjMatrix, worldPosition4);
#if OCEAN_USE_SURFACE_INPUT
    result.worldPos = worldPos;
    result.samplePositionXY = samplePositionXY;
#endif

#ifdef OUTPUT_VELOCITY
    // 이전 displacement texture 는 보존하지 않으므로 우선 카메라 이동에 의한 velocity 만 기록한다.
    result.currUnjitteredClipPos = mul(cameraConstants.unjitteredViewProjMatrix, worldPosition4);
    result.prevUnjitteredClipPos = mul(cameraConstants.prevUnjitteredViewProjMatrix, worldPosition4);
#endif
    return result;
}

#if OCEAN_USE_SURFACE_INPUT
struct OceanSurfaceInput {
    float3 viewDir;
    float viewDistance;
    float3 normal;
    float roughness;
    float jacobian;
    float foamHistoryComplement;
};

// Main 과 Prepass 가 같은 displacement derivative, 양면 normal, Specular AA 를 사용한다.
OceanSurfaceInput PrepareOceanSurfaceInput(PSInput input, bool isFrontFace) {
    const bool showFoamHistory = (oceanSurfaceParams.surfaceOptions & OceanSurfaceFlag::FoamHistoryVisible) != 0u;
    const float3 viewVector = cameraConstants.cameraOrigin - input.worldPos;
    const float viewDistance = length(viewVector);
    const float4 cascadeLodWeights = GetOceanCascadeLodWeights(viewDistance);
    float Dxdy = 0.0f;
    float4 derivatives = 0.0f;
    float foamHistoryComplement = 1.0f;

    // 활성 cascade 의 displacement derivative 와 foam history 를 pixel 단위로 합성한다.
    [unroll]
    for (uint cascadeIndex = 0; cascadeIndex < OceanMaxCascadeCount; ++cascadeIndex) {
        [branch]
        if (cascadeIndex >= oceanSurfaceParams.cascadeCount) {
            break;
        }

        const float cascadeLodWeight = cascadeLodWeights[cascadeIndex];
        if (cascadeLodWeight > OceanCascadeLodThreshold) {
            const float2 uv = input.samplePositionXY / GetCascadePatchSize(cascadeIndex);
            const float displacementSlice = float(2u * cascadeIndex);
            const float derivativeSlice = displacementSlice + 1.0f;

            Dxdy += displacementAndDerivativeMap.Sample(linearWrapSampler, float3(uv, displacementSlice)).w * cascadeLodWeight;
            derivatives += displacementAndDerivativeMap.Sample(linearWrapSampler, float3(uv, derivativeSlice)) * cascadeLodWeight;

            if (showFoamHistory) {
                const float cascadeFoam = saturate(foamHistoryMap.Sample(linearWrapSampler, float3(uv, float(cascadeIndex))));
                foamHistoryComplement *= 1.0f - cascadeFoam * cascadeLodWeight;
            }
        }
    }

    Dxdy *= oceanSurfaceParams.displacementScale;
    derivatives *= oceanSurfaceParams.displacementScale;

    // 합성한 derivative 로 geometric normal 을 복원하고 정규화 전의 Jacobian 을 흰 파봉에 사용한다.
    float jacobian;
    const float3 geometricNormal = CalculateOceanSurfaceNormal(Dxdy, derivatives, jacobian);

    // 직교 투영은 평행한 시선을 사용한다. 원근 투영은 LOD 용으로 구한 거리를 재사용한다.
    const float3 V = cameraConstants.IsOrthogonal() ? -cameraConstants.cameraForward : viewVector / max(viewDistance, 0.0001f);
    float3 normal = geometricNormal * (isFrontFace ? 1.0f : -1.0f);

    // 시선에 수직인 성분을 유지하고 카메라 반대쪽을 향하는 성분만 뒤집는다.
    if (dot(normal, V) < 0.0f) {
        normal = reflect(normal, V);
    }

    float specularRoughness = clamp(oceanSurfaceParams.roughness, MinRoughness, 1.0f);
    if ((cameraConstants.flags & ShaderCameraFlag::UseSpecularAA) != 0u) {
        specularRoughness = ApplySpecularAA(specularRoughness, ComputeSpecularAAKernelRoughness(geometricNormal, frameConstants.specularAAVariance, frameConstants.specularAALimit));
    }

    OceanSurfaceInput surface;
    surface.viewDir = V;
    surface.viewDistance = viewDistance;
    surface.normal = normal;
    surface.roughness = specularRoughness;
    surface.jacobian = jacobian;
    surface.foamHistoryComplement = foamHistoryComplement;
    return surface;
}

#endif // OCEAN_USE_SURFACE_INPUT

#endif // __OCEAN_SURFACE_COMMON_HLSLI__
