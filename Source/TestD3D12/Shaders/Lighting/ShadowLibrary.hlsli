#ifndef __SHADOW_LIBRARY_HLSLI__
#define __SHADOW_LIBRARY_HLSLI__

#include "../ShaderInterop.h"
#include "../STBN.hlsli"

#ifndef SHADOW_MAP_QUALITY
#define SHADOW_MAP_QUALITY 2
#endif

// r_shadowMapRotationUseTexture 의 global define. 0 = 고정 seed 해시, 1 = STBN 방향 텍스처.
#ifndef USE_SHADOW_ROTATION_TEXTURE
#define USE_SHADOW_ROTATION_TEXTURE 0
#endif

// 0: Off, 1: Visibility, 2: Coverage.
#ifndef DEBUG_CASCADED_SHADOW_MAP
#define DEBUG_CASCADED_SHADOW_MAP 0
#endif

// Q3 회전은 최초 샘플링 때 계산해 모든 shadow light 에 재사용한다.
// CSM 전환은 프록셀 좌표와 별도 히스토리를 쓸 수 있으므로 PCF 회전과 분리한다.
struct ShadowSamplingContext {
    uint2 pixelCoord;
    uint3 csmNoiseCoord; // 표면은 (pixelCoord, 0), 안개는 프록셀 XYZ
    uint csmNoiseFrameIndex;
#ifdef USE_SHADOW_RECEIVER_NORMAL_BIAS
    float3 receiverNormal; // geometric world normal.
#endif
#if SHADOW_MAP_QUALITY == 3
    float2 rotationCosSin;
    bool hasRotation;
#endif
};

ShadowSamplingContext InitShadowSamplingContext(uint2 pixelCoord, uint3 csmNoiseCoord, uint csmNoiseFrameIndex) {
    ShadowSamplingContext context = (ShadowSamplingContext)0;
    context.pixelCoord = pixelCoord;
    context.csmNoiseCoord = csmNoiseCoord;
    context.csmNoiseFrameIndex = csmNoiseFrameIndex;
    return context;
}

ShadowSamplingContext InitShadowSamplingContext(uint2 pixelCoord, uint csmNoiseFrameIndex) {
    return InitShadowSamplingContext(pixelCoord, uint3(pixelCoord, 0u), csmNoiseFrameIndex);
}

uint GetShadowNoiseFrameIndex() {
    // TAA 를 사용하지 않는 카메라는 0 번 슬라이스로 고정한다.
    return (cameraConstants.flags & ShaderCameraFlag::UseTAA) != 0u ? frameConstants.frameCount : 0u;
}

#if SHADOW_MAP_QUALITY == 3
#include "../Random.hlsli"

static const float4 poissonDisk16[8] = {
    float4(-0.763426298f, -0.323406895f, +0.766319366f, -0.623135770f),
    float4(-0.076328428f, -0.753192720f, +0.279561064f, +0.238163504f),
    float4(-0.742249744f, +0.370939623f, -0.660848598f, -0.712457854f),
    float4(-0.310207847f, +0.224297952f, +0.790030467f, +0.613067582f),
    float4(+0.359203912f, -0.790250544f, +0.435542438f, -0.383922411f),
    float4(-0.214735562f, -0.339508324f, +0.641830388f, +0.154710194f),
    float4(-0.196030554f, +0.808038824f, -0.659760394f, +0.741026087f),
    float4(+0.161954823f, +0.637323276f, +0.116563631f, -0.114275248f)
};

float4 GetShadowRotationMatrix(uint2 pixelCoord) {
#if USE_SHADOW_ROTATION_TEXTURE
    const float2 cs = ReadSTBNUnitVec2(GetTexture2DArray(frameConstants.stbnUnitVec2TextureIndex), pixelCoord, GetShadowNoiseFrameIndex());
    return float4(cs.x, -cs.y, cs.y, cs.x); // column-major rotation matrix
#else
    // STBN 회전 옵션을 끈 경우 전체 픽셀 좌표와 고정 seed 로 타일 반복 및 프레임마다 바뀌는 노이즈를 피한다.
    const uint h = Hash(pixelCoord.x ^ Hash(pixelCoord.y ^ 23119u));
    const float angle = TWO_PI * UintToUniform01(h);
    float s, c;
    sincos(angle, s, c);
    return float4(c, -s, s, c); // column-major rotation matrix
#endif
}

