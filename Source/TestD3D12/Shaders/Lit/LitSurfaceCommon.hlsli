#ifndef __LIT_SURFACE_COMMON_HLSLI__
#define __LIT_SURFACE_COMMON_HLSLI__

#include "../SurfaceDrawCommon.hlsli"
#include "../AlphaTest.hlsli"

cbuffer CameraCB : register(b1) {
    CameraConstants cameraConstants;
};

#include "../PBR/ParallaxMapping.hlsli"

#ifdef LIT_PREPASS
    #if defined(PERFORATED) || defined(DITHERED) || defined(TRANSPARENT_SSR_PREPASS)
        #define LIT_USE_COLOR 1
    #else
        #define LIT_USE_COLOR 0
    #endif

    #if defined(OUTPUT_NORMAL) || defined(OUTPUT_ROUGHNESS)
        #define LIT_USE_SHADING_NORMAL 1
    #else
        #define LIT_USE_SHADING_NORMAL 0
    #endif

    #if (LIT_USE_COLOR && _BASECOLOR != 0) || (LIT_USE_SHADING_NORMAL && _NORMAL != 0) || (defined(OUTPUT_ROUGHNESS) && _ROUGHNESS != 0)
        #define LIT_USE_TEXCOORD 1
    #else
        #define LIT_USE_TEXCOORD 0
    #endif

    #if LIT_USE_COLOR || defined(OUTPUT_ROUGHNESS) || (LIT_USE_SHADING_NORMAL && _NORMAL != 0)
        #define LIT_USE_MATERIAL 1
    #else
        #define LIT_USE_MATERIAL 0
    #endif
#else
    #define LIT_USE_COLOR 1
    #define LIT_USE_SHADING_NORMAL 1
    #define LIT_USE_TEXCOORD 1
    #define LIT_USE_MATERIAL 1
#endif

#if _PARALLAX != 0 && LIT_USE_TEXCOORD
    #define USE_SURFACE_PARALLAX 1
#else
    #define USE_SURFACE_PARALLAX 0
#endif

#if !defined(LIT_PREPASS) || USE_SURFACE_PARALLAX
    #define LIT_USE_WORLD_POSITION 1
#else
    #define LIT_USE_WORLD_POSITION 0
#endif

#if LIT_USE_SHADING_NORMAL || USE_SURFACE_PARALLAX
    #define LIT_USE_NORMAL 1
#else
    #define LIT_USE_NORMAL 0
#endif

#if USE_SURFACE_PARALLAX || (LIT_USE_SHADING_NORMAL && _NORMAL != 0) || (!defined(LIT_PREPASS) && _CLEARCOAT != 0 && _CLEARCOAT_NORMAL != 0)
    #define USE_SURFACE_TANGENT_FRAME 1
#else
    #define USE_SURFACE_TANGENT_FRAME 0
#endif

#define COMMON_ROOT_SIGNATURE ROOT_SIGNATURE_GRAPHICS_ROOT_FLAGS \
    ROOT_SIGNATURE_BINDLESS_DESCRIPTOR_TABLES \
    ROOT_SIGNATURE_SURFACE_DRAW_RESOURCES \
    ROOT_SIGNATURE_COMMON_STATIC_SAMPLERS

struct VSInput {
    float4 position : POSITION;
#if LIT_USE_TEXCOORD
    float2 texCoord : TEXCOORD0;
#endif

#if LIT_USE_COLOR
    float4 color : COLOR;
#endif

#if LIT_USE_NORMAL
#ifdef PACKED_VERTEX_TANGENT_FRAME
    uint normal : NORMAL;
#else
    float4 normal : NORMAL;
    #if !defined(LIT_PREPASS) || USE_SURFACE_TANGENT_FRAME
    float4 tangent : TEXCOORD1;
    #endif
#endif
#endif
    uint instanceID : SV_InstanceID;

#if GPU_SKINNING
    SkinningVertexInput skinning;
#endif
};

