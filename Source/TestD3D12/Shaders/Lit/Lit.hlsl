#include "LitSurfaceCommon.hlsli"
#include "../Fog/FogSurface.hlsli"
#include "../TextureStreamingInterop.h"
#include "../TextureStreamingFeedback.hlsli"
#include "../Lighting/LightCullingCommon.hlsli"
#include "../Lighting/LightCullingDebug.hlsli"
#include "../Lighting/ForwardLighting.hlsli"
#include "../PBR/ShadingParams.hlsli"

#if defined(INDIRECT_LIGHTING) || (defined(DIRECT_LIGHTING) && USE_MULTIPLE_SCATTERING_COMPENSATION)
    #include "../PBR/ImageBasedLighting.hlsli"
#endif

#if defined(INDIRECT_LIGHTING) && USE_SSR
    #include "../SSR/SSRComposite.hlsli"
#endif

[RootSignature(COMMON_ROOT_SIGNATURE)]
MainPSOutput PSMain(PSInput input) {
    ShaderMaterial shaderMaterial = GetShaderMaterial(input.shaderMaterialIndex);
    SamplerState materialSampler = GetSampler(shaderMaterial.samplerIndex);
    const float2 texCoord = shaderMaterial.TransformTexCoord(input.texCoord);

    float2 texCoordDx = 0.0f;
    float2 texCoordDy = 0.0f;
    bool hasTexCoordGradients = false;

    if (frameConstants.feedbackBufferIndex != 0 && shaderMaterial.streamingMaterialIndex != TextureStreamingInvalidIndex) {
        texCoordDx = ddx_coarse(texCoord);
        texCoordDy = ddy_coarse(texCoord);
        hasTexCoordGradients = true;

        WriteMipmapFeedback(GetRWBufferUInt(frameConstants.feedbackBufferIndex), shaderMaterial.streamingMaterialIndex, texCoordDx, texCoordDy);
    }

    // Alpha coverage and emission share the parallax UVs used for surface shading.
    const LitSurfaceInput surfaceInput = PrepareLitSurfaceInput(input, shaderMaterial, materialSampler, texCoord, texCoordDx, texCoordDy, hasTexCoordGradients);
    const float2 materialTexCoord = surfaceInput.texCoord;
    const float4 baseColor = EvaluateLitBaseColor(input, shaderMaterial, materialSampler, materialTexCoord);
    const float3 emission = EvaluateMaterialEmission(shaderMaterial, materialTexCoord, materialSampler);

    const bool useSpecularAA = (cameraConstants.flags & ShaderCameraFlagUseSpecularAA) != 0u;
#if _NORMAL != 0 || (_CLEARCOAT != 0 && _CLEARCOAT_NORMAL != 0)
    ShadingParams shading = PrepareShadingParams(shaderMaterial, baseColor, materialTexCoord, surfaceInput.viewDir, surfaceInput.worldNormal, surfaceInput.tangentToWorld, useSpecularAA, materialSampler);
#else
    ShadingParams shading = PrepareShadingParams(shaderMaterial, baseColor, materialTexCoord, surfaceInput.viewDir, surfaceInput.worldNormal, useSpecularAA, materialSampler);
#endif

    MainPSOutput result;
    result.color = baseColor;

    // Keep the CSM pattern fixed on blended surfaces because they do not write the depth and velocity used by TAA.
    const bool isTransparent = (shaderMaterial.flags & ShaderMaterialFlagTransparent) != 0u;
    ShadowSamplingContext shadowSampling = InitShadowSamplingContext((uint2)input.position.xy, isTransparent ? 0u : GetShadowNoiseFrameIndex());
#if DEBUG_CASCADED_SHADOW_MAP == 1 || DEBUG_CASCADED_SHADOW_MAP == 2
    result.color.rgb = SampleDirectionalShadowVisibility(shadowSampling, input.worldPos);
    return result;
#endif

    if (cameraConstants.lightCullingDebugMode != ShaderLightCullingDebugModeNone) {
        result.color.rgb = VisualizeLightCulling((uint2)input.position.xy, input.position.z, cameraConstants.lightCullingDebugMode);
        return result;
    }

#if defined(INDIRECT_LIGHTING) || (defined(DIRECT_LIGHTING) && USE_MULTIPLE_SCATTERING_COMPENSATION)
    // Indirect lighting and direct-light energy compensation share the same DFG sample.
    const ImageBasedLightingDFG dfg = SampleImageBasedLightingDFG(shading);

    #if USE_MULTIPLE_SCATTERING_COMPENSATION
    shading.energyCompensation = GetMultipleScatteringEnergyCompensation(dfg.baseLayer.x + dfg.baseLayer.y, shading.specularF0);

        #if _CLEARCOAT != 0
        shading.clearCoatEnergyCompensation = GetMultipleScatteringEnergyCompensation(dfg.clearCoat.x + dfg.clearCoat.y, 0.04f);
        #endif
    #endif
#endif

    float3 lighting = 0.0f;

#ifdef DIRECT_LIGHTING
    lighting += EvaluateDirectLighting(shadowSampling, input.position.z, input.worldPos, shading);
#endif

#ifdef INDIRECT_LIGHTING
    // Opaque and alpha-tested surfaces use screen-space AO from the prepass.
    if ((cameraConstants.flags & ShaderCameraFlagUseScreenSpaceAO) != 0 && !isTransparent) {
        const float screenAO = GetTexture2D(cameraConstants.aoTextureIndex).Load(int3(uint2(input.position.xy), 0)).r;
        // Material AO and screen-space AO can describe the same cavity; use the stronger
        // occlusion instead of counting it twice. The IBL path also derives
        // roughness-aware specular/clear-coat occlusion from this value.
        shading.ambientOcclusion = min(shading.ambientOcclusion, screenAO);
    }

    ImageBasedLightingSample envLightSample = SampleEnvironmentLight(shading);

    #if USE_SSR
    const uint ssrCameraFlag = isTransparent ? ShaderCameraFlagUseTransparentSSR : ShaderCameraFlagUseSSR;
    [branch]
    if ((cameraConstants.flags & ssrCameraFlag) != 0u) {
        if (isTransparent) {
            envLightSample.specularRadiance = CompositeTransparentSSRRadiance((uint2)input.position.xy, input.position.z, envLightSample.specularRadiance, cameraConstants.transparentSSRUpsampledReflectionTextureIndex, cameraConstants.transparentSSRDepthTextureIndex);
        } else {
            envLightSample.specularRadiance = CompositeSSRRadiance((uint2)input.position.xy, envLightSample.specularRadiance, cameraConstants.ssrUpsampledReflectionTextureIndex);
        }
    }
    #endif

    lighting += EvaluateStandardImageBasedLighting(shading, envLightSample, dfg);
#endif

    result.color.rgb = lighting + emission;

    // transparent surface 에는 표면 깊이까지의 froxel 및 analytic fog 를 result.color 에 직접 합성한다.
    const uint vfogBlendMode = shaderMaterial.flags & ShaderMaterialVFogBlendMask;
    [branch]
    if ((cameraConstants.flags & (ShaderCameraFlagUseHeightFog | ShaderCameraFlagUseVFog)) != 0u && vfogBlendMode != 0u) {
        result.color = FogApplyToTransparentSurface(result.color, input.position.xyz, vfogBlendMode);
    }
    return result;
}