float4 GetShadowRotationMatrix(inout ShadowSamplingContext context) {
    [branch]
    if (!context.hasRotation) {
        context.rotationCosSin = GetShadowRotationMatrix(context.pixelCoord).xz;
        context.hasRotation = true;
    }
    const float2 cs = context.rotationCosSin;
    return float4(cs.x, -cs.y, cs.y, cs.x); // column-major rotation matrix
}
#endif

float SampleShadowMap_Q0(Texture2D<float> shadowMap, float3 shadowCoord) {
    return shadowMap.SampleCmpLevelZero(shadowComparisonGSampler, shadowCoord.xy, shadowCoord.z);
}

float SampleShadowMap_Q1(Texture2D<float> shadowMap, float3 shadowCoord, float2 filterOffset) {
    float shadowSum = shadowMap.SampleCmpLevelZero(shadowComparisonGSampler, shadowCoord.xy, shadowCoord.z);
    shadowSum += shadowMap.SampleCmpLevelZero(shadowComparisonGSampler, shadowCoord.xy + float2(0.0f, filterOffset.y), shadowCoord.z);
    shadowSum += shadowMap.SampleCmpLevelZero(shadowComparisonGSampler, shadowCoord.xy + float2(0.0f, -filterOffset.y), shadowCoord.z);
    shadowSum += shadowMap.SampleCmpLevelZero(shadowComparisonGSampler, shadowCoord.xy + float2(filterOffset.x, 0.0f), shadowCoord.z);
    shadowSum += shadowMap.SampleCmpLevelZero(shadowComparisonGSampler, shadowCoord.xy + float2(-filterOffset.x, 0.0f), shadowCoord.z);
    return shadowSum * 0.2f;
}

float SampleShadowMap_Q2(Texture2D<float> shadowMap, float3 shadowCoord, float2 filterOffset) {
    float shadowSum = 0.0f;
    [unroll]
    for (int y = -1; y <= 1; ++y) {
        [unroll]
        for (int x = -1; x <= 1; ++x) {
            shadowSum += shadowMap.SampleCmpLevelZero(shadowComparisonGSampler, shadowCoord.xy + float2(x, y) * filterOffset, shadowCoord.z);
        }
    }
    return shadowSum * (1.0f / 9.0f);
}

#if SHADOW_MAP_QUALITY == 3
float SampleShadowMap_Q3(Texture2D<float> shadowMap, float3 shadowCoord, float2 filterOffset, float4 rotMat) {
    float shadowSum = 0.0f;
    [unroll]
    for (int i = 0; i < 8; ++i) {
        const float4 kernel = poissonDisk16[i];
        const float4 rotated = rotMat.xyzw * kernel.xxww + rotMat.zwxy * kernel.yyzz;
        shadowSum += shadowMap.SampleCmpLevelZero(shadowComparisonGSampler, shadowCoord.xy + filterOffset * rotated.xy, shadowCoord.z);
        shadowSum += shadowMap.SampleCmpLevelZero(shadowComparisonGSampler, shadowCoord.xy + filterOffset * rotated.zw, shadowCoord.z);
    }
    return shadowSum * 0.0625f;
}
#endif

#if SHADOW_MAP_QUALITY == 3
float SampleShadowMap(Texture2D<float> shadowMap, float3 shadowCoord, float2 texelSize, float filterRadius, float4 rotMat) {
    return SampleShadowMap_Q3(shadowMap, shadowCoord, texelSize * filterRadius, rotMat);
}
#else
float SampleShadowMap(Texture2D<float> shadowMap, float3 shadowCoord, float2 texelSize) {
#if SHADOW_MAP_QUALITY == 2
    return SampleShadowMap_Q2(shadowMap, shadowCoord, texelSize);
#elif SHADOW_MAP_QUALITY == 1
    return SampleShadowMap_Q1(shadowMap, shadowCoord, texelSize);
#else
    return SampleShadowMap_Q0(shadowMap, shadowCoord);
#endif
}
#endif

#ifdef USE_SHADOW_RECEIVER_NORMAL_BIAS
// 표면이 광원을 정면으로 볼 때는 이동하지 않고, 빛이 비스듬히 입사할수록 법선 방향으로 더 멀리 옮긴다.
float3 CalcLocalShadowNormalOffset(float3 normal, float3 lightDir, float forwardDistance, float normalBias) {
    const float facing = 1.0f - saturate(dot(normal, lightDir));
    return normal * (normalBias * forwardDistance * facing);
}
#endif