struct PSInput {
    float4 position : SV_POSITION;

#if LIT_USE_COLOR || defined(DITHER_FADE)
    nointerpolation uint surfaceFlags : TEXCOORD7;
#endif

#if LIT_USE_COLOR
    float4 color : COLOR;
#endif

#if LIT_USE_TEXCOORD
    float2 texCoord : TEXCOORD0;
#endif

#if LIT_USE_MATERIAL
    nointerpolation uint shaderMaterialIndex : TEXCOORD1;
#endif

#if LIT_USE_WORLD_POSITION
    float3 worldPosition : TEXCOORD2;
#endif

#if LIT_USE_NORMAL
    float3 worldNormal : TEXCOORD3;
#endif

#if USE_SURFACE_TANGENT_FRAME
    float4 worldTangent : TEXCOORD4;
#endif

#ifdef OUTPUT_VELOCITY
    float4 currUnjitteredClipPos : TEXCOORD5;
    float4 prevUnjitteredClipPos : TEXCOORD6;
#endif
};

[RootSignature(COMMON_ROOT_SIGNATURE)]
PSInput VSMain(VSInput input) {
    PSInput result;

    ShaderSurface shaderSurface = GetShaderSurfaceByInstanceID(input.instanceID);

    float4 localPosition = input.position;
#if GPU_SKINNING
    const float3x4 skinningMatrix = GetSkinningMatrix(input.skinning, shaderSurface.skinningJointOffset);
    localPosition = float4(mul(skinningMatrix, localPosition), 1.0f);
#endif
    float4 positionWS = float4(mul(shaderSurface.worldMatrix, localPosition), 1.0);
    result.position = mul(cameraConstants.viewProjMatrix, positionWS);

#if LIT_USE_COLOR || defined(DITHER_FADE)
    result.surfaceFlags = shaderSurface.flags;
#endif

#if LIT_USE_COLOR
    result.color = input.color;
#endif

#if LIT_USE_TEXCOORD
    result.texCoord = input.texCoord;
#endif

#if LIT_USE_MATERIAL
    result.shaderMaterialIndex = shaderSurface.shaderMaterialIndex;
#endif

#if LIT_USE_WORLD_POSITION
    result.worldPosition = positionWS.xyz;
#endif

#if LIT_USE_NORMAL
    float3 vertexNormal;
#if USE_SURFACE_TANGENT_FRAME
    float4 vertexTangent;
    #ifdef PACKED_VERTEX_TANGENT_FRAME
        DecodeTangentFrame(input.normal, vertexNormal, vertexTangent);
    #else
        vertexNormal = DecodeVertexNormal(input.normal);
        vertexTangent = DecodeVertexTangent(input.tangent);
    #endif
#else
    #ifdef PACKED_VERTEX_TANGENT_FRAME
        vertexNormal = DecodeTangentFrameNormal(input.normal);
    #else
        vertexNormal = DecodeVertexNormal(input.normal);
    #endif
#endif

#if GPU_SKINNING
    vertexNormal = mul((float3x3)skinningMatrix, vertexNormal);
    #if USE_SURFACE_TANGENT_FRAME
        vertexTangent.xyz = mul((float3x3)skinningMatrix, vertexTangent.xyz);
    #endif
#endif

    result.worldNormal = TransformSurfaceNormal(vertexNormal, shaderSurface.worldMatrix, (shaderSurface.flags & ShaderSurfaceFlagNonUniformScale) != 0);
#if USE_SURFACE_TANGENT_FRAME
    result.worldTangent = TransformSurfaceTangent(vertexTangent, shaderSurface.worldMatrix);
#endif
#endif // LIT_USE_NORMAL

#ifdef OUTPUT_VELOCITY
    result.currUnjitteredClipPos = mul(cameraConstants.unjitteredViewProjMatrix, positionWS);
    float4 prevLocalPosition = localPosition;
    #if GPU_SKINNING
        prevLocalPosition = GetPreviousSkinnedPosition(input.skinning, input.position, localPosition, shaderSurface.skinningJointOffset, shaderSurface.prevSkinningJointOffset);
    #endif
    result.prevUnjitteredClipPos = CalcClipPosition(prevLocalPosition, shaderSurface.prevWorldMatrix, cameraConstants.prevUnjitteredViewProjMatrix);
#endif

    return result;
}

// Lit and its surface prepass share vertex transforms, tangent frames and parallax UVs.
struct LitSurfaceInput {
    float3 worldNormal;
    float3 viewDir;
    float2 texCoord;
#if USE_SURFACE_TANGENT_FRAME
    float3x3 tangentToWorld;
#endif
};