float SampleSpotShadowVisibility(uint shadowIndex, inout ShadowSamplingContext shadowSampling, float3 worldPos, float3 lightDir) {
    const ShaderShadowAtlasData atlas = cameraConstants.shadowAtlas;
    [branch]
    if (shadowIndex >= atlas.numShadows) {
        return 1.0f;
    }

    const ShaderLocalShadow shadow = GetShaderLocalShadowTable(frameConstants.shaderLocalShadowTableIndex)[atlas.shadowTableOffset + shadowIndex];
    [branch]
    if (shadow.numShadowViews != 1 || shadow.firstShadowView >= atlas.numShadowViews) {
        return 1.0f;
    }

    const ShaderLocalShadowView view = GetShaderLocalShadowViewTable(frameConstants.shaderLocalShadowViewTableIndex)[atlas.shadowViewTableOffset + shadow.firstShadowView];
    float4 projectedPosition = mul(view.worldToShadowCoordMatrix, float4(worldPos, 1.0f));

    // Border 는 필터를 위한 caster 영역이다. Bias 적용 전 위치로 조명 영역과 near/far 를 검사한다.
    const float border = shadow.normalizedBorder * projectedPosition.w;
    if (projectedPosition.w <= 0.0f || any(projectedPosition.xy < border) || any(projectedPosition.xy > projectedPosition.w - border) ||
        projectedPosition.z < 0.0f || projectedPosition.z > projectedPosition.w) {
        return 1.0f;
    }

#ifdef USE_SHADOW_RECEIVER_NORMAL_BIAS
    const float3 offsetWS = CalcLocalShadowNormalOffset(shadowSampling.receiverNormal, lightDir, projectedPosition.w, shadow.receiverNormalBias);
    projectedPosition += mul(view.worldToShadowCoordMatrix, float4(offsetWS, 0.0f));
    if (projectedPosition.w <= 0.0f) {
        return 1.0f;
    }
#endif

#ifdef USE_SHADOW_RECEIVER_CONSTANT_BIAS
    projectedPosition.z += shadow.receiverConstantBias;
#endif

    float3 shadowCoord = projectedPosition.xyz / projectedPosition.w;
#ifdef USE_SHADOW_RECEIVER_NORMAL_BIAS
    shadowCoord.xy = clamp(shadowCoord.xy, shadow.normalizedBorder, 1.0f - shadow.normalizedBorder);
#endif
    shadowCoord.z = saturate(shadowCoord.z);

    const float3 atlasCoord = float3(shadowCoord.xy * view.atlasScaleBias.xy + view.atlasScaleBias.zw, shadowCoord.z);
    Texture2D<float> shadowMap = GetTexture2DFloat(atlas.textureIndex);
#if SHADOW_MAP_QUALITY == 3
    const float4 rotMat = GetShadowRotationMatrix(shadowSampling);
    return SampleShadowMap(shadowMap, atlasCoord, atlas.texelSize, shadow.filterRadius, rotMat);
#else
    return SampleShadowMap(shadowMap, atlasCoord, atlas.texelSize);
#endif
}

// 입력은 법선 오프셋을 적용한 worldPos - lightOrigin 이다. Normalize 나 광원 회전을 적용하지 않는다.
// 면 경계에서 절댓값이 같으면 X, Y, Z 순서로 선택한다. 광원 원점에서는 유효한 면이 없다.
uint SelectPointShadowFace(float3 lightToReceiver) {
    const float3 magnitude = abs(lightToReceiver);
    if (max(max(magnitude.x, magnitude.y), magnitude.z) == 0.0f) {
        return ShaderPointShadowFace::Invalid;
    }
    if (magnitude.x >= magnitude.y && magnitude.x >= magnitude.z) {
        return lightToReceiver.x >= 0.0f ? ShaderPointShadowFace::PositiveX : ShaderPointShadowFace::NegativeX;
    }
    if (magnitude.y >= magnitude.z) {
        return lightToReceiver.y >= 0.0f ? ShaderPointShadowFace::PositiveY : ShaderPointShadowFace::NegativeY;
    }
    return lightToReceiver.z >= 0.0f ? ShaderPointShadowFace::PositiveZ : ShaderPointShadowFace::NegativeZ;
}

// CubeMapFaceToViewAxis + reverse-Z 90 도 투영 + tile UV 변환과 같은 좌표를 만든다.
// Atlas 는 최종 Y 반전 blit 없이 기록하므로 Cubemap.hlsli 의 cubemap UV 와 세로 방향이 반대다.
// facePosition 은 (right, down, forward). Depth 는 radial distance 가 아닌 forward distance 로 비교한다.
// normalizedBorder = borderTexels / tileResolution.
// depthScaleBias = (A, B), A = -near / (far - near), B = -far * A.
// 0 < near < far 인 유한한 원근 투영이며 bias 적용 전 near 에서 depth 1, far 에서 0 이다.
// 유효 90도 영역은 [border, 1-border] 이며 렌더링 FOV 는 border 만큼 확장한다.
// 반환값은 (tileU, tileV, depth). 잘못된 면/뒤쪽 점은 depth -1 로 반환하며 near/far 밖 depth 를 clamp 하지 않는다.
// @param faceIndex 6 개의 shadow map 면 중 샘플링할 면의 인덱스
// @param lightToReceiver 광원 위치에서 receiver 위치까지의 월드 공간 벡터
// @param normalizedBorder shadow map 타일의 한쪽 border 크기를 UV 단위로 정규화한 값
// @param depthScaleBias 선택한 면의 전방 거리 d 를 reverse-Z depth 로 변환하기 위한 원근 투영 계수
// @param receiverConstantBias receiver 의 비교 깊이에 적용하는 constant bias
float3 CalcPointShadowFaceCoord(uint faceIndex, float3 lightToReceiver, float normalizedBorder, float2 depthScaleBias, float receiverConstantBias) {
    float3 facePosition;
    switch (faceIndex) {
    case ShaderPointShadowFace::PositiveX:
        facePosition = float3(-lightToReceiver.z, lightToReceiver.y, lightToReceiver.x);
        break;
    case ShaderPointShadowFace::NegativeX:
        facePosition = float3(lightToReceiver.z, lightToReceiver.y, -lightToReceiver.x);
        break;
    case ShaderPointShadowFace::PositiveY:
        facePosition = float3(lightToReceiver.x, -lightToReceiver.z, lightToReceiver.y);
        break;
    case ShaderPointShadowFace::NegativeY:
        facePosition = float3(lightToReceiver.x, lightToReceiver.z, -lightToReceiver.y);
        break;
    case ShaderPointShadowFace::PositiveZ:
        facePosition = float3(lightToReceiver.x, lightToReceiver.y, lightToReceiver.z);
        break;
    case ShaderPointShadowFace::NegativeZ:
        facePosition = float3(-lightToReceiver.x, lightToReceiver.y, -lightToReceiver.z);
        break;
    default:
        return float3(0.5f, 0.5f, -1.0f);
    }

    if (facePosition.z <= 0.0f) {
        return float3(0.5f, 0.5f, -1.0f);
    }
    const float invFaceDistance = rcp(facePosition.z);
    const float2 tileUV = facePosition.xy * ((0.5f - normalizedBorder) * invFaceDistance) + 0.5f;
    const float depth = depthScaleBias.x + (depthScaleBias.y + receiverConstantBias) * invFaceDistance;
    return float3(tileUV, depth);
}