LitSurfaceInput PrepareLitSurfaceInput(PSInput input, ShaderMaterial shaderMaterial, SamplerState materialSampler, float2 texCoord, float2 texCoordDx, float2 texCoordDy, bool hasTexCoordGradients) {
#if LIT_USE_NORMAL
    const float3 worldNormal = normalize(input.worldNormal);
#else
    const float3 worldNormal = float3(0.0f, 0.0f, 1.0f);
#endif

#if USE_SURFACE_TANGENT_FRAME
    // worldTangent 를 worldNormal 에 대해 Gram-Schmidt 직교화 + normalize
    float3 worldTangent = input.worldTangent.xyz - worldNormal * dot(worldNormal, input.worldTangent.xyz);
    const float worldTangentLengthSquared = dot(worldTangent, worldTangent);
    worldTangent = worldTangentLengthSquared > FLT_MIN ? worldTangent * rsqrt(worldTangentLengthSquared) : float3(1.0f, 0.0f, 0.0f);

    const float3 worldBitangent = cross(worldNormal, worldTangent) * input.worldTangent.w;
    const float3x3 tangentToWorld = float3x3(worldTangent, worldBitangent, worldNormal);
#endif

#if LIT_USE_WORLD_POSITION
    // 직교 투영에서는 모든 표면의 시선 방향이 카메라 정면의 반대 방향이다.
    const float3 viewDir = cameraConstants.IsOrthogonal() ? -cameraConstants.cameraForward : normalize(cameraConstants.cameraOrigin - input.worldPosition);
#else
    const float3 viewDir = float3(0.0f, 0.0f, 1.0f);
#endif
    float2 baseTc = texCoord;

#if USE_SURFACE_PARALLAX
    const float3 viewTS = mul(tangentToWorld, viewDir);
    if (!hasTexCoordGradients) {
        texCoordDx = ddx_coarse(texCoord);
        texCoordDy = ddy_coarse(texCoord);
    }

    baseTc = ParallaxMapping(GetTexture2D(shaderMaterial.heightTextureIndex), materialSampler, baseTc, shaderMaterial.heightScale, viewTS, texCoordDx, texCoordDy);
#endif

    LitSurfaceInput result;
    result.worldNormal = worldNormal;
    result.viewDir = viewDir;
    result.texCoord = baseTc;
#if USE_SURFACE_TANGENT_FRAME
    result.tangentToWorld = tangentToWorld;
#endif
    return result;
}

#if LIT_USE_COLOR
float4 EvaluateLitBaseColor(PSInput input, ShaderMaterial shaderMaterial, SamplerState materialSampler, float2 baseTc) {
    float4 baseColor = shaderMaterial.GetBaseColorFactor() * input.color;
#if _BASECOLOR != 0
    baseColor *= GetTexture2D(shaderMaterial.baseColorTextureIndex).Sample(materialSampler, baseTc);
#endif

#if defined(PERFORATED) || defined(DITHERED)
    #ifdef DITHERED
        const uint patternSeed = shaderMaterial.flags >> ShaderMaterialDitherPatternShift;
    #else
        const uint patternSeed = GetSurfaceDitherPatternSeed(input.surfaceFlags);
    #endif
    ApplyAlphaTest(baseColor.a, shaderMaterial.alphaCutoff, GetSurfaceFadeOpacity(input.surfaceFlags), (uint2)input.position.xy, patternSeed);
#elif defined(DITHER_FADE)
    ApplyDitherFade(GetSurfaceFadeOpacity(input.surfaceFlags), (uint2)input.position.xy, GetSurfaceDitherPatternSeed(input.surfaceFlags));
#endif

    if ((shaderMaterial.flags & ShaderMaterialFlagTransparent) != 0u) {
        baseColor.a *= GetSurfaceFadeOpacity(input.surfaceFlags);
    }

#ifdef TRANSPARENT_SSR_PREPASS
    // 완전히 투명한 texel 은 가장 가까운 transparent SSR receiver 로 기록하지 않는다.
    clip(baseColor.a - (1.0f / 255.0f));
#endif
    return baseColor;
}
#endif // LIT_USE_COLOR

#endif // __LIT_SURFACE_COMMON_HLSLI__