float SamplePointShadowVisibility(uint shadowIndex, inout ShadowSamplingContext shadowSampling, float3 worldPos, float3 lightDir) {
    const ShaderShadowAtlasData atlas = cameraConstants.shadowAtlas;
    [branch]
    if (shadowIndex >= atlas.numShadows) {
        return 1.0f;
    }

    const ShaderLocalShadow shadow = GetShaderLocalShadowTable(frameConstants.shaderLocalShadowTableIndex)[atlas.shadowTableOffset + shadowIndex];
    // 6면 전체가 등록된 경우에만 view 테이블에 접근한다.
    [branch]
    if (shadow.numShadowViews != 6 || shadow.firstShadowView >= atlas.numShadowViews || atlas.numShadowViews - shadow.firstShadowView < 6) {
        return 1.0f;
    }

    // 조명은 현재 광원 위치를 사용하지만, 유지 중인 depth 는 기록 당시의 위치와 투영 계수로 읽는다.
    float3 lightToReceiver = worldPos - shadow.pointOrigin;

    // Bias 적용 전 면의 전방 거리로 near/far 를 검사한다. 면 경계에서도 texel 크기는 연속이다.
    const float3 magnitude = abs(lightToReceiver);
    const float faceDistance = max(max(magnitude.x, magnitude.y), magnitude.z);
    const float clipDepth = shadow.depthScaleBias.x * faceDistance + shadow.depthScaleBias.y;
    if (clipDepth < 0.0f || clipDepth > faceDistance) {
        return 1.0f;
    }

#ifdef USE_SHADOW_RECEIVER_NORMAL_BIAS
    lightToReceiver += CalcLocalShadowNormalOffset(shadowSampling.receiverNormal, lightDir, faceDistance, shadow.receiverNormalBias);
#endif
    const uint faceIndex = SelectPointShadowFace(lightToReceiver);
    if (faceIndex == ShaderPointShadowFace::Invalid) {
        return 1.0f;
    }

#ifdef USE_SHADOW_RECEIVER_CONSTANT_BIAS
    const float receiverConstantBias = shadow.receiverConstantBias;
#else
    const float receiverConstantBias = 0.0f;
#endif

    // 선택한 면의 UV 는 원래 90 도 영역인 [border, 1 - border] 안에 들어간다.
    const float3 shadowCoord = CalcPointShadowFaceCoord(faceIndex, lightToReceiver, shadow.normalizedBorder, shadow.depthScaleBias, receiverConstantBias);
    if (shadowCoord.z < 0.0f || shadowCoord.z > 1.0f) {
        return 1.0f;
    }

    // Point 는 월드 축 좌표에서 UV/depth 를 직접 계산하므로 view 행렬은 읽지 않는다.
    const float4 atlasScaleBias = GetShaderLocalShadowViewTable(frameConstants.shaderLocalShadowViewTableIndex)[atlas.shadowViewTableOffset + shadow.firstShadowView + faceIndex].atlasScaleBias;
    const float3 atlasCoord = float3(shadowCoord.xy * atlasScaleBias.xy + atlasScaleBias.zw, shadowCoord.z);
    Texture2D<float> shadowMap = GetTexture2DFloat(atlas.textureIndex);
#if SHADOW_MAP_QUALITY == 3
    const float4 rotMat = GetShadowRotationMatrix(shadowSampling);
    return SampleShadowMap(shadowMap, atlasCoord, atlas.texelSize, shadow.filterRadius, rotMat);
#else
    return SampleShadowMap(shadowMap, atlasCoord, atlas.texelSize);
#endif
}

float SampleShadowMapArray_Q0(Texture2DArray<float> shadowMap, float3 shadowCoord, uint textureSlice) {
    return shadowMap.SampleCmpLevelZero(shadowComparisonGSampler, float3(shadowCoord.xy, textureSlice), shadowCoord.z);
}

float SampleShadowMapArray_Q1(Texture2DArray<float> shadowMap, float3 shadowCoord, uint textureSlice, float2 filterOffset) {
    float shadowSum = shadowMap.SampleCmpLevelZero(shadowComparisonGSampler, float3(shadowCoord.xy, textureSlice), shadowCoord.z);
    shadowSum += shadowMap.SampleCmpLevelZero(shadowComparisonGSampler, float3(shadowCoord.xy + float2(0.0f, filterOffset.y), textureSlice), shadowCoord.z);
    shadowSum += shadowMap.SampleCmpLevelZero(shadowComparisonGSampler, float3(shadowCoord.xy + float2(0.0f, -filterOffset.y), textureSlice), shadowCoord.z);
    shadowSum += shadowMap.SampleCmpLevelZero(shadowComparisonGSampler, float3(shadowCoord.xy + float2(filterOffset.x, 0.0f), textureSlice), shadowCoord.z);
    shadowSum += shadowMap.SampleCmpLevelZero(shadowComparisonGSampler, float3(shadowCoord.xy + float2(-filterOffset.x, 0.0f), textureSlice), shadowCoord.z);
    return shadowSum * 0.2f;
}

float SampleShadowMapArray_Q2(Texture2DArray<float> shadowMap, float3 shadowCoord, uint textureSlice, float2 filterOffset) {
    float shadowSum = 0.0f;
    [unroll]
    for (int y = -1; y <= 1; ++y) {
        [unroll]
        for (int x = -1; x <= 1; ++x) {
            shadowSum += shadowMap.SampleCmpLevelZero(shadowComparisonGSampler, float3(shadowCoord.xy + float2(x, y) * filterOffset, textureSlice), shadowCoord.z);
        }
    }
    return shadowSum * (1.0f / 9.0f);
}

#if SHADOW_MAP_QUALITY == 3
float SampleShadowMapArray_Q3(Texture2DArray<float> shadowMap, float3 shadowCoord, uint textureSlice, float2 filterOffset, float4 rotMat) {
    float shadowSum = 0.0f;
    [unroll]
    for (int i = 0; i < 8; ++i) {
        const float4 kernel = poissonDisk16[i];
        const float4 rotated = rotMat.xyzw * kernel.xxww + rotMat.zwxy * kernel.yyzz;
        shadowSum += shadowMap.SampleCmpLevelZero(shadowComparisonGSampler, float3(shadowCoord.xy + filterOffset * rotated.xy, textureSlice), shadowCoord.z);
        shadowSum += shadowMap.SampleCmpLevelZero(shadowComparisonGSampler, float3(shadowCoord.xy + filterOffset * rotated.zw, textureSlice), shadowCoord.z);
    }
    return shadowSum * 0.0625f;
}
#endif

#if SHADOW_MAP_QUALITY == 3
float SampleShadowMapArray(Texture2DArray<float> shadowMap, float3 shadowCoord, uint textureSlice, float2 texelSize, float filterRadius, float4 rotMat) {
    return SampleShadowMapArray_Q3(shadowMap, shadowCoord, textureSlice, texelSize * filterRadius, rotMat);
}
#else
float SampleShadowMapArray(Texture2DArray<float> shadowMap, float3 shadowCoord, uint textureSlice, float2 texelSize) {
#if SHADOW_MAP_QUALITY == 2
    return SampleShadowMapArray_Q2(shadowMap, shadowCoord, textureSlice, texelSize);
#elif SHADOW_MAP_QUALITY == 1
    return SampleShadowMapArray_Q1(shadowMap, shadowCoord, textureSlice, texelSize);
#else
    return SampleShadowMapArray_Q0(shadowMap, shadowCoord, textureSlice);
#endif
}
#endif

// cascade 의 유효 영역을 구성하는 6개 경계면 중 가장 가까운 면까지의 정규화 거리를 구한다. 음수라면 영역 밖이다.
float CalcShadowMapCoverageMargin(float normalizedBorder, float3 shadowCoord) {
    float3 margins = min(shadowCoord, 1.0f - shadowCoord);
    margins.xy -= normalizedBorder;
    margins.z *= 1.0f - 2.0f * normalizedBorder; // Z 경계에도 XY 와 같은 비율의 normalizedBorder 를 적용한다.
    return min(min(margins.x, margins.y), margins.z);
}

struct ShadowMapCascade {
    uint index;           // 이 cascade 가 사용하는 shadow map 배열의 슬라이스 번호
    float3 coord;         // XY 는 shadow map UV 좌표, Z 는 constant bias 적용 전 깊이
    float coverageMargin; // cascade 의 유효 영역을 구성하는 6개 경계면 중 가장 가까운 면까지의 정규화 거리
};

// worldPos 가 유효 XYZ 영역에 속하는 첫 cascade 를 firstCascadeIndex 부터 찾아서 index, shadow map 좌표, coverageMargin 을 함께 가져온다.
bool FindShadowMapCascade(ShaderCSMData csm, float3 worldPos, uint firstCascadeIndex, out ShadowMapCascade cascade) {
    cascade = (ShadowMapCascade)0;

    [unroll(ShaderCSMCascadeMaxCount)]
    for (uint candidateIndex = 0; candidateIndex < csm.cascadeCount; candidateIndex++) {
        if (candidateIndex < firstCascadeIndex) {
            continue;
        }

        // 표면과 VFog 가 같은 경계를 사용하도록 bias 적용 전 깊이로 cascade 와 blend 영역을 결정한다.
        const float3 candidateCoord = mul(csm.worldToShadowCoordMatrices[candidateIndex], float4(worldPos, 1.0f));
        const float coverageMargin = CalcShadowMapCoverageMargin(csm.normalizedBorder, candidateCoord);
        if (coverageMargin < 0.0f) {
            continue;
        }

        cascade.index = candidateIndex;
        cascade.coord = candidateCoord;
        cascade.coverageMargin = coverageMargin;
        return true;
    }

    return false;
}

#if DEBUG_CASCADED_SHADOW_MAP == 2
typedef float3 ShadowVisibility;
static const float3 CSMCoverageOutsideColor = float3(1.0f, 0.02f, 0.02f);
#else
typedef float ShadowVisibility;
#endif

// context.csmNoiseCoord 기반으로 STBN 를 읽어 0~1 사이의 psuedo random 값을 반환한다.
float GetCSMTransitionNoise(ShadowSamplingContext context) {
    // context.csmNoiseCoord 는 VFog 에서만 (froxelX, froxelY, froxelZ) 이고, 나머지 경로에서는 (pixelX, pixelY, 0) 이다.
    const uint z = context.csmNoiseCoord.z;
    // 같은 XY 위치의 프록셀이 깊이에 관계없이 같은 노이즈를 읽는 것을 피하려고 Z 에 따라 STBN 샘플 위치를 옮긴다.
    // 128x128 타일에서 Y 를 73 텍셀씩 옮기면 128 개의 행을 모두 거친 뒤 처음 행으로 돌아온다.
    // X 오프셋은 (Z * 193) / 2 의 소수점을 버린 값이므로 96 텍셀과 97 텍셀씩 번갈아 증가한다.
    // 128 슬라이스 뒤에는 Y 가 같아도 X 가 64 텍셀 어긋나므로, 256 개 슬라이스가 모두 다른 위치를 읽는다.
    const uint2 noiseCoord = context.csmNoiseCoord.xy + uint2((z * 193u) >> 1u, z * 73u);
    const float noise = ReadSTBNScalar(GetTexture2DArray(frameConstants.stbnScalarTextureIndex), noiseCoord, context.csmNoiseFrameIndex);
    // R8 UNORM 값을 각 구간의 중심으로 옮겨 가중치 0 과 1 에서 선택이 확정되도록 한다.
    return (noise * 255.0f + 0.5f) * (1.0f / 256.0f);
}

// 지정한 cascade 의 shadow map 을 품질 설정에 따라 샘플링해 visibility 를 구한다.
ShadowVisibility SampleSingleCascade(Texture2DArray<float> shadowMapArray, ShaderCSMData csm, inout ShadowSamplingContext shadowSampling, ShadowMapCascade cascade) {
#ifdef USE_SHADOW_RECEIVER_CONSTANT_BIAS
    cascade.coord.z = saturate(cascade.coord.z + csm.cascadeConstantBias[cascade.index]);
#endif

#if SHADOW_MAP_QUALITY == 3
    const float4 rotMat = GetShadowRotationMatrix(shadowSampling);
    const float shadowFactor = SampleShadowMapArray(shadowMapArray, cascade.coord, cascade.index, csm.texelSize.xx, csm.cascadeFilterRadii[cascade.index], rotMat);
#else
    const float shadowFactor = SampleShadowMapArray(shadowMapArray, cascade.coord, cascade.index, csm.texelSize.xx);
#endif

#if DEBUG_CASCADED_SHADOW_MAP == 2
    static const float3 cascadeDebugColors[ShaderCSMCascadeMaxCount] = {
        float3(0.00f, 0.75f, 1.00f), // Cyan
        float3(0.05f, 1.00f, 0.00f), // Green
        float3(1.00f, 0.85f, 0.00f), // Yellow
        float3(0.65f, 0.00f, 1.00f)  // Violet
    };
    // 그림자 안에서도 cascade 색을 식별할 수 있도록 최소 밝기를 유지한다.
    return cascadeDebugColors[cascade.index] * lerp(0.25f, 1.0f, shadowFactor);
#else
    return shadowFactor;
#endif
}

// worldPos 를 포함하는 cascade 를 찾고, transition 영역에서는 두 visibility 를 보간하거나 디더링으로 cascade 하나를 선택한다.
ShadowVisibility SampleCascadedShadowMap(ShaderCSMData csm, inout ShadowSamplingContext shadowSampling, float3 worldPos) {
    ShadowMapCascade cascade;
    if (!FindShadowMapCascade(csm, worldPos, 0, cascade)) {
#if DEBUG_CASCADED_SHADOW_MAP == 2
        return CSMCoverageOutsideColor;
#else
        return 1.0f;
#endif
    }

    // transition 영역에서 coverageMargin 이 blendWidth 에서 0 으로 줄어들면 next cascade 의 가중치 blendAlpha 는 0 에서 1 로 증가한다.
    const float blendAlpha = csm.invBlendWidth > 0.0f ? saturate(1.0f - cascade.coverageMargin * csm.invBlendWidth) : 0.0f;

    bool blendCascades = false;
    ShadowMapCascade nextCascade = (ShadowMapCascade)0;
    [branch]
    if (cascade.index + 1 < csm.cascadeCount && blendAlpha > 0.0f) {
        if (FindShadowMapCascade(csm, worldPos, cascade.index + 1, nextCascade)) {
            [branch]
            if ((cameraConstants.flags & ShaderCameraFlag::UseDitheredCSM) != 0u) {
                // cascade transition 영역에서 STBN 값을 blendAlpha 와 비교해 샘플링할 cascade 하나를 확률적으로 선택한다.
                const float noise = GetCSMTransitionNoise(shadowSampling);
                [flatten]
                if (noise < blendAlpha) {
                    cascade = nextCascade;
                }
            } else {
                blendCascades = true;
            }
        }
    }

#ifdef USE_SHADOW_RECEIVER_NORMAL_BIAS
    [branch]
    if (csm.cascade0NormalBiasWS > 0.0f) {
        const float3 normal = shadowSampling.receiverNormal;
        const float3 lightDir = cameraConstants.directionalLights[cameraConstants.shadowedDirectionalLightIndex].direction;
        const float facing = 1.0f - saturate(dot(normal, lightDir)); // 광원을 등진 면에서만 오프셋을 줄인다.

        // 모든 cascade 의 광원 축과 해상도가 같아 texel 단위 이동은 같은 UV 오프셋이 된다.
        const float3x4 matrix0 = csm.worldToShadowCoordMatrices[0];
        const float2 offsetUV = float2(dot(matrix0[0].xyz, normal), dot(matrix0[1].xyz, normal)) * (csm.cascade0NormalBiasWS * facing);
        cascade.coord.xy = clamp(cascade.coord.xy + offsetUV, csm.normalizedBorder, 1.0f - csm.normalizedBorder);
        if (blendCascades) {
            nextCascade.coord.xy = clamp(nextCascade.coord.xy + offsetUV, csm.normalizedBorder, 1.0f - csm.normalizedBorder);
        }
    }
#endif

    Texture2DArray<float> shadowMapArray = GetTexture2DArrayFloat(csm.textureIndex);
    ShadowVisibility shadowVisibility = SampleSingleCascade(shadowMapArray, csm, shadowSampling, cascade);
    [branch]
    if (blendCascades) {
        const ShadowVisibility nextVisibility = SampleSingleCascade(shadowMapArray, csm, shadowSampling, nextCascade);
        shadowVisibility = lerp(shadowVisibility, nextVisibility, blendAlpha);
    }
    return shadowVisibility;
}

// directional light 의 CSM visibility 를 구하고, 카메라 전방 깊이가 최대 그림자 거리에 가까워질수록 그림자를 옅게 한다.
ShadowVisibility SampleDirectionalShadowVisibility(inout ShadowSamplingContext shadowSampling, float3 worldPos) {
    if (cameraConstants.csm.cascadeCount == 0) {
#if DEBUG_CASCADED_SHADOW_MAP == 2
        return float3(0.25f, 0.25f, 0.25f);
#else
        return 1.0f;
#endif
    }

#if DEBUG_CASCADED_SHADOW_MAP == 2
    const ShadowVisibility outsideVisibility = CSMCoverageOutsideColor;
#else
    const ShadowVisibility outsideVisibility = 1.0f;
#endif

    const ShaderCSMData csm = cameraConstants.csm;
    const float viewDistance = dot(worldPos - cameraConstants.cameraOrigin, cameraConstants.cameraForward);
    const float farFade = saturate((viewDistance - csm.farFadeStart) * csm.invFarFadeRange);
    if (farFade >= 1.0f) {
        return outsideVisibility;
    }

    const ShadowVisibility shadowVisibility = SampleCascadedShadowMap(csm, shadowSampling, worldPos);
    return lerp(shadowVisibility, outsideVisibility, farFade);
}

// pixelCoord 로 ShadowSamplingContext 를 초기화해 worldPos 에서 directional light 의 visibility 를 구한다.
ShadowVisibility SampleDirectionalShadowVisibility(uint2 pixelCoord, float3 worldPos) {
    ShadowSamplingContext shadowSampling = InitShadowSamplingContext(pixelCoord, GetShadowNoiseFrameIndex());
    return SampleDirectionalShadowVisibility(shadowSampling, worldPos);
}

#endif // __SHADOW_LIBRARY_HLSLI__
