// Copyright(c) 2017 POLYGONTEK
// 
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
// 
// http://www.apache.org/licenses/LICENSE-2.0
// 
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.

#include "Precompiled.h"
#include "Profiler.h"
#include "RenderWorld.h"
#include "LightCullingBuilder.h"
#include "Render/RenderContext.h"
#include "Render/RenderSystem.h"
#include "RenderCamera.h"
#include "Render/RenderInternal.h"
#include "Render/RenderUtils.h"
#include "LocalShadowCasterCuller.h"
#include "Render/Material/MaterialManager.h"
#include "Render/Mesh/Mesh.h"
#include "Render/Mesh/MeshInstance.h"
#include "Render/Mesh/MeshManager.h"
#include "Render/ShaderPipeline/ShaderPipelineCache.h"
#include "Render/ShaderPipeline/ShaderTemplateManager.h"
#include "Render/ShaderPipeline/VertexInputLayoutFactory.h"
#include "Render/Texture/Texture.h"
#include "Shaders/ShaderInterop.h"
#include "Shaders/Ocean/OceanInterop.h"
#include "Shaders/SSR/SSRInterop.h"
#include "Math/Sphere.h"

static_assert(static_cast<uint32_t>(RenderLight::Type::Point) == ShaderLightType::Point);
static_assert(static_cast<uint32_t>(RenderLight::Type::Spot) == ShaderLightType::Spot);

static BE_INLINE bool IsRenderLayerVisible(uint32_t layerMask, uint8_t layer) {
    return layer < 32 && (layerMask & BIT(layer)) != 0;
}

static ShaderFeatureSet BuildBaseFeatureSet(const Material *material, const SubMesh *subMesh, bool skinning, float fadeOpacity) {
    ShaderFeatureSet featureSet;

    if (material->GetRenderingMode() == Material::RenderingMode::AlphaCutoff) {
        featureSet.EnableFeature(ShaderFeature::Perforated);
    } else if (material->GetRenderingMode() == Material::RenderingMode::Dithered) {
        featureSet.EnableFeature(ShaderFeature::Dithered);
    }

    if (fadeOpacity < 1.0f && material->GetRenderingMode() != Material::RenderingMode::Blend) {
        featureSet.EnableFeature(ShaderFeature::DitherFade);
    }

    int maxVertexWeights = skinning ? subMesh->MaxVertexWeights() : 0;
    if (maxVertexWeights == 8) {
        featureSet.EnableFeature(ShaderFeature::GpuSkinningWeight8);
    } else if (maxVertexWeights == 4) {
        featureSet.EnableFeature(ShaderFeature::GpuSkinningWeight4);
    } else if (maxVertexWeights == 1) {
        featureSet.EnableFeature(ShaderFeature::GpuSkinningWeight1);
    }

    return featureSet;
}

const FrameSurf *RenderWorld::AddFrameSurf(RenderFrame *frame, FrameCamera *frameCamera, FrameObject *frameObject, const Material *material, SubMesh *subMesh, FrameSurfFlag flags, uint8_t shadowCascadeMask, int lodLevel) {
    if (frameObject->fadeOpacity <= 0.0f) {
        return nullptr;
    }

    if (frameCamera->numFrameSurfs + 1 > frameCamera->maxFrameSurfs) {
        BE_WARNLOG("RenderWorld::AddFrameSurf: not enough available visible surfaces\n");
        return nullptr;
    }

    assert(material);
    assert(subMesh);
    assert(lodLevel >= 0 && lodLevel < subMesh->NumLODs());

    const RHI::IndexBuffer *indexBuffer = subMesh->GetIndexBuffer(lodLevel);
    if (!subMesh->vertexBuffer || !indexBuffer || (subMesh->vertWeights && !subMesh->vertexWeightBuffer)) {
        indexBuffer = subMesh->UploadStaticDataToGPU(lodLevel);
    }

    if (!subMesh->vertexBuffer || !indexBuffer || (subMesh->vertWeights && !subMesh->vertexWeightBuffer)) {
        BE_WARNLOG("RenderWorld::AddFrameSurf: failed to prepare static submesh buffers\n");
        return nullptr;
    }

    // 카메라 뷰 공간 z 깊이를 미리 계산한다 (불필요한 x, y 계산 생략)
#if 1
    const auto &viewRow2 = frameCamera->viewMatrix[2];
    const float viewZ = viewRow2[0] * frameObject->worldMatrix[0][3] + viewRow2[1] * frameObject->worldMatrix[1][3] + viewRow2[2] * frameObject->worldMatrix[2][3] + viewRow2[3];
#else
    const BE1::Vec3 localCenter = subMesh->GetBoundingBox().Center();
    const BE1::Vec3 worldCenter = frameObject->worldMatrix.TransformPos(localCenter);
    const auto &viewRow2 = frameCamera->viewMatrix[2];
    const flaot viewZ = viewRow2[0] * worldCenter.x + viewRow2[1] * worldCenter.y + viewRow2[2] * worldCenter.z + viewRow2[3];
#endif

    const FrameSkinnedMesh *frameSkinnedMesh = frameObject->skinnedMesh;

    FrameSurf *drawSurf = frame->AllocFrameSurf();
    if (!drawSurf) {
        return nullptr;
    }
    drawSurf->index = frameCamera->numFrameSurfs;
    drawSurf->space = frameObject;
    drawSurf->subMesh = subMesh;
    drawSurf->numIndexes = subMesh->NumIndexes(lodLevel);
    drawSurf->lodLevel = static_cast<uint8_t>(lodLevel);
    drawSurf->viewZ = viewZ;
    drawSurf->material = material;
    drawSurf->baseFeatureSet = BuildBaseFeatureSet(material, subMesh, frameSkinnedMesh && frameSkinnedMesh->skinningJointOffset != ShaderSkinningJointOffsetInvalid, frameObject->fadeOpacity);
    drawSurf->shaderMaterialIndex = frame->RegisterShaderMaterial(material);
    drawSurf->flags = flags;
    drawSurf->shadowCascadeMask = shadowCascadeMask;

    frameCamera->frameSurfs[frameCamera->numFrameSurfs++] = drawSurf;
    return drawSurf;
}

void RenderWorld::SetSkyboxMaterial(SharedPtr<Material> skyboxMaterial) {
    assert(!frameActive);

    if (this->skyboxMaterial != skyboxMaterial && hasSkyLight && !skyLight.GetDesc().radianceCubeMap) {
        skyLight.MarkRegenerationNeeded();
        renderSystem->GetProbeBakeSystem().CancelSkyLightProbeBake(this);
    }

    this->skyboxMaterial = std::move(skyboxMaterial);
}

void RenderWorld::SetSkyboxLighting(const BE1::Color3 &linearColor, float intensity) {
    assert(BE1::Engine::IsInMainThread());
    assert(!frameActive);

    /// 화면 표시용 sky 색과 밝기. Sky Light 베이크 원본에는 적용하지 않는다.
    skyboxRadianceScale = linearColor * intensity;
}

void RenderWorld::SetSkyboxRotation(const BE1::Mat3 &axis) {
    assert(BE1::Engine::IsInMainThread());
    assert(!frameActive);

    skyboxAxis = axis;
}

static bool IsMaterialTextureReady(const Material *material, ShaderTemplate::StandardProperty property) {
    const SharedPtr<Texture> *texture = material->GetPropertyTexture(property);
    return texture && *texture && (*texture)->IsReadyForRendering();
}

static bool AreAtmosphereLUTPipelinesReady(bool hasAtmosphereLights, bool needsMultipleScattering) {
    return renderSystem->GetAtmosphereTransmittanceLUTGenerator().IsPipelineReady() &&
        (!needsMultipleScattering || renderSystem->GetAtmosphereMultipleScatteringLUTGenerator().IsPipelineReady()) &&
        (!hasAtmosphereLights || renderSystem->GetAtmosphereSkyViewLUTGenerator().IsPipelineReady());
}

RenderWorld::SkyState RenderWorld::GetSkyState() const {
    return IsSkyAtmosphereEnabled() ? GetSkyAtmosphereState() : GetSkyboxState();
}

RenderWorld::SkyState RenderWorld::GetSkyAtmosphereState() const {
    const SkyAtmosphere::Desc &desc = skyAtmosphere.GetDesc();

    // 베이크는 밤하늘 로딩과 GPU 업로드를 기다린다. 실패한 텍스처는 제외한다.
    bool hasNightSky = false;
    if (desc.UsesNightSky()) {
        const Texture *texture = desc.nightSkyTexture.get();
        const Texture::State state = texture->GetState();

        if (state == Texture::State::Loading || state == Texture::State::Reloading) {
            return SkyState::Pending;
        }

        const RHI::Texture *rhiTexture = texture->GetRHITexture();
        if (state == Texture::State::Ready && rhiTexture && rhiTexture->type == RHI::TextureType::Texture2D) {
            const RHI::GPUResourceStatus status = rhiTexture->GetStatus();
            if (status == RHI::GPUResourceStatus::Pending) {
                return SkyState::Pending;
            }
            hasNightSky = status == RHI::GPUResourceStatus::Ready;
        }
    }

    bool hasAtmosphereLights = false;
    bool needsMultipleScattering = false;

    for (const RenderLight *light : renderLights) {
        if (!light || light->GetAtmosphereRole() == RenderLight::AtmosphereRole::None) {
            continue;
        }

        hasAtmosphereLights = true;
        if (light->GetAtmosphereRole() == RenderLight::AtmosphereRole::Sun) {
            needsMultipleScattering = desc.sunMSEnabled;
            break;
        }
    }

    if (!hasAtmosphereLights && !hasNightSky) {
        return SkyState::None;
    }

    return AreAtmosphereLUTPipelinesReady(hasAtmosphereLights, needsMultipleScattering) ? SkyState::Ready : SkyState::Pending;
}

RenderWorld::SkyState RenderWorld::GetSkyboxState() const {
    if (!skyboxMaterial) {
        return SkyState::None;
    }

    if (!skyboxMaterial->GetShaderTemplate() || !meshManager.defaultBoxMesh || !meshManager.defaultBoxMesh->IsReady()) {
        return SkyState::Pending;
    }

    const Mesh::Surface *meshSurface = meshManager.defaultBoxMesh->GetSurface(0);
    if (!meshSurface || !meshSurface->subMesh) {
        return SkyState::Pending;
    }

    if (skyboxMaterial->FindPropertyIndex(ShaderTemplate::StandardProperty::SkyCubeMap) >= 0) {
        return IsMaterialTextureReady(skyboxMaterial.get(), ShaderTemplate::StandardProperty::SkyCubeMap) ? SkyState::Ready : SkyState::Pending;
    }

    if (skyboxMaterial->FindPropertyIndex(ShaderTemplate::StandardProperty::SkyBackMap) >= 0) {
        static constexpr ShaderTemplate::StandardProperty SkyboxTextureProperties[] = {
            ShaderTemplate::StandardProperty::SkyBackMap,
            ShaderTemplate::StandardProperty::SkyFrontMap,
            ShaderTemplate::StandardProperty::SkyRightMap,
            ShaderTemplate::StandardProperty::SkyLeftMap,
            ShaderTemplate::StandardProperty::SkyTopMap,
            ShaderTemplate::StandardProperty::SkyDownMap
        };

        for (ShaderTemplate::StandardProperty property : SkyboxTextureProperties) {
            if (!IsMaterialTextureReady(skyboxMaterial.get(), property)) {
                return SkyState::Pending;
            }
        }
    }

    return SkyState::Ready;
}

static RHI::PipelineState *GetOutputBlitPSO(const RHI::Texture *outputTexture, RHI::ViewID outputViewID) {
    RHI::TextureViewInfo outputViewInfo;
    if (!outputTexture || !outputTexture->GetViewInfo(RHI::ViewType::RTV, outputViewID, outputViewInfo)) {
        return nullptr;
    }

    GraphicsPipelineDesc graphicsPipelineDesc;
    graphicsPipelineDesc.renderDest.renderTargetCount = 1;
    graphicsPipelineDesc.renderDest.renderTargetFormats[0] = outputViewInfo.format;
    graphicsPipelineDesc.renderDest.sampleCount = outputTexture->GetSampleCount();
    graphicsPipelineDesc.depthStencilStateType = RHI::DepthStencilStateType::Disabled;
    graphicsPipelineDesc.blendStateType = RHI::BlendStateType::Disabled;

    ShaderPipeline *imagePipeline = shaderPipelineCache.GetGraphicsPipelinePtr(shaderTemplateManager.fullscreenImageShaderTemplate, {}, graphicsPipelineDesc, false);
    return ShaderPipeline::GetReadyPSO(imagePipeline);
}

static RHI::PipelineState *GetSceneSnapshotDownsamplePSO(RHI::Format outputFormat) {
    if (!shaderTemplateManager.sceneSnapshotDownsampleShaderTemplate) {
        return nullptr;
    }

    GraphicsPipelineDesc graphicsPipelineDesc;
    graphicsPipelineDesc.renderDest.renderTargetCount = 2;
    graphicsPipelineDesc.renderDest.renderTargetFormats[0] = outputFormat;
    graphicsPipelineDesc.renderDest.renderTargetFormats[1] = RHI::Format::R32_FLOAT;
    graphicsPipelineDesc.renderDest.sampleCount = 1;
    graphicsPipelineDesc.depthStencilStateType = RHI::DepthStencilStateType::Disabled;
    graphicsPipelineDesc.blendStateType = RHI::BlendStateType::Disabled;
    graphicsPipelineDesc.primitiveTopology = RHI::PrimitiveTopology::TriangleList;

    // Half-resolution color/depth 가 같은 원본 texel 을 나타내도록 전용 point downsample pipeline 을 사용한다.
    ShaderPipeline *downsamplePipeline = shaderPipelineCache.GetGraphicsPipelinePtr(shaderTemplateManager.sceneSnapshotDownsampleShaderTemplate, {}, graphicsPipelineDesc, false);
    return ShaderPipeline::GetReadyPSO(downsamplePipeline);
}

static bool IsFogAllowed(const RenderFrameSettings &settings) {
    return settings.shadowDebugMode == ShaderShadowDebugMode::None && settings.lightCullingDebugMode == ShaderLightCullingDebugMode::None;
}

bool RenderWorld::RenderScene(RenderCamera *renderCamera) {
    PROFILER_CPU_SCOPED_EVENT("RenderWorld::RenderScene");

    assert(BE1::Engine::IsInMainThread());
    assert(frameActive);

    const RenderCamera::Desc &cameraDesc = renderCamera->desc;
    if (cameraDesc.outputRect.w <= 0 || cameraDesc.outputRect.h <= 0) {
        return false;
    }

    RenderContext *renderContext = RenderContext::activeContext;
    RenderFrame *frame = renderContext->GetCurrentFrontendFrame();
    const RenderFrameSettings &frameSettings = frame->GetRenderFrameSettings();

    // 렌더 해상도가 지정되지 않았으면 출력 영역의 크기를 사용한다.
    const uint32_t renderWidth = cameraDesc.renderWidth != 0 ? cameraDesc.renderWidth : static_cast<uint32_t>(cameraDesc.outputRect.w);
    const uint32_t renderHeight = cameraDesc.renderHeight != 0 ? cameraDesc.renderHeight : static_cast<uint32_t>(cameraDesc.outputRect.h);

    // FrameLight 는 축당 8 비트 타일 좌표를 저장하므로 최대 256 개 타일까지 지원한다. 즉, MaxRenderDimension x MaxRenderDimension 보다 큰 해상도는 지원하지 않는다.
    if (renderWidth > FrameLight::MaxRenderDimension || renderHeight > FrameLight::MaxRenderDimension) {
        BE_WARNLOG("RenderWorld::RenderScene: requested render size %ux%u exceeds the per-axis limit of %u\n", renderWidth, renderHeight, FrameLight::MaxRenderDimension);
        return false;
    }

    // 출력 텍스처가 지정되었다면, 최종 렌더링 결과를 해당 텍스처에 blit 할 PSO 를 준비한다.
    RHI::PipelineState *outputBlitPSO = nullptr;
    if (cameraDesc.outputTexture) {
        if (!cameraDesc.outputTexture->HasValidView(RHI::ViewType::RTV, cameraDesc.outputViewID)) {
            BE_WARNLOG("RenderWorld::RenderScene: output texture has no valid render target view\n");
            return false;
        }

        outputBlitPSO = GetOutputBlitPSO(cameraDesc.outputTexture, cameraDesc.outputViewID);
        if (!outputBlitPSO) {
            BE_WARNLOG("RenderWorld::RenderScene: output blit pipeline is not ready\n");
            return false;
        }
    }

    FrameCamera *frameCamera = frame->AllocFrameCamera();
    if (!frameCamera) {
        return false;
    }

    const bool skipPostProcess = frameSettings.skipPostProcess || BE1::HasFlag(cameraDesc.flags, RenderCamera::Flag::SkipPostProcess);
    const bool useAO = frameSettings.aoMode != RenderAOMode::Off;
    const bool debugAO = useAO && frameSettings.gtaoDebug != 0;
    const bool fogAllowed = IsFogAllowed(frameSettings);
    const bool useHeightFog = fogAllowed && hasHeightFog && heightFog.GetDesc().IsActive() && !BE1::HasFlag(cameraDesc.flags, RenderCamera::Flag::DisableHeightFog);
    const bool useVFog = fogAllowed && frameSettings.vfogEnabled && !BE1::HasFlag(cameraDesc.flags, RenderCamera::Flag::DisableVolumetricFog);

    // 로컬 매질을 한 번 수집하고, 그 결과로 fog 디버그와 TAA/렌더 텍스처 구성을 결정한다.
    // 경계 표시는 fog 렌더링을 꺼도 사용할 수 있지만 SkipDebugDraw 카메라에서는 수집을 추가하지 않는다.
    const bool showLocalFogVolumes = frameSettings.showDebugLocalFogVolumes && !BE1::HasFlag(cameraDesc.flags, RenderCamera::Flag::SkipDebugDraw);
    FindFrameLocalFogVolumes(frame, renderCamera, frameCamera, useVFog || showLocalFogVolumes);

    // VFog 옵션과 매질의 존재 여부는 별도로 판단한다.
    const bool hasVolumetricMedia = useHeightFog || frameCamera->numFrameLocalFogVolumes > 0;
    const bool debugVFog = useVFog && hasVolumetricMedia && frameSettings.vfogDebugMode != 0;
    const bool temporalHistoryEnabled = !BE1::HasFlag(cameraDesc.flags, RenderCamera::Flag::DisableTemporalHistory);
    const bool useSkyLight = frameSettings.indirectLighting && hasSkyLight && skyLight.GetDesc().enabled;
    const bool useSSR = useSkyLight && temporalHistoryEnabled && frameSettings.ssr;
    const bool needsSSRTemporalAccumulation = frameSettings.ssrTemporal && frameSettings.ssrTemporalHistoryWeight > 0.0f && (frameSettings.ssrDebugMode == SSRDebugMode::Off || frameSettings.ssrDebugMode == SSRDebugMode::UpsampledReflection);
    const bool debugSSR = useSSR && frameSettings.ssrDebugMode != SSRDebugMode::Off;
    const bool debugTransparentSSR = debugSSR && frameSettings.ssrTransparent && frameSettings.ssrDebugTransparent;
    const bool useTransparentSSR = useSSR && frameSettings.ssrTransparent && (!debugSSR || debugTransparentSSR);
    const bool useTAA = temporalHistoryEnabled && frameSettings.taa && !skipPostProcess && !debugAO && frameSettings.shadowDebugMode != ShaderShadowDebugMode::Visibility && !debugSSR && !debugVFog;
    const bool needNormalRoughnessTexture = useAO || useSSR;
    const bool needVelocityTexture = useTAA || useSSR;
    const bool needColorHistory = useTAA;
    const bool needDepthHistory = useTAA;
    const bool needHiZCullResources = !BE1::HasFlag(cameraDesc.flags, RenderCamera::Flag::DisableHiZCulling) && frameSettings.hiZOcclusionCulling;
    const bool needHiZTexture = needHiZCullResources;
    const bool needHiZDebugPreview = needHiZTexture && frameSettings.hiZDebugPreview;

    // 장면 렌더링에 필요한 color, depth, normal, roughness, velocity 텍스처를 준비한다.
    if (!renderCamera->EnsureRenderTextures(renderWidth, renderHeight, renderContext->GetMainRTColorFormat(), renderContext->GetMainRTDepthFormat(), renderContext->GetMainRTSampleCount(), needDepthHistory, needNormalRoughnessTexture, needVelocityTexture, renderContext->GetBaseClearColor())) {
        return false;
    }

    frameCamera->viewSerial = ++renderCamera->viewSerial;

    // SSR 에 사용할 SSRHiZ 리소스를 준비한다.
    SSRHiZResources &ssrHiZResources = renderCamera->GetSSRHiZResources();
    const bool ssrHiZResourcesReady = ssrHiZResources.Ensure(renderWidth, renderHeight, useSSR);

    // SSR 은 이전 프레임의 full-resolution HDR radiance 와 논리적 mip 1 부터 시작하는 압축 pyramid 를 사용한다.
    SSRSceneColorHistoryResources &ssrSceneColorHistoryResources = renderCamera->GetSSRSceneColorHistoryResources();
    const bool ssrSceneColorHistoryResourcesReady = ssrSceneColorHistoryResources.Ensure(renderWidth, renderHeight, renderContext->GetMainRTColorFormat(), frameSettings.ssrResolutionMode == 0 && needsSSRTemporalAccumulation && !debugTransparentSSR, useSSR);

    // SSR 추적/resolve 용 선택 해상도 텍스처와 Lit 이 한 번만 읽을 full-resolution radiance 를 준비한다.
    const bool ssrResourcesReady = renderCamera->EnsureSSRResources(renderWidth, renderHeight, frameSettings.ssrResolutionMode, useSSR);
    if (!useTransparentSSR) {
        renderCamera->EnsureTransparentSSRResources(renderWidth, renderHeight, renderContext->GetMainRTDepthFormat(), frameSettings.ssrResolutionMode, false);
    }

    // MSAA 깊이를 resolve 할 AO/SSR 공용 텍스처를 준비한다.
    const bool resolvedDepthReady = renderCamera->EnsureResolvedDepthTexture(renderWidth, renderHeight, renderContext->GetMainRTSampleCount(), useAO || useSSR);

    // AO 계산과 필터링에 필요한 텍스처를 설정에 맞게 준비한다.
    renderCamera->screenSpaceAOResources.Ensure(renderWidth, renderHeight, frameSettings);

    // Ocean 굴절에 사용할 장면 컬러와 깊이 스냅샷 리소스를 준비한다.
    const bool useMSAA = renderCamera->GetColorTexture()->GetSampleCount() > 1;
    const bool needSceneSnapshot = hasOceanSurface && oceanSurface.desc.surface.refractionEnabled && !oceanSurface.desc.surface.wireframe && !BE1::HasFlag(cameraDesc.flags, RenderCamera::Flag::StaticOnly);
    const bool requestHalfResSnapshot = needSceneSnapshot && frameSettings.snapshotColorHalfRes && !useMSAA;
    RHI::PipelineState *sceneSnapshotDownsamplePSO = requestHalfResSnapshot ? GetSceneSnapshotDownsamplePSO(renderContext->GetMainRTColorFormat()) : nullptr;
    const bool useHalfResSnapshot = requestHalfResSnapshot && sceneSnapshotDownsamplePSO;
    renderCamera->EnsureSceneSnapshotResources(needSceneSnapshot, useHalfResSnapshot);

    // Hi-Z 오클루전 컬링과 디버그 표시에 필요한 리소스를 준비한다.
    HiZResources &hiZResources = renderCamera->GetHiZResources();
    hiZResources.Ensure(renderWidth, renderHeight, needHiZTexture, needHiZCullResources, needHiZDebugPreview);

    // 후처리와 TAA 히스토리에 필요한 리소스를 준비한다.
    renderCamera->EnsurePostProcessResources(skipPostProcess, renderContext->GetPostProcessColorFormat(), needColorHistory, needDepthHistory, frameSettings);

    // TAA 설정에 따라 카메라의 서브픽셀 jitter 와 jitter 적용 행렬을 갱신한다.
    const bool temporalJitterEnabled = useTAA && frameSettings.taaJitter;
    const uint32_t temporalJitterSampleCount = frameSettings.taaJitterSampleCount;
    renderCamera->UpdateTemporalJitter(temporalJitterEnabled, temporalJitterSampleCount);

    const bool canUseHiZ = hiZResources.GetTexture() != nullptr;
    const bool requestHiZOcclusionCulling = canUseHiZ && needHiZCullResources && hiZResources.GetVisibleInstanceBuffer() && hiZResources.GetIndirectArgsBuffer();
    const bool requestHiZDebugPreview = canUseHiZ && needHiZDebugPreview && hiZResources.GetDebugPreviewTexture();
    const bool requestHiZGeneration = requestHiZOcclusionCulling;
    const bool hasSSRInputs = !useMSAA || resolvedDepthReady;
    const bool requestSSRHiZGeneration = useSSR && hasSSRInputs && ssrHiZResourcesReady;
    const bool canTraceSSR = requestSSRHiZGeneration && ssrResourcesReady && ssrSceneColorHistoryResourcesReady && ssrSceneColorHistoryResources.IsValid();
    const bool requestSSRTrace = !debugTransparentSSR && canTraceSSR;
    const bool requestSSRTemporalAccumulation = requestSSRTrace && needsSSRTemporalAccumulation;
    const bool requestSSRSceneColorHistoryUpdate = useSSR && ssrSceneColorHistoryResourcesReady;
    const bool requestTransparentSSRTrace = useTransparentSSR && canTraceSSR;
    const bool requestTransparentSSRTemporalAccumulation = requestTransparentSSRTrace && needsSSRTemporalAccumulation;

    frameCamera->maxFrameSurfs = FrameCamera::MaxFrameSurfs;
    frameCamera->frameSurfs = (const FrameSurf **)frame->MemAlloc(frameCamera->maxFrameSurfs * sizeof(FrameSurf *));

    frameCamera->numRenderPasses = 0;
    frameCamera->renderPasses = (RenderPass *)frame->MemAlloc(FrameCamera::MaxRenderPasses * sizeof(RenderPass));

    frameCamera->origin = cameraDesc.origin;
    frameCamera->axis = cameraDesc.axis;
    frameCamera->skyboxRadianceScale = BE1::HasFlag(cameraDesc.flags, RenderCamera::Flag::SkipSkyboxLighting) ? BE1::Color3::white : skyboxRadianceScale;

    if (useSkyLight) {
        const SkyLight::Desc &skyLightDesc = skyLight.GetDesc();
        frameCamera->skyLightAxis = skyLightDesc.axis;
        frameCamera->skyLightColor = skyLightDesc.linearColor;
        frameCamera->skyLightIntensity = skyLightDesc.intensity;
        frameCamera->skyLightRadianceSHCoefficients = skyLight.GetRadianceSHCoefficients();

        Texture *diffuseIrradianceCubeMap = frame->RetainTexture(skyLight.GetDiffuseIrradianceCubeMap());
        RHI::Texture *rhiDiffuseIrradianceCubeMap = diffuseIrradianceCubeMap ? diffuseIrradianceCubeMap->GetReadyRHITexture() : nullptr;
        if (rhiDiffuseIrradianceCubeMap && rhiDiffuseIrradianceCubeMap->type == RHI::TextureType::TextureCube) {
            frameCamera->skyLightDiffuseIrradianceCubeMap = rhiDiffuseIrradianceCubeMap;
        }

        Texture *specularPrefilteredCubeMap = frame->RetainTexture(skyLight.GetSpecularPrefilteredCubeMap());
        RHI::Texture *rhiSpecularPrefilteredCubeMap = specularPrefilteredCubeMap ? specularPrefilteredCubeMap->GetReadyRHITexture() : nullptr;
        if (rhiSpecularPrefilteredCubeMap && rhiSpecularPrefilteredCubeMap->type == RHI::TextureType::TextureCube) {
            frameCamera->skyLightSpecularPrefilteredCubeMap = rhiSpecularPrefilteredCubeMap;
            frameCamera->skyLightSpecularPrefilteredCubeMapMipCount = rhiSpecularPrefilteredCubeMap->GetMipLevelCount();
        }
    }

    frameCamera->outputRect = cameraDesc.outputRect;
    frameCamera->outputTexture = cameraDesc.outputTexture;
    frameCamera->outputViewID = cameraDesc.outputViewID;
    frameCamera->outputBeforeState = cameraDesc.outputBeforeState;
    frameCamera->outputAfterState = cameraDesc.outputAfterState;
    frameCamera->outputBlitPSO = outputBlitPSO;
    frameCamera->renderWidth = renderWidth;
    frameCamera->renderHeight = renderHeight;
    frameCamera->clearMethod = cameraDesc.clearMethod;
    frameCamera->clearColorMode = cameraDesc.clearColorMode;
    frameCamera->clearColor = cameraDesc.clearColor;
    frameCamera->projectionPolicy = cameraDesc.projectionPolicy;
    frameCamera->projectionScaleBiasZ = BE1::Vec2(renderCamera->projMatrix[2][2], renderCamera->projMatrix[2][3]);
    frameCamera->projectionOrthogonal = cameraDesc.orthogonal;
    frameCamera->projectionInfiniteZFar = cameraDesc.infiniteZFar;

    if (frameCamera->projectionOrthogonal) {
        frameCamera->projectionScaleBiasXY = BE1::Vec4(renderCamera->projMatrix[0][0], renderCamera->projMatrix[1][1], renderCamera->projMatrix[0][3], renderCamera->projMatrix[1][3]);
        frameCamera->viewBox = renderCamera->GetBox();
    } else {
        frameCamera->projectionScaleBiasXY = BE1::Vec4(renderCamera->projMatrix[0][0], renderCamera->projMatrix[1][1], -renderCamera->projMatrix[0][2], -renderCamera->projMatrix[1][2]);
        frameCamera->viewFrustum = renderCamera->GetFrustum();
    }

    frameCamera->flags = cameraDesc.flags;
    frameCamera->useSSR = useSSR;
    frameCamera->needRoughnessOutput = useSSR;
    frameCamera->needVelocityOutput = needVelocityTexture;

    frameCamera->colorTexture = renderCamera->GetColorTexture();
    frameCamera->depthTexture = renderCamera->GetDepthTexture();
    frameCamera->normalRoughnessTexture = renderCamera->GetNormalRoughnessTexture();
    frameCamera->velocityTexture = renderCamera->GetVelocityTexture();
    frameCamera->taaReactiveMaskTexture = renderCamera->GetTAAReactiveMaskTexture();

    frameCamera->resolvedColorTexture = renderCamera->GetResolvedColorTexture();
    frameCamera->resolvedDepthTexture = renderCamera->GetResolvedDepthTexture();
    frameCamera->resolvedNormalRoughnessTexture = renderCamera->GetResolvedNormalRoughnessTexture();
    frameCamera->resolvedVelocityTexture = renderCamera->GetResolvedVelocityTexture();
    frameCamera->resolvedTAAReactiveMaskTexture = renderCamera->GetResolvedTAAReactiveMaskTexture();

    frameCamera->sceneSnapshotDownsamplePSO = useHalfResSnapshot ? sceneSnapshotDownsamplePSO : nullptr;
    frameCamera->snapshotColorTexture = renderCamera->GetSnapshotColorTexture();
    frameCamera->snapshotDepthTexture = renderCamera->GetSnapshotDepthTexture();

    FrameScreenSpaceAO &screenSpaceAO = frameCamera->ao;
    screenSpaceAO.textureSet = renderCamera->screenSpaceAOResources.GetTextureSet();
    screenSpaceAO.depthTexture = useMSAA ? frameCamera->resolvedDepthTexture : frameCamera->depthTexture;
    screenSpaceAO.normalRoughnessTexture = useMSAA ? frameCamera->resolvedNormalRoughnessTexture : frameCamera->normalRoughnessTexture;
    screenSpaceAO.projectionPolicy = frameCamera->projectionPolicy;
    screenSpaceAO.mode = frameSettings.aoMode;
    screenSpaceAO.temporalNoise = frameSettings.aoTemporalNoise && !debugAO;

    frameCamera->applyAO = useAO && ScreenSpaceAO::HasRequiredResources(screenSpaceAO, frameSettings);
    frameCamera->needNormalOutput = frameCamera->applyAO || useSSR;

    frameCamera->generateSSRHiZ = requestSSRHiZGeneration;

    if (frameCamera->generateSSRHiZ) {
        FrameSSRHiZ &ssrHiZ = frameCamera->ssrHiZ;
        ssrHiZ.texture = ssrHiZResources.GetTexture();
        ssrHiZ.mipCount = ssrHiZResources.GetMipCount();
        ssrHiZ.validWidth = ssrHiZResources.GetValidWidth();
        ssrHiZ.validHeight = ssrHiZResources.GetValidHeight();

        for (uint32_t mipLevel = 0; mipLevel < RenderSSRHiZMaxLevelCount; ++mipLevel) {
            ssrHiZ.mipSRVs[mipLevel] = ssrHiZResources.GetMipSRVs()[mipLevel];
            ssrHiZ.mipUAVs[mipLevel] = ssrHiZResources.GetMipUAVs()[mipLevel];
            ssrHiZ.mipWidths[mipLevel] = ssrHiZResources.GetMipWidths()[mipLevel];
            ssrHiZ.mipHeights[mipLevel] = ssrHiZResources.GetMipHeights()[mipLevel];
        }
    }

    frameCamera->updateSSRSceneColorHistory = requestSSRSceneColorHistoryUpdate;
    if (requestSSRSceneColorHistoryUpdate) {
        FrameSSRSceneColorHistory &history = frameCamera->ssrSceneColorHistory;
        history.radianceTexture = ssrSceneColorHistoryResources.GetRadianceTexture();
        history.radiancePyramidTexture = ssrSceneColorHistoryResources.GetRadiancePyramidTexture();
        history.depthExtremaTexture = ssrSceneColorHistoryResources.GetDepthExtremaTexture();
        history.fullResolutionDepthTexture = ssrSceneColorHistoryResources.GetFullResolutionDepthTexture();
        history.mipCount = ssrSceneColorHistoryResources.GetMipCount();
        history.valid = ssrSceneColorHistoryResources.IsValid();

        for (uint32_t mipLevel = 0; mipLevel < RenderSSRSceneColorHistoryMaxLevelCount; ++mipLevel) {
            history.mipSRVs[mipLevel] = ssrSceneColorHistoryResources.GetMipSRVs()[mipLevel];
            history.mipUAVs[mipLevel] = ssrSceneColorHistoryResources.GetMipUAVs()[mipLevel];
            history.mipWidths[mipLevel] = ssrSceneColorHistoryResources.GetMipWidths()[mipLevel];
            history.mipHeights[mipLevel] = ssrSceneColorHistoryResources.GetMipHeights()[mipLevel];
        }
    }

    frameCamera->traceSSR = requestSSRTrace;
    frameCamera->ssrHistoryRenderState = renderCamera->ssrHistoryRenderState; // SSR 히스토리의 유효성을 추적하기 위해 프레임 카메라와 렌더 카메라 간에 SSR 히스토리 렌더 상태를 공유한다.
    frameCamera->ssrTraceTexture = renderCamera->GetSSRTraceTexture();
    frameCamera->ssrReceiverSurfaceTexture = renderCamera->GetSSRReceiverSurfaceTexture();
    frameCamera->ssrResolveReflectionTexture = renderCamera->GetSSRResolveReflectionTexture();
    frameCamera->accumulateSSR = requestSSRTemporalAccumulation;
    frameCamera->ssrTemporalHistoryValid = renderCamera->IsSSRTemporalHistoryValid();
    frameCamera->ssrPreviousTemporalReflectionTexture = renderCamera->GetPreviousSSRTemporalReflectionTexture();
    frameCamera->ssrCurrentTemporalReflectionTexture = renderCamera->GetCurrentSSRTemporalReflectionTexture();
    frameCamera->ssrUpsampledReflectionTexture = renderCamera->GetSSRUpsampledReflectionTexture();

    frameCamera->traceTransparentSSR = requestTransparentSSRTrace;
    frameCamera->accumulateTransparentSSR = requestTransparentSSRTemporalAccumulation;

    frameCamera->generateHiZ = requestHiZGeneration;
    if (frameCamera->generateHiZ) {
        frameCamera->hiZ.texture = hiZResources.GetTexture();
        frameCamera->hiZ.mipCount = hiZResources.GetMipCount();

        for (uint32_t mipLevel = 0; mipLevel < RenderHiZMaxLevelCount; ++mipLevel) {
            frameCamera->hiZ.mipSRVs[mipLevel] = hiZResources.GetMipSRVs()[mipLevel];
            frameCamera->hiZ.mipUAVs[mipLevel] = hiZResources.GetMipUAVs()[mipLevel];
            frameCamera->hiZ.mipWidths[mipLevel] = hiZResources.GetMipWidths()[mipLevel];
            frameCamera->hiZ.mipHeights[mipLevel] = hiZResources.GetMipHeights()[mipLevel];
        }

        frameCamera->hiZOcclusionCulling = hiZResources.IsHistoryValid() && requestHiZOcclusionCulling;
        if (frameCamera->hiZOcclusionCulling) {
            frameCamera->hiZ.visibleInstanceBuffer = hiZResources.GetVisibleInstanceBuffer();
            frameCamera->hiZ.indirectArgsBuffer = hiZResources.GetIndirectArgsBuffer();
        }

        frameCamera->hiZDebugPreview = requestHiZDebugPreview;
        if (frameCamera->hiZDebugPreview) {
            frameCamera->hiZ.debugPreviewTexture = hiZResources.GetDebugPreviewTexture();
            frameCamera->hiZ.debugLinearDepthScale = cameraDesc.zFar > 0.0f ? 1.0f / cameraDesc.zFar : 1.0f;
        }
    }

    frameCamera->postProcessColorTexture = renderCamera->GetPostProcessColorTexture();
    frameCamera->colorHistoryTextures[0] = renderCamera->GetColorHistoryTexture(0);
    frameCamera->colorHistoryTextures[1] = renderCamera->GetColorHistoryTexture(1);
    frameCamera->depthHistoryTextures[0] = renderCamera->GetDepthHistoryTexture(0);
    frameCamera->depthHistoryTextures[1] = renderCamera->GetDepthHistoryTexture(1);
    frameCamera->currentHistoryTextureIndex = renderCamera->GetCurrentHistoryTextureIndex();
    frameCamera->historyValid = renderCamera->IsHistoryValid();

    frameCamera->luminanceBuffer = renderCamera->GetLuminanceBuffer();
    frameCamera->bloom.renderWidth = renderWidth;
    frameCamera->bloom.renderHeight = renderHeight;

    if (!skipPostProcess) {
        // LUT 의 최초 업로드는 엔진 초기화에서 완료된다.
        Texture *colorGradingLUTTexture = frame->RetainTexture(renderSystem->GetColorGradingLUTTexture());
        frameCamera->colorGradingLUTTexture = colorGradingLUTTexture->GetRHITexture();

        renderCamera->GetBloomResources().PrepareFrame(*frame, frameCamera->bloom);
    }

    frameCamera->worldAABB.Clear();
    frameCamera->is2D = false;
    frameCamera->viewMatrix = renderCamera->viewMatrix;

    const BE1::Vec2 jitterToNDCScale(2.0f / static_cast<float>(renderWidth), -2.0f / static_cast<float>(renderHeight));

    // Rasterization 은 jittered 행렬을 사용하고, velocity 계산용 unjittered 행렬은 backend 에서 jitter 를 제거해 복원한다.
    frameCamera->viewProjMatrix = renderCamera->jitteredViewProjMatrix;
    frameCamera->invViewProjMatrix = renderCamera->jitteredInvViewProjMatrix;
    frameCamera->ndcJitter = renderCamera->currJitter * jitterToNDCScale;

    const bool usePreviousMatrix = temporalHistoryEnabled && renderCamera->prevMatrixValid && !renderCamera->temporalHistoryInvalidated;

    if (usePreviousMatrix) {
        frameCamera->prevViewProjMatrix = renderCamera->prevJitteredViewProjMatrix;
        frameCamera->prevInvViewProjMatrix = renderCamera->prevJitteredInvViewProjMatrix;
        frameCamera->prevNdcJitter = renderCamera->prevJitter * jitterToNDCScale;
        frameCamera->prevOrigin = renderCamera->prevOrigin;
        frameCamera->prevForward = renderCamera->prevForward;

        // Jitter 를 더했다가 제거할 때의 반올림 오차가 정지 판정에 영향을 주지 않도록 원본 행렬을 비교한다.
        frameCamera->cameraUnchanged = renderCamera->viewProjMatrix == renderCamera->prevViewProjMatrix && frameCamera->origin == frameCamera->prevOrigin && frameCamera->axis[EngineAxis::Forward] == frameCamera->prevForward;
    } else {
        frameCamera->prevViewProjMatrix = renderCamera->jitteredViewProjMatrix;
        frameCamera->prevInvViewProjMatrix = renderCamera->jitteredInvViewProjMatrix;
        frameCamera->prevNdcJitter = frameCamera->ndcJitter;
        frameCamera->prevOrigin = frameCamera->origin;
        frameCamera->prevForward = frameCamera->axis[EngineAxis::Forward];
        frameCamera->cameraUnchanged = false;

        // Fog 재투영도 공용 이전 행렬을 사용하므로, 현재 행렬로 대체되는 프레임에는 history 를 다시 시작한다.
        renderCamera->volumetricFogHistory.Invalidate();
    }

    frameCamera->taaResolve = useTAA;

    // freeze 가 되면 prevViewProjMatrix 를 유지하기 위해서 hiZCullViewProjMatrix 에 복사한다.
    if (!frameSettings.hiZOcclusionCullingFreeze || !hiZResources.IsHistoryValid()) {
        renderCamera->hiZCullViewProjMatrix = frameCamera->prevViewProjMatrix;
    }
    frameCamera->hiZCullViewProjMatrix = renderCamera->hiZCullViewProjMatrix;

    PrepareFog(frameCamera, renderCamera, frameSettings, useHeightFog, useVFog);

    if (frameSettings.vfogLocalVolumeFroxelCulling && frameCamera->fog.volumetric.enabled) {
        PrepareLocalFogVolumeBounds(frame, renderCamera, frameCamera);
    }

    if (!DrawCamera(frame, renderCamera, frameCamera)) {
        return false;
    }

    // Reserve the next history slots here; the backend additionally validates the producing
    // view serial before reading them. A requested but skipped pass never becomes valid there.
    ssrSceneColorHistoryResources.SetValid(frameCamera->updateSSRSceneColorHistory);
    renderCamera->CommitSSRTemporalHistory(frameCamera->accumulateSSR);
    renderCamera->CommitTransparentSSRTemporalHistory(frameCamera->accumulateTransparentSSR);

    if (temporalHistoryEnabled) {
        renderCamera->prevViewProjMatrix = renderCamera->viewProjMatrix;
        renderCamera->prevInvViewProjMatrix = renderCamera->invViewProjMatrix;
        renderCamera->prevJitteredViewProjMatrix = renderCamera->jitteredViewProjMatrix;
        renderCamera->prevJitteredInvViewProjMatrix = renderCamera->jitteredInvViewProjMatrix;
        renderCamera->prevOrigin = frameCamera->origin;
        renderCamera->prevForward = frameCamera->axis[EngineAxis::Forward];
        renderCamera->prevMatrixValid = true;
        renderCamera->temporalHistoryInvalidated = false;

        if (frameCamera->taaResolve) {
            renderCamera->historyValid = true;
            renderCamera->currentHistoryTextureIndex ^= 1;
        } else {
            renderCamera->historyValid = false;
        }
    }

    if (!frameSettings.hiZOcclusionCullingFreeze) {
        hiZResources.SetHistoryValid(frameCamera->generateHiZ);
    }

    return true;
}

void RenderWorld::FindFrameLocalFogVolumes(RenderFrame *frame, const RenderCamera *renderCamera, FrameCamera *frameCamera, bool collectVolumes) {
    PROFILER_CPU_SCOPED_EVENT("RenderWorld::FindFrameLocalFogVolumes");

    frameCamera->firstFrameLocalFogVolume = frame->NumFrameLocalFogVolumes();
    frameCamera->numFrameLocalFogVolumes = 0;
    frameCamera->hasLocalFogLightScattering = false;

    if (localFogVolumes.Count() == 0) {
        return;
    }

    const RenderFrameSettings &frameSettings = frame->GetRenderFrameSettings();
    const float nearDepth = frameSettings.fogNearDepth;
    const float farDepth = BE1::Min(frameSettings.vfogFarDepth, renderCamera->GetDesc().zFar);
    collectVolumes = collectVolumes && farDepth > nearDepth;

    // 볼륨을 수집할 때만 vfog 범위에 맞는 view planes 를 계산한다.
    const bool cullVolumes = collectVolumes && !frameSettings.skipViewCulling;
    BE1::Plane viewPlanes[6];
    if (cullVolumes) {
        renderCamera->CalcSlicedViewVolume(nearDepth, farDepth, nullptr, viewPlanes);
    }

    const float frameTime = frame->GetFrameTime();

    for (LocalFogVolume *localVolume : localFogVolumes) {
        if (!localVolume) {
            continue;
        }

        // 컬링, 활성 상태, 카메라별 fog 수집 여부와 무관하게 스크롤을 진행한다.
        // frameIndex 로 다른 카메라에서 여러번 스크롤이 실행되는 걸 방지한다.
        localVolume->AdvanceMaskScroll(frameTime, frameIndex);

        if (!collectVolumes || !localVolume->desc.IsActive()) {
            continue;
        }

        if (cullVolumes) {
            const BE1::Vec3 center = localVolume->worldAABB.Center();
            const BE1::Vec3 extents = localVolume->worldAABB.Extents();
            bool culled = false;
            for (const BE1::Plane &plane : viewPlanes) {
                if (plane.Distance(center) > extents.AbsDot(plane.normal) + ON_EPSILON) {
                    culled = true;
                    break;
                }
            }
            if (culled) {
                continue;
            }
        }

        const LocalFogVolume::Desc &desc = localVolume->desc;
        RHI::Texture *maskTexture = nullptr;
        if (desc.maskTexture) {
            maskTexture = desc.maskTexture->GetReadyRHITexture();
            if (!maskTexture || maskTexture->type != RHI::TextureType::Texture3D || !maskTexture->HasValidView(RHI::ViewType::SRV)) {
                continue;
            }
        }

        FrameLocalFogVolume *frameVolume = frame->AllocFrameLocalFogVolume();
        if (!frameVolume) {
            BE_WARNLOG("RenderWorld::FindFrameLocalFogVolumes: local fog volume table is full\n");
            collectVolumes = false;
            continue;
        }

        frameVolume->origin = desc.origin;
        frameVolume->axis = desc.axis;
        frameVolume->halfExtents = localVolume->shaderParams.halfExtents;
        frameVolume->medium = desc.medium;
        frameVolume->boundaryFadeDistanceRcp = localVolume->shaderParams.boundaryFadeDistanceRcp;
        frameVolume->boundaryFade = desc.boundaryFade;
        frameVolume->heightFogFalloff = desc.heightFogFalloff;
        frameVolume->heightFogOffset = desc.heightFogOffset;
        frameVolume->shape = desc.shape;
        frameVolume->maskAddressMode = desc.maskAddressMode;

        frameVolume->maskTexture = maskTexture;
        if (maskTexture) {
            frame->RetainTexture(desc.maskTexture);
            frameVolume->maskUVWScale = localVolume->shaderParams.maskUVWScale;
            frameVolume->maskUVWBias = localVolume->shaderParams.maskUVWBias - localVolume->maskScrollOffset;
        }

        frameCamera->numFrameLocalFogVolumes++;

        const float3 &scatteringAlbedo = desc.medium.scatteringAlbedo;
        frameCamera->hasLocalFogLightScattering |= desc.medium.baseExtinction > 0.0f && (scatteringAlbedo.x > 0.0f || scatteringAlbedo.y > 0.0f || scatteringAlbedo.z > 0.0f);
    }
}

void RenderWorld::PrepareFog(FrameCamera *frameCamera, RenderCamera *renderCamera, const RenderFrameSettings &frameSettings, bool useHeightFog, bool useVolumetricFog) {
    FrameFog &fog = frameCamera->fog;
    fog = {};

    const bool hasVolumetricMedia = useHeightFog || frameCamera->numFrameLocalFogVolumes > 0;
    const bool prepareVolume = useVolumetricFog && hasVolumetricMedia;
    const bool validRenderSize = frameCamera->renderWidth != 0 && frameCamera->renderHeight != 0;

    VolumetricFogResources &vfogResources = renderCamera->volumetricFogResources;
    if (!useVolumetricFog || !validRenderSize) {
        vfogResources.Destroy();
        renderCamera->volumetricFogHistory.Reset();
    } else if (!hasVolumetricMedia) {
        renderCamera->volumetricFogHistory.Invalidate();
    }

    if (!validRenderSize) {
        return;
    }

    if (!useHeightFog && !prepareVolume) {
        return;
    }

    fog.nearDepth = frameSettings.fogNearDepth;
    fog.anisotropy = frameSettings.fogAnisotropy;
    fog.heightFogEnabled = useHeightFog;

    // Local Fog 만 사용할 때는 Height Fog 파라미터를 0 으로 유지한다.
    if (useHeightFog) {
        fog.heightFogParams = heightFog.shaderParams;
    }

    if (prepareVolume) {
        PrepareVolumetricFog(frameCamera, renderCamera, frameSettings);
    }
}

// 안개 매질 없이 불투명 표면의 대기 산란만 합성할 수도 있으므로 장면 패스를 구성한 뒤 PSO 를 준비한다.
static void PrepareFogComposite(FrameCamera *frameCamera) {
    FrameFog &fog = frameCamera->fog;
    if (!fog.heightFogEnabled && !fog.volumetric.enabled && !fog.apCompositeEnabled) {
        return;
    }

    GraphicsPipelineDesc pipelineDesc;
    pipelineDesc.renderDest.renderTargetCount = 1;
    RHI::TextureViewInfo colorView;
    if (!frameCamera->colorTexture->GetViewInfo(RHI::ViewType::RTV, RHI::ViewID::PrimaryID, colorView)) {
        return;
    }

    pipelineDesc.renderDest.renderTargetFormats[0] = colorView.format;
    pipelineDesc.renderDest.sampleCount = frameCamera->colorTexture->GetSampleCount();
    pipelineDesc.depthStencilStateType = RHI::DepthStencilStateType::Disabled;
    pipelineDesc.rasterizerStateType = RHI::RasterizerStateType::SolidTwoSided;
    pipelineDesc.blendStateType = RHI::BlendStateType::PremultipliedAlphaBlend;

    const SharedPtr<ShaderTemplate> &compositeShaderTemplate = pipelineDesc.renderDest.sampleCount > 1 ? shaderTemplateManager.fogCompositeMSAAShaderTemplate : shaderTemplateManager.fogCompositeShaderTemplate;
    fog.compositePSO = ShaderPipeline::GetReadyPSO(shaderPipelineCache.GetGraphicsPipelinePtr(compositeShaderTemplate, {}, pipelineDesc, !BE1::HasFlag(frameCamera->flags, RenderCamera::Flag::DisableAsyncPSOBuild)));
}

void RenderWorld::PrepareVolumetricFog(FrameCamera *frameCamera, RenderCamera *renderCamera, const RenderFrameSettings &frameSettings) {
    const RenderCamera::Desc &cameraDesc = renderCamera->GetDesc();
    const HeightFogParams &hfogParams = frameCamera->fog.heightFogParams;
    FrameVolumetricFog &volumetric = frameCamera->fog.volumetric;
    VFogParams &vfogParams = volumetric.vfogParams;
    VFogLightingParams &vfogLightingParams = volumetric.vfogLightingParams;
    VFogTemporalParams &vfogTemporalParams = volumetric.vfogTemporalParams;
    VolumetricFogResources &vfogResources = renderCamera->volumetricFogResources;

    const float nearDepth = frameCamera->fog.nearDepth;
    const float farDepth = BE1::Min(frameSettings.vfogFarDepth, cameraDesc.zFar);

    // Height fog 의 거리 제한은 독립적인 로컬 매질의 주입을 막지 않는다.
    if (farDepth <= nearDepth || (frameCamera->numFrameLocalFogVolumes == 0 && hfogParams.maxDistanceSquared <= nearDepth * nearDepth)) {
        vfogResources.Destroy();
        renderCamera->volumetricFogHistory.Reset();
        return;
    }

    vfogParams.nearDepth = nearDepth;
    vfogParams.farDepth = farDepth;
    vfogParams.depthScale = frameSettings.vfogDepthDistributionScale;

    // XY 총개수를 baseSize^2 에 가깝게 유지하면서 화면 비율에 맞춰 균등하게 분할한다.
    const float aspectRatio = static_cast<float>(frameCamera->renderWidth) / frameCamera->renderHeight;
    const float aspectScale = BE1::Math::Sqrt(aspectRatio);
    const uint32_t baseSize = frameSettings.vfogTileBaseSize;
    const uint32_t sliceCount = frameSettings.vfogSliceCount;

    // 극단적인 화면 비율에서도 각 축을 3D 텍스처 크기 제한 이내로 유지한다.
    const uint32_t maxTileCountPerAxis = 2048;
    const uint32_t tileCountX = BE1::Clamp(static_cast<uint32_t>(baseSize * aspectScale + 0.5f), 1u, maxTileCountPerAxis);
    const uint32_t tileCountY = BE1::Clamp(static_cast<uint32_t>(baseSize / aspectScale + 0.5f), 1u, maxTileCountPerAxis);

    if (!vfogResources.Ensure(tileCountX, tileCountY, sliceCount, true)) {
        renderCamera->volumetricFogHistory.Reset();
        return;
    }

    vfogParams.tileCount = uint2(tileCountX, tileCountY);
    vfogParams.tileCountRcp = float2(1.0f / tileCountX, 1.0f / tileCountY);
    vfogParams.sliceCount = sliceCount;

    // s(z) = log2(1 + (z - n) / a)
    const float exponentRange = (float)BE1::Math::Log2OnePlus((double)(farDepth - nearDepth) / vfogParams.depthScale);
    vfogParams.exponentPerSlice = exponentRange / sliceCount;
    vfogParams.slicesPerExponent = sliceCount / exponentRange;
    vfogParams.debugMode = frameSettings.vfogDebugMode;
    vfogParams.debugSlice = BE1::Min(frameSettings.vfogDebugSlice, sliceCount - 1);

    const float3 &scatteringAlbedo = hfogParams.medium.scatteringAlbedo;
    const bool hasScattering = hfogParams.medium.baseExtinction > 0.0f && (scatteringAlbedo.x > 0.0f || scatteringAlbedo.y > 0.0f || scatteringAlbedo.z > 0.0f);

    volumetric.hasLightScattering = hasScattering || frameCamera->hasLocalFogLightScattering;
    if (volumetric.hasLightScattering) {
        vfogLightingParams.lightDistanceBiasScale = frameSettings.vfogLightDistanceBiasScale;
        vfogLightingParams.flags = frameSettings.vfogShadows ? VFogFlag::Shadows : 0;

        // volumetric fog 의 near/far depth 를 기준으로 카메라 뷰 볼륨을 잘라서 fog receiver bounding volume 을 구성한다.
        if (cameraDesc.orthogonal) {
            const BE1::Vec3 boxCenter = frameCamera->origin + frameCamera->axis[EngineAxis::Forward] * (0.5f * (nearDepth + farDepth));
            frameCamera->fog.volumetric.receiverBox = BE1::OBB(boxCenter, BE1::Vec3(0.5f * (farDepth - nearDepth), cameraDesc.sizeX, cameraDesc.sizeY), frameCamera->axis);
        } else {
            frameCamera->fog.volumetric.receiverFrustum = frameCamera->viewFrustum;
            frameCamera->fog.volumetric.receiverFrustum.MoveNearDistance(nearDepth);
            frameCamera->fog.volumetric.receiverFrustum.MoveFarDistance(farDepth);
        }
        renderCamera->CalcSlicedViewVolume(BE1::Min(cameraDesc.zNear, nearDepth), cameraDesc.zFar, nullptr, frameCamera->fog.volumetric.lightReceiverViewPlanes);
    }

    if (frameSettings.vfogLocalVolumeFroxelCulling) {
        vfogLightingParams.flags |= VFogFlag::LocalVolumeFroxelCulling;
    }

    // 밀도 샘플링에도 jitter 를 적용하므로 광원 산란이 없는 흡수/발광 매질에도 STBN 을 전달한다.
    if (frameSettings.vfogJitter) {
        vfogLightingParams.flags |= VFogFlag::STBNJitter;
        vfogLightingParams.stbnVec3TextureIndex = renderSystem->GetSTBNVec3Texture()->GetRHITexture()->GetBindlessIndex(RHI::ViewType::SRV);
    }

    const bool temporal = frameSettings.vfogTemporal && frameSettings.vfogTemporalHistoryWeight > 0.0f && !BE1::HasFlag(cameraDesc.flags, RenderCamera::Flag::DisableTemporalHistory);

    volumetric.sourceTexture = vfogResources.GetSourceTexture();
    volumetric.historyTexture = temporal ? vfogResources.GetHistoryTexture() : nullptr;
    volumetric.integratedTexture = vfogResources.GetIntegratedTexture();
    volumetric.enabled = true;

    RenderCamera::VFogHistoryState &history = renderCamera->volumetricFogHistory;
    if (!volumetric.historyTexture) {
        history.Reset();
        return;
    }

    const uint64_t resourceGenerationNumber = vfogResources.GetGenerationNumber();
    if (history.resourceGenerationNumber != resourceGenerationNumber || !history.renderState) {
        history.Reset();
        history.resourceGenerationNumber = resourceGenerationNumber;
        history.renderState = MakeShared<VFogHistoryRenderState>();
    }

    // Backend 에서 확인하고 갱신하도록 공유 상태를 프레임에 보관한다.
    volumetric.historyRenderState = history.renderState;

    vfogTemporalParams.historyWeight = frameSettings.vfogTemporalHistoryWeight;

    // 직전 카메라 렌더링의 history 생성 여부는 Backend 에서 viewSerial 로 검사한다.
    // 환경 캡처 등 다른 카메라의 프레임이 끼어들어도 이 카메라의 history 는 유지한다.
    vfogTemporalParams.historyValid = history.valid ? 1u : 0u;

    history.valid = true;

    vfogResources.SwapSourceTextures();
}

// 경계의 부동소수점 오차를 포함하도록 바깥쪽으로 반올림해 [min, max) 를 패킹한다.
static uint32_t PackVFogFroxelRange(float minCoord, float maxCoord, uint32_t count) {
    constexpr float roundingMargin = 1e-3f;
    const uint32_t minIndex = static_cast<uint32_t>(BE1::Math::Floor(BE1::Clamp(minCoord - roundingMargin, 0.0f, static_cast<float>(count))));
    const uint32_t maxIndex = static_cast<uint32_t>(BE1::Math::Ceil(BE1::Clamp(maxCoord + roundingMargin, 0.0f, static_cast<float>(count))));
    return minIndex | (maxIndex << 16);
}

// 뷰 공간 AABB 를 지터 없는 투영과 깊이 분포로 변환해 볼륨의 보수적인 프록셀 범위를 구한다.
static ShaderLocalFogVolumeBounds ComputeLocalFogVolumeBounds(const FrameLocalFogVolume &volume, const BE1::Mat4 &viewMatrix, const BE1::Mat4 &projMatrix, bool orthogonal, float cameraNearDepth, const VFogParams &params) {
    ShaderLocalFogVolumeBounds bounds = { uint3(params.tileCount.x << 16, params.tileCount.y << 16, params.sliceCount << 16) };

    const BE1::Vec3 viewCenter = viewMatrix.TransformPos(volume.origin);
    BE1::Vec3 viewExtents = volume.halfExtents;
    if (volume.shape == LocalFogVolume::Shape::Box) {
        viewExtents = viewMatrix.TransformDir(volume.axis[0]).Abs() * volume.halfExtents.x + viewMatrix.TransformDir(volume.axis[1]).Abs() * volume.halfExtents.y + viewMatrix.TransformDir(volume.axis[2]).Abs() * volume.halfExtents.z;
    }

    // 큰 월드 좌표의 뷰 변환과 GPU 샘플 위치 복원 오차도 경계에 포함한다.
    const float positionScale = volume.origin.Abs().MaxComponent() + viewCenter.Abs().MaxComponent() + viewExtents.MaxComponent();
    const float positionMargin = 8.0f * FLT_EPSILON * BE1::Max(1.0f, positionScale);
    viewExtents += BE1::Vec3(positionMargin);
    const BE1::Vec3 viewMin = viewCenter - viewExtents;
    const BE1::Vec3 viewMax = viewCenter + viewExtents;
    if (!viewMin.IsFinite() || !viewMax.IsFinite()) {
        return bounds;
    }

    const float minDepth = -viewMax.z;
    const float maxDepth = -viewMin.z;
    if (maxDepth < params.nearDepth || minDepth > params.farDepth) {
        return {};
    }

    const float clippedMinDepth = BE1::Max(minDepth, params.nearDepth);
    const float clippedMaxDepth = BE1::Min(maxDepth, params.farDepth);
    const float minSlice = static_cast<float>(BE1::Math::Log2OnePlus((static_cast<double>(clippedMinDepth) - params.nearDepth) / params.depthScale) * params.slicesPerExponent);
    const float maxSlice = static_cast<float>(BE1::Math::Log2OnePlus((static_cast<double>(clippedMaxDepth) - params.nearDepth) / params.depthScale) * params.slicesPerExponent);
    bounds.froxelMinMax.z = PackVFogFroxelRange(minSlice, maxSlice, params.sliceCount);

    // 원근 투영의 near plane 을 걸치면 XY 는 전체 범위를 유지하고 Z 만 제한한다.
    if (!orthogonal && minDepth <= cameraNearDepth) {
        return bounds;
    }

    BE1::Vec2 uvMin(FLT_MAX, FLT_MAX);
    BE1::Vec2 uvMax(-FLT_MAX, -FLT_MAX);
    const uint32_t depthCount = orthogonal ? 1u : 2u;
    for (uint32_t depthIndex = 0; depthIndex < depthCount; ++depthIndex) {
        const float depth = depthIndex == 0 ? clippedMinDepth : clippedMaxDepth;

        // 현재 카메라 투영은 XY 축을 섞지 않으므로 각 깊이의 대각 두 점으로 범위를 구한다.
        for (uint32_t cornerIndex = 0; cornerIndex < 2; ++cornerIndex) {
            const BE1::Vec3 &corner = cornerIndex == 0 ? viewMin : viewMax;
            const BE1::Vec4 clip = projMatrix * BE1::Vec4(corner.x, corner.y, -depth, 1.0f);

            if (!clip.IsFinite() || clip.w <= 0.0f) {
                return bounds;
            }

            const float invW = 1.0f / clip.w;
            const BE1::Vec2 uv(clip.x * invW * 0.5f + 0.5f, 0.5f - clip.y * invW * 0.5f);
            uvMin.x = BE1::Min(uvMin.x, uv.x);
            uvMin.y = BE1::Min(uvMin.y, uv.y);
            uvMax.x = BE1::Max(uvMax.x, uv.x);
            uvMax.y = BE1::Max(uvMax.y, uv.y);
        }
    }

    if (uvMax.x < 0.0f || uvMin.x > 1.0f || uvMax.y < 0.0f || uvMin.y > 1.0f) {
        return {};
    }

    bounds.froxelMinMax.x = PackVFogFroxelRange(uvMin.x * params.tileCount.x, uvMax.x * params.tileCount.x, params.tileCount.x);
    bounds.froxelMinMax.y = PackVFogFroxelRange(uvMin.y * params.tileCount.y, uvMax.y * params.tileCount.y, params.tileCount.y);
    return bounds;
}

void RenderWorld::PrepareLocalFogVolumeBounds(RenderFrame *frame, const RenderCamera *renderCamera, FrameCamera *frameCamera) {
    uint32_t remaining = frameCamera->numFrameLocalFogVolumes;
    if (remaining == 0) {
        return;
    }

    PROFILER_CPU_SCOPED_EVENT("RenderWorld::PrepareLocalFogVolumeBounds");

    const RenderCamera::Desc &cameraDesc = renderCamera->GetDesc();
    const BE1::Mat4 &viewMatrix = renderCamera->GetViewMatrix();
    const BE1::Mat4 &projMatrix = renderCamera->GetProjMatrix();
    const VFogParams &params = frameCamera->fog.volumetric.vfogParams;

    for (FrameLocalFogVolume &volume : frame->GetFrameLocalFogVolumes(frameCamera->firstFrameLocalFogVolume)) {
        volume.froxelBounds = ComputeLocalFogVolumeBounds(volume, viewMatrix, projMatrix, cameraDesc.orthogonal, cameraDesc.zNear, params);
        if (--remaining == 0) {
            break;
        }
    }
}

bool RenderWorld::DrawCamera(RenderFrame *frame, RenderCamera *renderCamera, FrameCamera *frameCamera) {
    PROFILER_CPU_SCOPED_EVENT("RenderWorld::DrawCamera");

    // RenderObject 중에서 컬링한 오브젝트를 프레임 스냅샷에 FrameObject 로 등록한다.
    FindFrameObjects(frame, renderCamera, frameCamera);

    // RenderLight 중에서 컬링한 라이트를 프레임 스냅샷에 FrameLight 로 등록한다.
    FindFrameLights(frame, renderCamera, frameCamera);

    // 각 CSM split 의 receiver 영역으로 directional shadow 투영을 준비하고 caster 를 수집한다.
    SetupFrameCascadedShadow(frame, renderCamera, frameCamera);

    // local shadow 들을 우선순위에 따라 atlas 에 타일을 할당하고 atlas 는 frameCamera 에 등록한다.
    SetupFrameShadowAtlas(frame, renderCamera, frameCamera);

    // RenderObject 중에서 shadow caster 가 될 오브젝트들을 프레임 스냅샷에 FrameObject 로 등록한다.
    // 카메라에 보이진 않지만 shadow caster 가 될 수 있는 오브젝트도 공통 FrameObject 로 등록한다.
    FindLocalShadowCasters(frame, renderCamera, frameCamera);

    // frameObjects 중에서 mesh surface 들을 frameCamera->frameSurfs 에 추가한다.
    AddMeshes(frame, renderCamera, frameCamera);

    // visibleLights 들로 GPU light culling 데이터를 구성한다.
    const RenderCamera::Desc &cameraDesc = renderCamera->GetDesc();
    const float lightNearDepth = frameCamera->fog.volumetric.HasLightScattering() ? BE1::Min(cameraDesc.zNear, frameCamera->fog.volumetric.vfogParams.nearDepth) : cameraDesc.zNear;
    LightCullingBuilder::Build(frame, frameCamera, lightNearDepth, cameraDesc.zFar);

    // frameObjects 중에서 text mesh 를 frameCamera->frameSurfs 에 추가한다.
    AddTextMeshes(frame, renderCamera, frameCamera);

    // Add drawing surface of skybox.
    AddSkyBoxMeshes(frame, renderCamera, frameCamera);

    // Transparent SSR receiver 를 확인하고 프레임 데이터를 준비한다.
    SetupFrameTransparentSSR(frame, renderCamera, frameCamera);

    // Ocean surface 와 query 정보를 프레임 데이터에 등록한다.
    RegisterFrameOceanSurface(frame);

    // 카메라의 렌더 패스를 구성한다.
    BuildCameraPasses(frame, frameCamera);

    // Post-Opaque 본 패스와 transparent SSR receiver prepass 에 사용할 ocean pipeline 을 준비한다.
    PrepareOceanSurfacePipeline(frameCamera, frame->GetRenderFrameSettings().indirectLighting);

    // 표면 패스와 바다가 정해진 뒤 프레임의 대기 설정과 하늘 렌더링 데이터를 준비한다.
    SetupFrameAtmosphereSky(frame, renderCamera, frameCamera);

    // 안개 또는 불투명 표면의 AP 를 전체 화면에서 합성하기 위한 PSO 를 준비한다.
    PrepareFogComposite(frameCamera);

    // 카메라의 debug draw 데이터를 구성한다.
    BuildDebugDraw(frame, frameCamera);

    // 렌더링 커맨드에 frameCamera 를 기록한다.
    if (!frame->CmdDrawCamera(frameCamera)) {
        return false;
    }

    viewCount++;
    return true;
}

void RenderWorld::SetupFrameTransparentSSR(RenderFrame *frame, RenderCamera *renderCamera, FrameCamera *frameCamera) {
    if (!frameCamera->traceTransparentSSR) {
        return;
    }

    bool hasReceiver = hasOceanSurface && !oceanSurface.desc.surface.wireframe && !BE1::HasFlag(frameCamera->flags, RenderCamera::Flag::StaticOnly);

    for (uint32_t i = 0; !hasReceiver && i < frameCamera->numFrameSurfs; ++i) {
        const FrameSurf *surf = frameCamera->frameSurfs[i];
        if (!BE1::HasFlag(surf->flags, FrameSurf::Flag::CameraVisible) || surf->material->GetRenderingMode() != Material::RenderingMode::Blend) {
            continue;
        }

        const SharedPtr<ShaderTemplate> &shader = surf->material->GetShaderTemplate();
        hasReceiver = shader &&
            shader->SupportsFeature(ShaderProgram::Prepass, ShaderFeature::TransparentSSRPrepass) &&
            shader->SupportsFeature(ShaderProgram::Prepass, ShaderFeature::OutputNormal) &&
            shader->SupportsFeature(ShaderProgram::Prepass, ShaderFeature::OutputVelocity) &&
            shader->SupportsFeature(ShaderProgram::Prepass, ShaderFeature::OutputRoughness);
    }

    bool transparentSSRResourcesReady = false;
    if (hasReceiver) {
        transparentSSRResourcesReady = renderCamera->EnsureTransparentSSRResources(frameCamera->renderWidth, frameCamera->renderHeight, RenderContext::activeContext->GetMainRTDepthFormat(), frame->GetRenderFrameSettings().ssrResolutionMode, true);

        frameCamera->transparentSSRDepthTexture = renderCamera->GetCurrentTransparentSSRDepthTexture();
        frameCamera->transparentSSRPreviousDepthTexture = renderCamera->GetPreviousTransparentSSRDepthTexture();
        frameCamera->transparentSSRNormalRoughnessTexture = renderCamera->GetTransparentSSRNormalRoughnessTexture();
        frameCamera->transparentSSRVelocityTexture = renderCamera->GetTransparentSSRVelocityTexture();
        frameCamera->transparentSSRPreviousTemporalReflectionTexture = renderCamera->GetPreviousTransparentSSRTemporalReflectionTexture();
        frameCamera->transparentSSRCurrentTemporalReflectionTexture = renderCamera->GetCurrentTransparentSSRTemporalReflectionTexture();
        frameCamera->transparentSSRUpsampledReflectionTexture = renderCamera->GetTransparentSSRUpsampledReflectionTexture();
        frameCamera->transparentSSRTemporalHistoryValid = renderCamera->IsTransparentSSRTemporalHistoryValid();
    }
    frameCamera->traceTransparentSSR &= transparentSSRResourcesReady;
    frameCamera->accumulateTransparentSSR &= transparentSSRResourcesReady;
}

void RenderWorld::BuildCameraPasses(RenderFrame *frame, FrameCamera *frameCamera) {
    const bool allowAsyncPSOBuild = !BE1::HasFlag(frameCamera->flags, RenderCamera::Flag::DisableAsyncPSOBuild);

    // CSM 렌더 패스를 구성한다.
    if (frameCamera->frameCascadedShadow) {
        renderPassBuilder.BuildShadowCascadePasses(frame, frameCamera, allowAsyncPSOBuild);
    }

    // 갱신할 local shadow 의 view 들만 렌더 패스를 구성한다.
    FrameShadowAtlas *frameShadowAtlas = frameCamera->frameShadowAtlas;
    if (frameShadowAtlas) {
        for (uint32_t shadowIndex = 0; shadowIndex < frameShadowAtlas->numShadows; ++shadowIndex) {
            const FrameLocalShadow &shadow = frameShadowAtlas->shadows[shadowIndex];
            if (shadow.updateDepth) {
                const uint32_t endShadowView = shadow.firstShadowView + shadow.numShadowViews;
                for (uint32_t shadowViewIndex = shadow.firstShadowView; shadowViewIndex < endShadowView; ++shadowViewIndex) {
                    renderPassBuilder.BuildLocalShadowPass(frame, frameShadowAtlas, shadowViewIndex, allowAsyncPSOBuild);
                }
            }
        }
    }

    // 장면 렌더 패스를 구성한다.
    renderPassBuilder.BuildScenePasses(frame, frameCamera);
}

// Receiver sphere 로 cascade 투영 영역을 계산한다. near 밖 caster 는 depth clamp 로 처리한다.
static bool CalcCSMCascadeProjection(CSMCascade &cascade, const BE1::Mat3 &lightAxis, const BE1::Sphere &receiverSphere, uint32_t resolution, uint32_t borderTexels, float &invDepthRange) {
    const float radius = receiverSphere.Radius();
    if (radius <= 0.0f) {
        return false;
    }

    if (resolution <= 2 * borderTexels) {
        return false;
    }

    const uint32_t usableResolution = resolution - 2 * borderTexels;
    cascade.worldUnitsPerTexel = 2.0f * radius / static_cast<float>(usableResolution);
    if (cascade.worldUnitsPerTexel <= 0.0f) {
        return false;
    }

    // sphere radius 가 차지하는 (border 를 포함한) shadow map XY 크기를 계산한다.
    const float shadowMapExtent = static_cast<float>(resolution) * cascade.worldUnitsPerTexel * 0.5f;

    const BE1::Vec3 &sphereCenter = receiverSphere.Center();

    // world-space sphere center 의 light-space 좌표를 구한다. XY 는 texel grid 에 snap 한다.
    const float distLeft = BE1::Math::Snap(lightAxis[EngineAxis::Left].Dot(sphereCenter), cascade.worldUnitsPerTexel);
    const float distUp = BE1::Math::Snap(lightAxis[EngineAxis::Up].Dot(sphereCenter), cascade.worldUnitsPerTexel);
    const float distForward = lightAxis[EngineAxis::Forward].Dot(sphereCenter);

    // sphere 경계가 부동소수점 오차로 잘리지 않도록 depth 범위에 여유를 둔다.
    // caster 출입이나 sphere 중심 이동이 depthRange 를 바꾸지 않도록 반경에서 직접 계산한다.
    const float depthPadding = BE1::Max(0.001f, 2.0f * radius * 0.0001f);
    const float depthExtent = radius + depthPadding;
    const float depthMax = distForward + depthExtent;
    invDepthRange = 0.5f / depthExtent;

    // caster 컬링에도 투영 행렬과 같은 snap 된 중심을 사용한다. 광원 near 밖의 caster 는 depth clamp 로 보존한다.
    cascade.lightSpaceCenter = BE1::Vec3(distForward, distLeft, distUp);
    cascade.lightSpaceExtents = BE1::Vec3(depthExtent, shadowMapExtent, shadowMapExtent);

    // receiver sphere 만으로 reverse-Z (near 1, far 0) view-projection matrix 를 완성한다.
    const float invExtent = 1.0f / shadowMapExtent;
    cascade.viewProjMatrix[0] = BE1::Vec4(lightAxis[EngineAxis::Left] * -invExtent, distLeft * invExtent);
    cascade.viewProjMatrix[1] = BE1::Vec4(lightAxis[EngineAxis::Up] * invExtent, -distUp * invExtent);
    cascade.viewProjMatrix[2] = BE1::Vec4(lightAxis[EngineAxis::Forward] * -invDepthRange, depthMax * invDepthRange);
    cascade.viewProjMatrix[3] = BE1::Vec4(0.0f, 0.0f, 0.0f, 1.0f);

    return true;
}

static float3x4 BuildWorldToShadowCoordMatrix(const BE1::Mat4 &viewProjMatrix) {
    float3x4 matrix;
    for (int column = 0; column < 4; column++) {
        // D3D texture UV: clip XY [-1, 1] -> [0, 1], Y 는 반전. Depth 는 이미 [0, 1] 이다.
        matrix.m[0][column] = 0.5f * (viewProjMatrix[0][column] + viewProjMatrix[3][column]);
        matrix.m[1][column] = 0.5f * (-viewProjMatrix[1][column] + viewProjMatrix[3][column]);
        matrix.m[2][column] = viewProjMatrix[2][column];
    }
    return matrix;
}

void RenderWorld::SetupFrameCascadedShadow(RenderFrame *frame, const RenderCamera *renderCamera, FrameCamera *frameCamera) {
    PROFILER_CPU_SCOPED_EVENT("RenderWorld::SetupFrameCascadedShadow");

    // frameDirectionalLights 중에서 그림자를 투영하는 첫 번째 라이트를 선택한다.
    uint32_t lightIndex = 0;
    while (lightIndex < frameCamera->numFrameDirectionalLights && !BE1::HasFlag(frameCamera->frameDirectionalLights[lightIndex]->flags, RenderLight::Flag::CastShadows)) {
        ++lightIndex;
    }

    if (lightIndex == frameCamera->numFrameDirectionalLights) {
        return;
    }

    const FrameLight *directionalLight = frameCamera->frameDirectionalLights[lightIndex];

    const RenderFrameSettings &frameSettings = frame->GetRenderFrameSettings();
    const RenderCamera::Desc &cameraDesc = renderCamera->GetDesc();
    const float csmMaxDistance = BE1::Min(cameraDesc.zFar, frameSettings.csmMaxDistance); // CSM 최대 거리
    if (!frameSettings.shadows || csmMaxDistance <= cameraDesc.zNear) {
        return;
    }

    const RenderContext *renderContext = RenderContext::activeContext;
    RHI::Texture *depthTexture = renderContext->GetCSMDepthTexture();
    if (!depthTexture) {
        return;
    }

    const uint32_t shadowMapResolution = renderContext->GetCSMResolution();
    constexpr float referenceUsableResolution = static_cast<float>(RenderFrameSettings::ShadowMapReferenceResolution - 2 * RenderFrameSettings::ShadowMapReferenceBorderTexels);
    constexpr float filterRadiusScale = RenderFrameSettings::ShadowMapReferenceMaxRadius / referenceUsableResolution;
    const uint32_t shadowMapBorderTexels = frameSettings.shadowMapQuality < 3 ? 2 : CalcShadowMapBorderTexels(shadowMapResolution, filterRadiusScale);

    FrameCascadedShadow *frameCascadedShadow = new (frame->MemAlloc(sizeof(FrameCascadedShadow))) FrameCascadedShadow();
    frameCascadedShadow->cascadeCount = frameSettings.csmCascadeCount;
    frameCascadedShadow->lightAxis = directionalLight->axis;

    // cascade 별 distance 를 계산한다.
    ComputeCSMSplitDistances(cameraDesc.zNear, csmMaxDistance, frameSettings.csmDistributionExponent, frameCascadedShadow->cascadeCount, frameCascadedShadow->splitDistances);

    // 카메라 near plane 앞의 fog 도 그림자를 받도록 CSM 투영 영역과 caster 수집 범위를 확장한다.
    // fog 설정이 다른 cascade 의 경계에 영향을 주지 않도록 카메라 zNear 로 분할한 뒤 첫 구간의 시작 깊이만 조정한다.
    if (frameCamera->fog.volumetric.HasLightScattering() && (frameCamera->fog.volumetric.vfogLightingParams.flags & VFogFlag::Shadows) != 0 &&
        BE1::HasFlag(directionalLight->flags, RenderLight::Flag::CastVolumetricShadows)) {
        frameCascadedShadow->splitDistances[0] = BE1::Min(cameraDesc.zNear, frameCamera->fog.volumetric.vfogParams.nearDepth);
    }

    // 모든 cascade 의 caster 검사에 사용할 전체 CSM view planes 를 구한다. 단일 cascade 는 아래에서 구와 함께 계산한다.
    // 월드 공간 평면을 이 배열에 직접 쓰고 PrepareCasterCulling 에서 광원 공간으로 한 번 변환한다.
    const bool singleCascade = frameCascadedShadow->cascadeCount == 1;
    if (!singleCascade) {
        renderCamera->CalcSlicedViewVolume(frameCascadedShadow->splitDistances[0], csmMaxDistance, nullptr, frameCascadedShadow->lightSpaceViewPlanes);
    }

    // 각 cascade 의 receiver 범위로 projection 과 caster 컬링 경계를 함께 정한다.
    float cascadeConstantBias[RenderFrameSettings::CSMCascadeMaxCount] = {};
    float constantDepthBiasInWorld = 0.0f;
    for (uint32_t cascadeIndex = 0; cascadeIndex < frameCascadedShadow->cascadeCount; cascadeIndex++) {
        // blending 중인 cascade 는 이전 receiver 구간까지 포함하여 map coverage overlap 을 보장한다.
        const uint32_t nearSplitIndex = cascadeIndex > 0 && frameSettings.csmBlendFraction > 0.0f ? cascadeIndex - 1 : cascadeIndex;
        const float cascadeNear = frameCascadedShadow->splitDistances[nearSplitIndex];
        const float cascadeFar = frameCascadedShadow->splitDistances[cascadeIndex + 1];

        BE1::Sphere cascadeSphere;
        renderCamera->CalcSlicedViewVolume(cascadeNear, cascadeFar, &cascadeSphere, singleCascade ? frameCascadedShadow->lightSpaceViewPlanes : nullptr);

        CSMCascade &cascade = frameCascadedShadow->cascades[cascadeIndex];
        float invDepthRange;
        if (!CalcCSMCascadeProjection(cascade, frameCascadedShadow->lightAxis, cascadeSphere, shadowMapResolution, shadowMapBorderTexels, invDepthRange)) {
            return;
        }

        cascade.depthDSV = renderContext->GetCSMDepthSliceDSV(cascadeIndex);

        // 표면의 비교 깊이에 더할 bias 는 모든 cascade 에서 같은 월드 거리가 되도록 변환한다.
        float &constantDepthBiasFraction = cascadeConstantBias[cascadeIndex];
        if (cascadeIndex == 0) {
            constantDepthBiasFraction = frameSettings.csmConstantDepthBiasFraction;
            if (frameSettings.shadowMapQuality == 3) {
                constantDepthBiasFraction *= BE1::Max(1.0f, frameSettings.csmFilterRadius);
            }

            const float depthRange = 2.0f * cascade.lightSpaceExtents[EngineAxis::Forward];
            constantDepthBiasInWorld = constantDepthBiasFraction * depthRange;
        } else {
            constantDepthBiasFraction = constantDepthBiasInWorld * invDepthRange;
        }

        // worldToShadowCoordMatrix * worldPos = shadowCoord (UV.xy, depth.z).
        // near 밖 caster 는 depth clamp 로 처리하므로 caster 수집 후 projection 을 바꾸지 않는다.
        frameCascadedShadow->shaderData.worldToShadowCoordMatrices[cascadeIndex] = BuildWorldToShadowCoordMatrix(cascade.viewProjMatrix);
    }

    // csmFilterRadius 는 reference resolution 기준으로 되어 있으므로 shadow map resolution 에 맞추기 위해 scale 값을 계산한다.
    const float shadowMapUsableResolution = static_cast<float>(shadowMapResolution - 2 * shadowMapBorderTexels);
    const float filterResolutionScale = shadowMapUsableResolution / referenceUsableResolution;

    const float maxFilterRadius = frameSettings.csmFilterRadius * filterResolutionScale;
    const float cascade0FilterRadiusInWorld = maxFilterRadius * frameCascadedShadow->cascades[0].worldUnitsPerTexel;

    // 각 cascade 의 filter radius 를 cascade 0 와 동일한 월드 반경이 되도록 texel 단위로 계산한다.
    float cascadeFilterRadii[RenderFrameSettings::CSMCascadeMaxCount] = { 1.0f, 1.0f, 1.0f, 1.0f };

    for (uint32_t cascadeIndex = 0; cascadeIndex < frameCascadedShadow->cascadeCount; cascadeIndex++) {
        const float worldUnitsPerTexel = frameCascadedShadow->cascades[cascadeIndex].worldUnitsPerTexel;
        cascadeFilterRadii[cascadeIndex] = cascade0FilterRadiusInWorld / worldUnitsPerTexel;
    }

    frameCascadedShadow->depthTexture = depthTexture;

    frameCascadedShadow->shaderData.textureIndex = depthTexture->GetBindlessIndex(RHI::ViewType::SRV, renderContext->GetCSMDepthSRV());
    frameCascadedShadow->shaderData.cascadeFilterRadii = float4(cascadeFilterRadii);
    frameCascadedShadow->shaderData.cascadeConstantBias = float4(cascadeConstantBias);

    const float texelSize = 1.0f / shadowMapResolution;
    frameCascadedShadow->shaderData.texelSize = texelSize;
    frameCascadedShadow->shaderData.cascade0NormalBiasWS = frameSettings.csmReceiverNormalBias * frameCascadedShadow->cascades[0].worldUnitsPerTexel;
    frameCascadedShadow->shaderData.normalizedBorder = shadowMapBorderTexels * texelSize;
    const float usableMapWidth = 1.0f - 2.0f * frameCascadedShadow->shaderData.normalizedBorder;
    const float cascadeBlendWidth = usableMapWidth * frameSettings.csmBlendFraction;
    frameCascadedShadow->shaderData.invBlendWidth = cascadeBlendWidth > 0.0f ? 1.0f / cascadeBlendWidth : 0.0f;

    float receiverViewMargin = 0.0f;
    if (!singleCascade) {
        // 중복 제거 시 jitter 가 없는 VFog 와 jitter 가 적용된 표면의 receiver 를 모두 포함한다.
        const float jitterX = BE1::Math::Abs(frameCamera->ndcJitter.x / frameCamera->projectionScaleBiasXY.x);
        const float jitterY = BE1::Math::Abs(frameCamera->ndcJitter.y / frameCamera->projectionScaleBiasXY.y);
        receiverViewMargin = (jitterX + jitterY) * (cameraDesc.orthogonal ? 1.0f : csmMaxDistance);
    }
    frameCascadedShadow->PrepareCasterCulling(frameSettings, cascadeFilterRadii, receiverViewMargin);

    // 바다와 볼류메트릭 안개는 가시 객체의 worldAABB 밖에서도 그림자를 샘플링할 수 있다.
    uint32_t casterCascadeCount = frameCascadedShadow->cascadeCount;
    if (!singleCascade && !hasOceanSurface && !frameCamera->fog.volumetric.HasLightScattering() && !frameCamera->worldAABB.IsCleared()) {
        const BE1::Mat3 &lightAxis = frameCascadedShadow->lightAxis;
        const BE1::Vec3 center = frameCamera->worldAABB.Center();
        const BE1::Vec3 extents = frameCamera->worldAABB[1] - center;
        const BE1::Vec3 receiverCenter = lightAxis.TransposedMulVec(center);
        const BE1::Vec3 receiverExtents(extents.AbsDot(lightAxis[0]), extents.AbsDot(lightAxis[1]), extents.AbsDot(lightAxis[2]));

        // halfWidth 는 전환 영역과 샘플링 여유를 뺀 XY 반폭이며 Z 반폭보다 작다.
        // 모든 receiver 가 이 범위 안이면 셰이더의 첫 번째/두 번째 유효 cascade 검색은 여기서 끝난다.
        for (uint32_t i = 0; i + 1 < casterCascadeCount; ++i) {
            const BE1::Vec3 offset = (receiverCenter - frameCascadedShadow->cascades[i].lightSpaceCenter).Abs();
            if ((offset + receiverExtents).MaxComponent() < frameCascadedShadow->overlaps[i].halfWidth) {
                casterCascadeCount = i + 1;
                break;
            }
        }
    }

    // RenderObject 를 한 번 순회하여 caster 와 cascade mask 를 수집한다. 비어 있는 slice 도 기존대로 clear 한다.
    const uint8_t cascadeMask = static_cast<uint8_t>(BIT(casterCascadeCount) - 1);
    FindDirectionalShadowCasters(frame, renderCamera, frameCascadedShadow, cascadeMask);

    const float farFadeRange = (csmMaxDistance - cameraDesc.zNear) * frameSettings.csmFadeFraction;
    frameCascadedShadow->shaderData.farFadeStart = csmMaxDistance - farFadeRange;
    frameCascadedShadow->shaderData.invFarFadeRange = 1.0f / farFadeRange;

    frameCamera->frameCascadedShadow = frameCascadedShadow;
    frameCamera->shadowedDirectionalLightIndex = lightIndex;
}

static float CalcDirectionalShadowSquaredLODErrorLimit(const FrameCascadedShadow *cascadedShadow, uint8_t shadowCascadeMask, const BE1::Mat3x4 &worldMatrix, float shadowTexelErrorLimit) {
    float finestWorldUnitsPerTexel = 0.0f;

    for (uint32_t cascadeIndex = 0; cascadeIndex < cascadedShadow->cascadeCount; cascadeIndex++) {
        const uint8_t cascadeBit = static_cast<uint8_t>(BIT(cascadeIndex));
        if ((shadowCascadeMask & cascadeBit) == 0) {
            continue;
        }

        const float worldUnitsPerTexel = cascadedShadow->cascades[cascadeIndex].worldUnitsPerTexel;
        if (finestWorldUnitsPerTexel == 0.0f || worldUnitsPerTexel < finestWorldUnitsPerTexel) {
            finestWorldUnitsPerTexel = worldUnitsPerTexel;
        }
    }

    if (finestWorldUnitsPerTexel <= 0.0f) {
        return 0.0f;
    }

    float cascadePixelsPerWorldUnit = 1.0f / finestWorldUnitsPerTexel;
    return CalcLocalLODErrorLimitSqr(worldMatrix, cascadePixelsPerWorldUnit, shadowTexelErrorLimit);
}

void RenderWorld::FindDirectionalShadowCasters(RenderFrame *frame, const RenderCamera *renderCamera, const FrameCascadedShadow *cascadedShadow, uint8_t cascadeMask) {
    PROFILER_CPU_SCOPED_EVENT("RenderWorld::FindDirectionalShadowCasters");

    const RenderCamera::Desc &cameraDesc = renderCamera->GetDesc();
    const bool renderStaticOnly = BE1::HasFlag(cameraDesc.flags, RenderCamera::Flag::StaticOnly);
    const float meshLODPixelError = frame->GetRenderFrameSettings().meshLODPixelError;

    for (RenderObject *renderObject : renderObjects) {
        if (!renderObject || !renderObject->desc.meshInstance || !BE1::HasFlag(renderObject->desc.flags, RenderObject::Flag::CastShadows)) {
            continue;
        }

        if (!IsRenderLayerVisible(cameraDesc.layerMask, renderObject->desc.layer)) {
            continue;
        }

        if (renderStaticOnly && !BE1::HasFlag(renderObject->desc.flags, RenderObject::Flag::Static)) {
            continue;
        }

        const uint8_t shadowCascadeMask = cascadedShadow->FilterCasterCascadeMask(renderObject->worldAABB, cascadeMask);

        // 오브젝트가 모든 캐스캐이드에서 컬링되면 shadow-map 에 그릴 필요가 없다.
        if (shadowCascadeMask == 0) {
            continue;
        }

        FrameObject *frameObject = RegisterFrameObject(frame, renderObject);
        if (!frameObject) {
            continue;
        }

        // 카메라에 안 보이는 caster 는 shadow 에 현재 world matrix 만 필요하다.
        // 공용 ShaderSurface 가 prevWorldMatrix 도 업로드하므로 현재 행렬로 초기화한다.
        if (!frameObject->IsVisible()) {
            frameObject->worldMatrix = renderObject->GetWorldMatrix();
            frameObject->prevWorldMatrix = frameObject->worldMatrix;

            if (frameObject->meshLOD < 0 && meshLODPixelError > 0.0f) {
                const Mesh *mesh = frameObject->meshInstance->GetSourceMesh().get();
                if (mesh && mesh->HasLODs()) {
                    // 오브젝트를 그릴 cascade 중 가장 정밀한 shadow map 의 texel 단위로 카메라와 같은 허용 오차를 적용한다.
                    frameObject->squaredLODErrorLimit = CalcDirectionalShadowSquaredLODErrorLimit(cascadedShadow, shadowCascadeMask, frameObject->worldMatrix, meshLODPixelError);
                }
            }
        }

        frameObject->shadowCascadeMask |= shadowCascadeMask;
    }
}

static float CalcLocalShadowTexelsPerWorldUnit(const FrameLocalShadowView &shadowView, float minDepth) {
    const BE1::Frustum &frustum = shadowView.frustum;

    // 광원 near plane 에 걸치거나 뒤에 있는 caster 는 카메라 LOD 와 동일하게 LOD 0 를 사용한다.
    if (minDepth <= frustum.GetNearDistance()) {
        return 0.0f;
    }

    // border 만큼 확장된 frustum 과 실제 할당된 전체 tile 크기를 함께 사용한다.
    // 할당 실패로 낮아진 해상도도 반영하며 border 를 이중으로 차감하지 않는다.
    const float projectedTexels = 0.5f * frustum.GetFarDistance() * BE1::Max(shadowView.tileRect.w / frustum.GetLeft(), shadowView.tileRect.h / frustum.GetUp());
    return projectedTexels / minDepth;
}

void RenderWorld::FindLocalShadowCasters(RenderFrame *frame, const RenderCamera *renderCamera, FrameCamera *frameCamera) {
    PROFILER_CPU_SCOPED_EVENT("RenderWorld::FindLocalShadowCasters");

    // 현재 카메라에서 갱신할 shadow 의 caster 참조만 수집한다.
    localShadowCasterRefs.SetCount(0, false);

    FrameShadowAtlas *frameShadowAtlas = frameCamera->frameShadowAtlas;
    if (!frameShadowAtlas || frameShadowAtlas->numShadowViews == 0) {
        return;
    }

    // 모든 그림자가 기존 depth 를 사용한다면 caster 오브젝트 순회와 컬링 준비도 생략한다.
    bool hasUpdates = false;
    for (uint32_t shadowIndex = 0; shadowIndex < frameShadowAtlas->numShadows; ++shadowIndex) {
        if (frameShadowAtlas->shadows[shadowIndex].updateDepth) {
            hasUpdates = true;
            break;
        }
    }

    if (!hasUpdates) {
        return;
    }

    const RenderCamera::Desc &cameraDesc = renderCamera->GetDesc();
    const bool renderStaticOnly = BE1::HasFlag(cameraDesc.flags, RenderCamera::Flag::StaticOnly);

    const BE1::Plane *viewPlanes = frameCamera->fog.volumetric.HasLightScattering() ? frameCamera->fog.volumetric.lightReceiverViewPlanes : renderCamera->GetViewPlanes();
    const float meshLODPixelError = frame->GetRenderFrameSettings().meshLODPixelError;

    // 전체 render objects 를 순회하면서 shadow caster 가 될 수 있는 오브젝트들은 frame object 로 등록한다.
    for (RenderObject *renderObject : renderObjects) {
        if (!renderObject || !renderObject->desc.meshInstance || !BE1::HasFlag(renderObject->desc.flags, RenderObject::Flag::CastShadows)) {
            continue;
        }

        if (!IsRenderLayerVisible(cameraDesc.layerMask, renderObject->desc.layer) ||
            (renderStaticOnly && !BE1::HasFlag(renderObject->desc.flags, RenderObject::Flag::Static))) {
            continue;
        }

        if (renderObject->worldAABB.IsCleared()) {
            continue;
        }

        FrameObject *frameObject = nullptr;
        bool calcShadowLOD = false;
        bool useFinestLOD = false;
        float finestTexelsPerWorldUnit = 0.0f;
        LocalShadowCasterCuller casterCuller(renderObject->worldAABB, viewPlanes);

        for (uint32_t shadowIndex = 0; shadowIndex < frameShadowAtlas->numShadows; ++shadowIndex) {
            const FrameLocalShadow &shadow = frameShadowAtlas->shadows[shadowIndex];
            if (!shadow.updateDepth) {
                continue;
            }

            const FrameLight &light = *shadow.light;
            const bool staticShadows = BE1::HasFlag(light.flags, RenderLight::Flag::StaticShadows);
            if (staticShadows && !BE1::HasFlag(renderObject->desc.flags, RenderObject::Flag::Static)) {
                // static shadows 는 static 오브젝트만 caster 로 삼는다.
                continue;
            }
            const float *viewPlaneToOriginDistances = staticShadows ? nullptr : shadow.viewPlaneToOriginDistances;

            // Point 라이트의 영향 범위는 광원당 한 번 검사하고, 통과한 경우에만 6면에 접근한다.
            if (light.type == RenderLight::Type::Point && casterCuller.CullPointLight(light.origin, shadow.squaredRadius)) {
                continue;
            }

            bool registrationFailed = false;
            const uint32_t endShadowView = shadow.firstShadowView + shadow.numShadowViews;
            for (uint32_t shadowViewIndex = shadow.firstShadowView; shadowViewIndex < endShadowView; ++shadowViewIndex) {
                FrameLocalShadowView &shadowView = frameShadowAtlas->shadowViews[shadowViewIndex];

                // shadow frustum 과 카메라 view volume 기준으로 shadow caster 를 컬링한다.
                // static shadows 일 경우 카메라 view volume 과 무관하게 shadow frustum 전체의 caster 를 수집한다.
                float minDepth;
                if (casterCuller.Cull(shadowView, viewPlaneToOriginDistances, minDepth)) {
                    continue;
                }

                if (!frameObject) {
                    const bool alreadyRegistered = IsFrameObjectRegisteredInCurrentView(renderObject);
                    frameObject = RegisterFrameObject(frame, renderObject);
                    if (!frameObject) {
                        registrationFailed = true;
                        break;
                    }

                    if (!alreadyRegistered) {
                        // shadow caster 전용 객체에는 motion history 가 필요 없지만 공통 surface 업로드를 위해 두 행렬을 초기화한다.
                        frameObject->worldMatrix = renderObject->GetWorldMatrix();
                        frameObject->prevWorldMatrix = frameObject->worldMatrix;
                    }

                    // 이미 공유 LOD 가 0 으로 결정되었거나 LOD 를 명시한 경우 추가 계산이 필요 없다.
                    if (frameObject->meshLOD < 0 && meshLODPixelError > 0.0f && (!frameObject->NeedsRendering() || frameObject->squaredLODErrorLimit > 0.0f)) {
                        const Mesh *mesh = frameObject->meshInstance->GetSourceMesh().get();
                        calcShadowLOD = mesh && mesh->HasLODs();
                    }

                    frameObject->firstLocalShadowCasterRef = static_cast<uint32_t>(localShadowCasterRefs.Count());
                    frameObject->flags |= FrameObject::Flag::LocalShadowCaster;
                }

                if (calcShadowLOD && !useFinestLOD) {
                    const float texelsPerWorldUnit = CalcLocalShadowTexelsPerWorldUnit(shadowView, minDepth);
                    useFinestLOD = texelsPerWorldUnit <= 0.0f;
                    finestTexelsPerWorldUnit = BE1::Max(finestTexelsPerWorldUnit, texelsPerWorldUnit);
                }

                // localShadowCasterRefs 이 꽉차면 2배씩 용량을 증가시킨다.
                if (localShadowCasterRefs.Count() == localShadowCasterRefs.Capacity()) {
                    localShadowCasterRefs.Reserve(BE1::Max(256, localShadowCasterRefs.Capacity() * 2));
                }

                LocalShadowCasterRef &casterRef = localShadowCasterRefs.Alloc();
                casterRef.object = frameObject; // shadow caster object
                casterRef.shadowViewIndex = shadowViewIndex; // shadow atlas 의 shadow view index

                frameObject->numLocalShadowCasterRefs++;
            }

            // 등록 실패 시 이후 광원에서도 재시도하지 않고 다음 오브젝트로 넘어간다.
            if (registrationFailed) {
                break;
            }
        }

        if (calcShadowLOD) {
            // 모든 관련 shadow view 중 가장 정밀한 texel 밀도를 선택한 뒤 world scale 은 객체당 한 번만 적용한다.
            const float squaredShadowLODErrorLimit = useFinestLOD ? 0.0f : CalcLocalLODErrorLimitSqr(frameObject->worldMatrix, finestTexelsPerWorldUnit, meshLODPixelError);
            const bool hasSharedLOD = frameObject->IsVisible() || frameObject->shadowCascadeMask != 0;
            frameObject->squaredLODErrorLimit = hasSharedLOD ? BE1::Min(frameObject->squaredLODErrorLimit, squaredShadowLODErrorLimit) : squaredShadowLODErrorLimit;
        }
    }
}

void RenderWorld::RegisterFrameOceanSurface(RenderFrame *frame) {
    assert(frameActive);

    if (!hasOceanSurface) {
        return;
    }

    if (const FrameOceanSurface *frameOceanSurface = frame->GetFrameOceanSurface()) {
        assert(frameOceanSurface->settingsRevision == oceanSurface.revision); // 현재 한 frame 에서는 하나의 ocean simulation 만 지원한다.
        return;
    }

    FrameOceanSurface *frameOceanSurface = frame->AllocFrameOceanSurface(oceanSurface.desc.simulation, oceanSurface.desc.surface);
    if (!frameOceanSurface) {
        return;
    }
    frameOceanSurface->settingsRevision = oceanSurface.revision;

    const OceanSurfaceQueryInput *surfaceQueries = oceanSurface.queries.Ptr();
    const uint32_t surfaceQueryCount = static_cast<uint32_t>(oceanSurface.queries.Count());
    if (surfaceQueries && surfaceQueryCount > 0) {
        const int queryDataSize = static_cast<int>(surfaceQueryCount * sizeof(OceanSurfaceQueryInput));
        OceanSurfaceQueryInput *queryCopy = static_cast<OceanSurfaceQueryInput *>(frame->MemAlloc(queryDataSize));
        if (queryCopy) {
            BE1::simdProcessor->Memcpy(queryCopy, surfaceQueries, queryDataSize);

            frameOceanSurface->surfaceQueries = queryCopy;
            frameOceanSurface->surfaceQueryCount = surfaceQueryCount;
        }
    }
}

void RenderWorld::PrepareOceanSurfacePipeline(FrameCamera *frameCamera, bool indirectLighting) {
    if (!hasOceanSurface || BE1::HasFlag(frameCamera->flags, RenderCamera::Flag::StaticOnly)) {
        return;
    }

    const GpuOceanSurface::Settings &surfaceSettings = oceanSurface.desc.surface;

    const SharedPtr<ShaderTemplate> &shaderTemplate = renderSystem->GetGpuOceanSurface().GetShaderTemplate();
    if (!shaderTemplate) {
        return;
    }

    ShaderFeatureSet featureSet;
    if (frameCamera->taaResolve) {
        featureSet.EnableFeature(ShaderFeature::OutputVelocity);
    }

    if (indirectLighting && hasSkyLight && skyLight.GetDesc().enabled) {
        featureSet.EnableFeature(ShaderFeature::IndirectLighting);
    }

    GraphicsPipelineDesc graphicsPipelineDesc;
    graphicsPipelineDesc.inputLayout = nullptr;
    graphicsPipelineDesc.rasterizerStateType = surfaceSettings.wireframe ? RHI::RasterizerStateType::Wire : RHI::RasterizerStateType::SolidTwoSided;
    graphicsPipelineDesc.depthStencilStateType = frameCamera->projectionPolicy.reverseZ ? RHI::DepthStencilStateType::GEqualWrite : RHI::DepthStencilStateType::LEqualWrite;
    graphicsPipelineDesc.blendStateType = RHI::BlendStateType::Disabled;
    graphicsPipelineDesc.primitiveTopology = RHI::PrimitiveTopology::TriangleList;
    RenderContext::activeContext->GetMainRenderDest(graphicsPipelineDesc.renderDest, frameCamera->taaResolve);

    const ShaderPermutationKey permutationKey = shaderTemplate->RegisterPermutation(ShaderProgram::Main, {}, featureSet);
    const bool allowAsyncPSOBuild = !BE1::HasFlag(frameCamera->flags, RenderCamera::Flag::DisableAsyncPSOBuild);
    ShaderPipeline *shaderPipeline = shaderPipelineCache.GetGraphicsPipelinePtr(shaderTemplate, permutationKey, graphicsPipelineDesc, allowAsyncPSOBuild);
    frameCamera->oceanSurfacePSO = ShaderPipeline::GetReadyPSO(shaderPipeline);

    if (frameCamera->traceTransparentSSR) {
        ShaderFeatureSet prepassFeatureSet;
        prepassFeatureSet.EnableFeature(ShaderFeature::TransparentSSRPrepass);
        prepassFeatureSet.EnableFeature(ShaderFeature::OutputNormal);
        prepassFeatureSet.EnableFeature(ShaderFeature::OutputVelocity);
        prepassFeatureSet.EnableFeature(ShaderFeature::OutputRoughness);

        GraphicsPipelineDesc prepassPipelineDesc;
        prepassPipelineDesc.inputLayout = nullptr;
        prepassPipelineDesc.rasterizerStateType = surfaceSettings.wireframe ? RHI::RasterizerStateType::Wire : RHI::RasterizerStateType::SolidTwoSided;
        prepassPipelineDesc.depthStencilStateType = frameCamera->projectionPolicy.reverseZ ? RHI::DepthStencilStateType::GEqualWrite : RHI::DepthStencilStateType::LEqualWrite;
        prepassPipelineDesc.blendStateType = RHI::BlendStateType::Disabled;
        prepassPipelineDesc.primitiveTopology = RHI::PrimitiveTopology::TriangleList;
        prepassPipelineDesc.renderDest.renderTargetCount = 2;
        prepassPipelineDesc.renderDest.renderTargetFormats[0] = frameCamera->transparentSSRNormalRoughnessTexture->GetFormat();
        prepassPipelineDesc.renderDest.renderTargetFormats[1] = frameCamera->transparentSSRVelocityTexture->GetFormat();
        prepassPipelineDesc.renderDest.depthStencilFormat = RenderContext::activeContext->GetMainRTDepthFormat();
        prepassPipelineDesc.renderDest.sampleCount = 1;

        const ShaderPermutationKey prepassPermutationKey = shaderTemplate->RegisterPermutation(ShaderProgram::Prepass, {}, prepassFeatureSet);
        ShaderPipeline *prepassPipeline = shaderPipelineCache.GetGraphicsPipelinePtr(shaderTemplate, prepassPermutationKey, prepassPipelineDesc, allowAsyncPSOBuild);
        frameCamera->oceanSurfaceSSRPrepassPSO = ShaderPipeline::GetReadyPSO(prepassPipeline);
    }
}

FrameLight *RenderWorld::RegisterFrameLight(RenderFrame *frame, RenderLight *renderLight) {
    assert(frameActive);

    if (IsFrameLightRegisteredInCurrentView(renderLight)) {
        return nullptr;
    }

    FrameLight *frameLight = frame->AllocFrameLight(renderLight->desc.type);
    if (!frameLight) {
        return nullptr;
    }

    renderLight->viewCount = viewCount;
    frameLight->lightId = renderLight->lightId;
    frameLight->shadowRevision = renderLight->shadowRevision;

    if (renderLight->desc.type == RenderLight::Type::Point) {
        frameLight->viewProjScaleBiasMatrix[0] = renderLight->viewProjScaleBiasMatrix[0];
        frameLight->viewProjScaleBiasMatrix[1] = renderLight->viewProjScaleBiasMatrix[1];
    } else if (renderLight->desc.type == RenderLight::Type::Spot) {
        frameLight->spotCosCone = renderLight->spotCosCone;
        frameLight->spotInvCosConeDifference = renderLight->spotInvCosConeDifference;
        frameLight->spotTanOuterCone = renderLight->spotTanOuterCone;
        frameLight->axis = renderLight->desc.axis;
    } else if (renderLight->desc.type == RenderLight::Type::Directional) {
        frameLight->axis = renderLight->desc.axis;
    }
    frameLight->origin = renderLight->desc.origin;
    frameLight->range = renderLight->desc.range;
    frameLight->intensityRGB = renderLight->intensityRGB;
    frameLight->fogScatteringIntensity = renderLight->desc.fogScatteringIntensity;
    frameLight->zNear = renderLight->desc.zNear;
    frameLight->shadowConstantBias = renderLight->desc.shadowConstantBias;
    frameLight->shadowNormalBias = renderLight->desc.shadowNormalBias;
    frameLight->type = renderLight->desc.type;
    frameLight->atmosphereRole = renderLight->desc.atmosphereRole;
    frameLight->flags = renderLight->desc.flags;

    return frameLight;
}

FrameObject *RenderWorld::RegisterFrameObject(RenderFrame *frame, RenderObject *renderObject) {
    assert(frameActive);

    if (IsFrameObjectRegisteredInCurrentView(renderObject)) {
        return renderObject->frameObject;
    }

    FrameObject *frameObject = frame->AllocFrameObject();
    if (!frameObject) {
        return nullptr;
    }

    renderObject->viewCount = viewCount;
    renderObject->frameObject = frameObject;
    frameObject->meshLOD = frame->GetRenderFrameSettings().meshLOD ? renderObject->GetMeshLOD() : 0;
    frameObject->fadeOpacity = renderObject->GetFadeOpacity();
    frameObject->ditherPatternSeed = static_cast<uint8_t>(renderObject->GetIndex() & 63);
    if (renderObject->nonUniformScale) {
        frameObject->flags |= FrameObject::Flag::NonUniformScale;
    }

    if (renderObject->desc.meshInstance) {
        frameObject->meshInstance = frame->RetainMeshInstance(renderObject->desc.meshInstance);
    }

    if (frameObject->meshInstance && frameObject->meshInstance->IsSkinned() && renderObject->desc.skeleton) {
        FrameSkinnedMesh *frameSkinnedMesh = frame->AllocFrameSkinnedMesh();
        if (frameSkinnedMesh) {
            frameSkinnedMesh->space = frameObject;
            frameSkinnedMesh->meshInstance = frameObject->meshInstance;
            frameSkinnedMesh->skeleton = frame->RetainSkeleton(renderObject->desc.skeleton);
            frameObject->skinnedMesh = frameSkinnedMesh;
        }
    }

    const int numMaterials = renderObject->desc.materials.Count();
    frameObject->numMaterials = static_cast<uint16_t>(numMaterials);
    if (numMaterials > 0) {
        const Material **materials;
        if (numMaterials > COUNT_OF(frameObject->baseMaterials)) {
            materials = (const Material **)frame->MemAlloc(numMaterials * sizeof(materials[0]));
            frameObject->materials = materials;
        } else {
            materials = frameObject->baseMaterials;
        }
        for (int i = 0; i < numMaterials; ++i) {
            materials[i] = frame->RetainMaterial(renderObject->desc.materials[i]);
        }
    }

    if (renderObject->desc.text && !renderObject->desc.text->text.IsEmpty()) {
        RenderObject::TextDesc &textDesc = *(renderObject->desc.text);
        FrameText *frameText = frame->AllocFrameText();
        if (frameText) {
            frameText->space = frameObject;
            if (textDesc.font) {
                frameText->font = frame->RetainFont(textDesc.font);
            }

            int size = textDesc.text.Length() + 1;
            char *textMemPtr = (char *)frame->MemAlloc(size);
            BE1::Str::Copynz(textMemPtr, textDesc.text.c_str(), size);
            frameText->text = textMemPtr;
            frameText->textRect = textDesc.textRect;
            frameText->textShadowOffset = textDesc.textShadowOffset;
            frameText->textShadowColor = textDesc.textShadowColor;
            frameText->textParams = textDesc.textParams;
            frameText->textScale = textDesc.textScale;
            frameText->textLineSpacing = textDesc.textLineSpacing;
        }
    }

    return frameObject;
}

void RenderWorld::SetFrameObjectWorldMatrices(const RenderObject *renderObject, FrameObject *frameObject) {
    frameObject->worldMatrix = renderObject->GetWorldMatrix();

    // 바로 직전 프레임에 prevWorldMatrix 를 세팅했었다면, 움직이던 오브젝트이므로 prevWorldMatrix 를 그대로 사용한다.
    const bool hasContinuousPrevWorldMatrix = frameIndex > 0 && renderObject->prevWorldMatrixFrameIndex == frameIndex - 1;

    frameObject->prevWorldMatrix = hasContinuousPrevWorldMatrix ? renderObject->prevWorldMatrix : renderObject->desc.worldMatrix;
}

void RenderWorld::FindFrameObjects(RenderFrame *frame, const RenderCamera *renderCamera, FrameCamera *frameCamera) {
    PROFILER_CPU_SCOPED_EVENT("RenderWorld::FindFrameObjects");

    const bool skipViewCulling = frame->GetRenderFrameSettings().skipViewCulling;
    const float meshLODPixelError = frame->GetRenderFrameSettings().meshLODPixelError;
    const RenderCamera::Desc &cameraDesc = renderCamera->GetDesc();
    const bool renderStaticOnly = BE1::HasFlag(cameraDesc.flags, RenderCamera::Flag::StaticOnly);

    // 같은 프레임 데이터로 RenderScene 을 여러 번 호출하면 앞선 카메라의 FrameObject, FrameSkinnedMesh, FrameText 가 누적되어 있다.
    // 현재 카메라에서 새로 등록할 각 레코드의 범위를 구분하기 위해 시작 인덱스를 기록한다.
    frameCamera->firstFrameObjectIndex = frame->NumFrameObjects();
    frameCamera->firstFrameSkinnedMeshIndex = frame->NumFrameSkinnedMeshes();
    frameCamera->firstFrameTextIndex = frame->NumFrameTexts();

    frameCamera->worldAABB.Clear();

    // 등록된 모든 RenderObject 들을 개별 Culling 해서 프레임 데이터에 FrameObject 로 등록한다.
    for (RenderObject *renderObject : renderObjects) {
        if (!renderObject) {
            continue;
        }

        if (!IsRenderLayerVisible(cameraDesc.layerMask, renderObject->desc.layer)) {
            continue;
        }

        if (renderStaticOnly && !BE1::HasFlag(renderObject->desc.flags, RenderObject::Flag::Static)) {
            continue;
        }

        if (!skipViewCulling) {
            if (renderCamera->Cull(renderObject->worldAABB)) {
                continue;
            }
        }

        FrameObject *frameObject = RegisterFrameObject(frame, renderObject);
        if (!frameObject) {
            continue;
        }

        renderObject->visibleFrameIndex = frameIndex;

        SetFrameObjectWorldMatrices(renderObject, frameObject);
        frameObject->flags |= FrameObject::Flag::CameraVisible;

        if (frameObject->meshInstance && frameObject->meshLOD < 0 && meshLODPixelError > 0.0f) {
            const Mesh *mesh = frameObject->meshInstance->GetSourceMesh().get();
            if (mesh && mesh->HasLODs()) {
                // 같은 카메라/객체의 SubMesh 들이 사용할 허용 오차를 한 번 계산한다.
                frameObject->squaredLODErrorLimit = renderCamera->CalcLocalLODErrorLimitSqr(frameObject->worldMatrix, renderObject->GetWorldAABB(), meshLODPixelError);
            }
        }

        frameCamera->worldAABB.AddAABB(renderObject->worldAABB);
    }
}

static int SelectMeshLOD(const SubMesh *subMesh, int requestedLOD, float squaredLODErrorLimit) {
    const int numLODs = subMesh->NumLODs();
    if (requestedLOD == 0 || numLODs <= 1) {
        return 0;
    }

    if (requestedLOD > 0) {
        return BE1::Min(requestedLOD, numLODs - 1);
    }

    if (squaredLODErrorLimit <= 0.0f) {
        return 0;
    }

    for (int level = numLODs - 1; level > 0; level--) {
        const float error = subMesh->GetLODError(level);
        if (error * error <= squaredLODErrorLimit) {
            return level;
        }
    }
    return 0;
}

void RenderWorld::AddMeshes(RenderFrame *frame, const RenderCamera *renderCamera, FrameCamera *frameCamera) {
    PROFILER_CPU_SCOPED_EVENT("RenderWorld::AddMeshes");

    localShadowSurfRefs.SetCount(0, false);

    // 현재 카메라에서 새로 등록된 FrameObject 가 없으면 메시 처리를 생략한다.
    if (frame->NumFrameObjects() == frameCamera->firstFrameObjectIndex) {
        return;
    }

    skinningJointBufferBuilder.Build(frame, frameCamera);

    const bool skipViewCulling = frame->GetRenderFrameSettings().skipViewCulling;
    const BE1::Plane *viewPlanes = frameCamera->fog.volumetric.HasLightScattering() ? frameCamera->fog.volumetric.lightReceiverViewPlanes : renderCamera->GetViewPlanes();
    FrameCascadedShadow *frameCascadedShadow = frameCamera->frameCascadedShadow;
    FrameShadowAtlas *frameShadowAtlas = frameCamera->frameShadowAtlas;
    uint32_t cascadeSurfCounts[RenderFrameSettings::CSMCascadeMaxCount] = {};

    for (FrameObject &frameObject : frame->GetFrameObjects(frameCamera->firstFrameObjectIndex)) {
        const bool objectCameraVisible = frameObject.IsVisible();
        const uint8_t objectShadowCascadeMask = frameCascadedShadow ? frameObject.shadowCascadeMask : 0;
        const uint32_t objectLocalShadowViewCount = frameShadowAtlas && BE1::HasFlag(frameObject.flags, FrameObject::Flag::LocalShadowCaster) ? frameObject.numLocalShadowCasterRefs : 0;

        if (!objectCameraVisible && objectShadowCascadeMask == 0 && objectLocalShadowViewCount == 0) {
            continue;
        }

        MeshInstance *meshInstance = frameObject.meshInstance;
        if (!meshInstance || !meshInstance->IsSourceReady()) {
            continue;
        }

        const bool skinned = meshInstance->IsSkinned();

        // pose 준비에 실패한 skinned mesh 를 bind pose 상태로 등록하지 않는다.
        if (skinned && (!frameObject.skinnedMesh || frameObject.skinnedMesh->skinningJointOffset == ShaderSkinningJointOffsetInvalid)) {
            continue;
        }

        const int numSurfaces = meshInstance->NumSurfaces();

        // skinned submesh 의 bounds 는 bind pose 기준이므로 오브젝트 수집 단계의 bounds 판정을 유지한다.
        const bool canCullSurfaces = numSurfaces > 1 && !skinned;
        const bool cullCameraSurfaces = canCullSurfaces && objectCameraVisible && !skipViewCulling;

        for (int meshSurfIndex = 0; meshSurfIndex < numSurfaces; ++meshSurfIndex) {
            const Mesh::Surface *meshSurf = meshInstance->GetSurface(meshSurfIndex);
            if (!meshSurf || !meshSurf->subMesh) {
                continue;
            }

            const Material *material = materialManager.defaultLitMaterial.get();
            if (meshSurf->materialIndex >= 0 && static_cast<uint32_t>(meshSurf->materialIndex) < frameObject.numMaterials) {
                if (const Material *surfaceMaterial = frameObject.GetMaterials()[meshSurf->materialIndex]) {
                    material = surfaceMaterial;
                }
            }

            const SharedPtr<ShaderTemplate> &shaderTemplate = material->GetShaderTemplate();
            const bool castsShadow = !BE1::HasFlag(material->GetFlags(), Material::Flag::NoShadow) && material->GetRenderingMode() != Material::RenderingMode::Blend && shaderTemplate && shaderTemplate->HasProgram(ShaderProgram::Shadow);

            // 아래 가시성 값은 오브젝트 컬링 결과를 물려받은 렌더링 후보 상태이며, 아직 surface 단위 컬링 전이다.
            bool surfaceCameraVisible = objectCameraVisible;
            uint8_t surfaceShadowCascadeMask = castsShadow ? objectShadowCascadeMask : 0;
            const uint32_t surfaceLocalShadowViewCount = castsShadow ? objectLocalShadowViewCount : 0;
            bool surfaceShadowVisible = surfaceShadowCascadeMask != 0 || surfaceLocalShadowViewCount != 0;

            // camera 와 shadow 렌더링에 모두 필요 없는 오브젝트는 건너뛴다.
            if (!surfaceCameraVisible && !surfaceShadowVisible) {
                continue;
            }

            // surface 단위로 camera 와 CSM 컬링을 수행한다.
            BE1::AABB surfaceWorldAABB;
            bool hasSurfaceWorldBounds = false;
            if (cullCameraSurfaces || (canCullSurfaces && surfaceShadowVisible)) {
                const BE1::AABB &localAABB = meshSurf->subMesh->GetBoundingBox();
                if (!localAABB.IsCleared()) {
                    // static submesh 의 world bounds 는 카메라, CSM, 모든 local shadow 컬링에 한 번만 계산하여 공유한다.
                    surfaceWorldAABB.SetFromTransformedAABB(localAABB, frameObject.worldMatrix);
                    hasSurfaceWorldBounds = true;

                    if (!surfaceWorldAABB.IsCleared()) {
                        if (cullCameraSurfaces) {
                            surfaceCameraVisible = !renderCamera->Cull(surfaceWorldAABB);
                        }

                        if (surfaceShadowCascadeMask != 0) {
                            surfaceShadowCascadeMask = frameCascadedShadow->FilterCasterCascadeMask(surfaceWorldAABB, surfaceShadowCascadeMask);
                        }
                    }
                }
            }

            // 이 surface 를 그릴 local shadow view 들의 참조를 수집한다.
            const int firstSurfaceRef = localShadowSurfRefs.Count();
            uint32_t testedShadowIndex = ~0u;
            bool outsidePointShadow = false;
            LocalShadowCasterCuller surfaceCuller(surfaceWorldAABB, viewPlanes);

            for (uint32_t viewRefIndex = 0; viewRefIndex < surfaceLocalShadowViewCount; ++viewRefIndex) {
                const LocalShadowCasterRef &casterRef = localShadowCasterRefs[frameObject.firstLocalShadowCasterRef + viewRefIndex];
                assert(casterRef.object == &frameObject);

                // local shadow view 에 대해 컬링을 수행한다.
                const FrameLocalShadowView &shadowView = frameShadowAtlas->shadowViews[casterRef.shadowViewIndex];
                assert(frameShadowAtlas->shadows[shadowView.shadowIndex].updateDepth);
                if (hasSurfaceWorldBounds) {
                    const FrameLocalShadow &shadow = frameShadowAtlas->shadows[shadowView.shadowIndex];
                    // 같은 광원의 참조는 연속된다. 오브젝트와 교차한 포인트 라이트 구라도 submesh 는 바깥일 수 있으므로 광원당 한 번 검사한다.
                    if (testedShadowIndex != shadowView.shadowIndex) {
                        testedShadowIndex = shadowView.shadowIndex;
                        const FrameLight &light = *shadow.light;
                        outsidePointShadow = light.type == RenderLight::Type::Point && surfaceCuller.CullPointLight(light.origin, shadow.squaredRadius);
                    }

                    float minDepth;
                    const float *viewPlaneToOriginDistances = BE1::HasFlag(shadow.light->flags, RenderLight::Flag::StaticShadows) ? nullptr : shadow.viewPlaneToOriginDistances;
                    if (outsidePointShadow || surfaceCuller.Cull(shadowView, viewPlaneToOriginDistances, minDepth)) {
                        continue;
                    }
                }

                // localShadowSurfRefs 이 꽉차면 2배씩 용량을 증가시킨다.
                if (localShadowSurfRefs.Count() == localShadowSurfRefs.Capacity()) {
                    localShadowSurfRefs.Reserve(BE1::Max(256, localShadowSurfRefs.Capacity() * 2));
                }

                LocalShadowSurfRef &surfRef = localShadowSurfRefs.Alloc();
                surfRef.surface = nullptr;
                surfRef.shadowViewIndex = casterRef.shadowViewIndex;
            }

            // surface 컬링 후 남은 CSM cascade 와 local shadow 참조로 최종 shadow 가시성을 갱신한다.
            surfaceShadowVisible = surfaceShadowCascadeMask != 0 || localShadowSurfRefs.Count() != firstSurfaceRef;

            // camera, CSM, local shadow 어디에도 필요없는 surface 는 건너뛴다.
            if (!surfaceCameraVisible && !surfaceShadowVisible) {
                continue;
            }

            const FrameSurf::Flag surfaceflags = surfaceCameraVisible ? FrameSurf::Flag::CameraVisible : FrameSurf::Flag::None;

            // camera 또는 CSM 기준 LOD 에 local shadow 의 texel 오차 제한을 함께 적용한다.
            // 한 surface 가 여러 shadow view 에 투영되어도 같은 LOD 를 공유하여 cascade blend 영역과 Point 면 경계에서 caster silhouette 를 일치시킨다.
            const int lodLevel = SelectMeshLOD(meshSurf->subMesh, frameObject.meshLOD, frameObject.squaredLODErrorLimit);
            const FrameSurf *frameSurf = AddFrameSurf(frame, frameCamera, &frameObject, material, meshSurf->subMesh, surfaceflags, surfaceShadowCascadeMask, lodLevel);
            if (!frameSurf) {
                // 공통 surface 생성 생략/실패 시 어느 shadow view 에도 미완성 참조를 남기지 않는다.
                localShadowSurfRefs.SetCount(firstSurfaceRef, false);
                continue;
            }

            // 등록에 성공한 surface 의 최종 mask 만 집계한다. 패스 할당을 위해 surface 목록을 다시 읽지 않는다.
            if (frameCascadedShadow) {
                for (uint32_t i = 0; i < RenderFrameSettings::CSMCascadeMaxCount; ++i) {
                    cascadeSurfCounts[i] += (surfaceShadowCascadeMask >> i) & 1u;
                }
            }

            for (int surfRefIndex = firstSurfaceRef; surfRefIndex < localShadowSurfRefs.Count(); ++surfRefIndex) {
                LocalShadowSurfRef &surfRef = localShadowSurfRefs[surfRefIndex];
                surfRef.surface = frameSurf;
                frameShadowAtlas->shadowViews[surfRef.shadowViewIndex].numShadowSurfs++;
            }
        }
    }

    if (frameCascadedShadow) {
        for (uint32_t i = 0; i < frameCascadedShadow->cascadeCount; ++i) {
            frameCascadedShadow->cascades[i].renderPass.maxDrawSurfs = cascadeSurfCounts[i];
        }
    }

    BuildLocalShadowSurfaceLists(frame, frameShadowAtlas);
}

void RenderWorld::BuildLocalShadowSurfaceLists(RenderFrame *frame, FrameShadowAtlas *frameShadowAtlas) {
    if (localShadowSurfRefs.Count() == 0) {
        return;
    }

    assert(frameShadowAtlas);

    // 갱신할 shadowView 에 들어갈 모든 shadow surface 포인터들을 한꺼번에 할당한다.
    const size_t size = sizeof(FrameSurf *) * static_cast<size_t>(localShadowSurfRefs.Count());
    const FrameSurf **surfs = static_cast<const FrameSurf **>(frame->MemAlloc(static_cast<int>(size)));
    if (!surfs) {
        for (uint32_t shadowViewIndex = 0; shadowViewIndex < frameShadowAtlas->numShadowViews; ++shadowViewIndex) {
            frameShadowAtlas->shadowViews[shadowViewIndex].numShadowSurfs = 0;
        }
        return;
    }

    for (uint32_t shadowViewIndex = 0; shadowViewIndex < frameShadowAtlas->numShadowViews; ++shadowViewIndex) {
        FrameLocalShadowView &shadowView = frameShadowAtlas->shadowViews[shadowViewIndex];
        if (shadowView.numShadowSurfs > 0) {
            shadowView.shadowSurfs = surfs;
            surfs += shadowView.numShadowSurfs;
            shadowView.numShadowSurfs = 0;
        }
    }

    for (const LocalShadowSurfRef &surfRef : localShadowSurfRefs) {
        FrameLocalShadowView &shadowView = frameShadowAtlas->shadowViews[surfRef.shadowViewIndex];
        shadowView.shadowSurfs[shadowView.numShadowSurfs++] = surfRef.surface;
    }
}

void RenderWorld::AddTextMeshes(RenderFrame *frame, const RenderCamera *renderCamera, FrameCamera *frameCamera) {
    PROFILER_CPU_SCOPED_EVENT("RenderWorld::AddTextMeshes");

    // 이전 카메라에서 등록한 FrameText 는 제외하고 현재 카메라의 시작 위치부터 순회한다.
    for (FrameText &frameText : frame->GetFrameTexts(frameCamera->firstFrameTextIndex)) {
        FrameObject *frameObject = frameText.space;
        if (!frameObject->IsVisible()) {
            continue;
        }

        textMesh.Clear();

        if (frameText.textRect.IsEmpty()) {
            textMesh.DrawText3D(frame->GetThreadData(0), (RenderObject::TextDrawMode)frameText.textParams.bits.textDrawMode,
                (RenderObject::TextAnchor)frameText.textParams.bits.textAnchor, (RenderObject::TextHorzAlignment)frameText.textParams.bits.textHorzAlignment,
                frameText.textLineSpacing, frameText.textScale, BE1::Color4::white.ToUInt32(), frameText.textShadowColor, frameText.textShadowOffset, frameText.font, frameText.text);
        } else {
            textMesh.DrawText3D(frame->GetThreadData(0), (RenderObject::TextDrawMode)frameText.textParams.bits.textDrawMode, frameText.textRect,
                (RenderObject::TextHorzAlignment)frameText.textParams.bits.textHorzAlignment, (RenderObject::TextVertAlignment)frameText.textParams.bits.textVertAlignment,
                (RenderObject::TextHorzOverflow)frameText.textParams.bits.textHorzOverflow, (RenderObject::TextVertOverflow)frameText.textParams.bits.textVertOverflow,
                frameText.textLineSpacing, frameText.textScale, BE1::Color4::white.ToUInt32(), frameText.textShadowColor, frameText.textShadowOffset, frameText.font, frameText.text);
        }

        textMesh.CacheIndexes(frame->GetThreadData(0));

        const int numSurfaces = textMesh.NumSurfaces();
        for (int surfaceIndex = 0; surfaceIndex < numSurfaces; surfaceIndex++) {
            const GuiMesh::Surface *guiSurf = textMesh.GetSurface(surfaceIndex);
            if (!guiSurf->numIndexes) {
                break;
            }

            if (!guiSurf->indexBuffer) {
                continue;
            }

            SubMesh *subMesh = (SubMesh *)frame->MemAlloc(sizeof(SubMesh));
            new (subMesh) SubMesh();

            subMesh->numIndexes = guiSurf->numIndexes;
            subMesh->numVerts = guiSurf->numVerts;
            subMesh->vertexBuffer = guiSurf->vertexBuffer;
            subMesh->indexBuffer = guiSurf->indexBuffer;

            AddFrameSurf(frame, frameCamera, frameObject, guiSurf->material, subMesh, FrameSurf::Flag::CameraVisible, 0);
        }
    }
}

// 현재 카메라에 AP 를 적용할 대상이 있다면 true 를 리턴한다.
static bool HasAerialPerspectiveReceivers(const FrameCamera &camera, bool &hasOpaque) {
    bool hasTransparent = false;
    for (uint32_t i = 0; i < camera.numRenderPasses; ++i) {
        const RenderPass &pass = camera.renderPasses[i];
        if (pass.numDrawSurfs == 0) {
            continue;
        }

        if (pass.type == RenderPassType::Opaque) {
            hasOpaque = true;
            return true;
        }
        hasTransparent |= pass.type == RenderPassType::Transparent;
    }
    hasOpaque = false;
    return hasTransparent || camera.oceanSurfacePSO;
}

static AerialPerspectivePath SelectAerialPerspectivePath(const RenderFrameSettings &settings, float viewRadius, float topRadius, float startDistance) {
    // 지구 대기 상단 반지름 (6420km) 기준 10m 의 경계 여유 (0.01km/6420km) 를 둔다.
    constexpr float topRadiusSafeRatio = 1.00000155763f;
    if (settings.apMode == AerialPerspectiveMode::RayMarching ||
        (settings.apMode == AerialPerspectiveMode::Auto && viewRadius >= topRadius * topRadiusSafeRatio)) {
        return AerialPerspectivePath::RayMarching;
    }

    if (startDistance >= BE1::KmToUnit(settings.atmosphereLUTSettings.aerialPerspective.maxDistance) ||
        !renderSystem->GetAtmosphereAerialPerspectiveLUTGenerator().IsPipelineReady()) {
        return AerialPerspectivePath::None;
    }
    return AerialPerspectivePath::LUT;
}

static void SetupFrameAtmosphereTransmittance(const SkyAtmosphere &skyAtmosphere, FrameAtmosphereSky &frameSky) {
    const SkyAtmosphere::Desc &desc = skyAtmosphere.GetDesc();
    frameSky.atmosphereParams = skyAtmosphere.GetAtmosphereParams();
    frameSky.transmittanceRevision = skyAtmosphere.GetTransmittanceRevision();
    frameSky.planetCenter = desc.planetCenter;
    frameSky.transmittanceLUT = skyAtmosphere.GetTransmittanceLUT();
}

void RenderWorld::SetupFrameAtmosphereSky(RenderFrame *frame, RenderCamera *renderCamera, FrameCamera *frameCamera) {
    const RenderFrameSettings &frameSettings = frame->GetRenderFrameSettings();
    const SkyAtmosphere::Desc &desc = skyAtmosphere.GetDesc();
    FrameAtmosphereSky &frameSky = frameCamera->atmosphereSky;

    // 배경을 하늘로 채우는지 확인한다. ClearMode 가 Sky 이고 perspective projection 이면 하늘 배경을 그릴 수 있다.
    const bool isPerspective = IsSkyAtmosphereEnabled() && !frameCamera->projectionOrthogonal;
    const bool skyEnabled = isPerspective && frameCamera->clearMethod == RenderCamera::ClearMethod::Sky;

    const uint32_t atmosphereLightMask = frameSky.atmosphereLightMask;
    const bool hasAtmosphereLights = atmosphereLightMask != 0;

    RHI::Texture *nightSkyTexture = skyEnabled && desc.UsesNightSky() ? desc.nightSkyTexture->GetReadyRHITexture() : nullptr;
    const bool nightSkyReady = nightSkyTexture && nightSkyTexture->type == RHI::TextureType::Texture2D;
    const bool needsSky = skyEnabled && (hasAtmosphereLights || nightSkyReady);

    bool hasOpaque = false;
    const bool needsAP = isPerspective && desc.apEnabled && desc.apOpticalDepthScale > 0.0f &&
        IsFogAllowed(frameSettings) && HasAerialPerspectiveReceivers(*frameCamera, hasOpaque);

    if ((!needsSky && !needsAP) ||
        !skyAtmosphere.GetView(frameCamera->origin, frameSky.viewRadius, frameSky.planetUp)) {
        // surface/fog 직사광의 투과율은 하늘 배경의 clear mode, 투영 방식, PSO 준비 여부와 무관하다.
        if (frameSky.applyToDirectionalLight) {
            SetupFrameAtmosphereTransmittance(skyAtmosphere, frameSky);
        }
        return;
    }

    bool useAP = false;
    if (needsAP) {
        frameSky.apStartDistance = BE1::MeterToUnit(desc.apStartDistance);
        frameSky.apOpticalDepthScale = desc.apOpticalDepthScale;
        frameSky.apPath = SelectAerialPerspectivePath(frameSettings, frameSky.viewRadius, desc.atmosphere.topRadius, frameSky.apStartDistance);

        if (frameSky.apPath == AerialPerspectivePath::LUT) {
            frameSky.aerialPerspectiveLUT = renderCamera->EnsureAtmosphereAerialPerspectiveLUT();
        } else if (frameSky.apPath == AerialPerspectivePath::RayMarching) {
            frame->RequestAPRayMarchingParamsTable();
        }

        useAP = frameSky.apPath != AerialPerspectivePath::None;
        frameCamera->fog.apCompositeEnabled = useAP && hasOpaque;
    }

    if (nightSkyReady) {
        frame->RetainTexture(desc.nightSkyTexture);

        frameSky.nightSkyTexture = nightSkyTexture;
        frameSky.nightSkyWorldToLocalMatrix = skyAtmosphere.nightSkyParams.worldToLocalMatrix;
        frameSky.nightSkyLuminanceScale = skyAtmosphere.nightSkyParams.luminanceScale;
    }

    const bool needsMS = (atmosphereLightMask & BIT(AtmosphereLightIndex::Sun)) && desc.sunMSEnabled;
    bool drawSky = false;

    if (needsSky) {
        RHI::RenderDest renderDest;
        RenderContext::activeContext->GetMainRenderDest(renderDest, false);

        const bool allowAsyncPSOBuild = !BE1::HasFlag(frameCamera->flags, RenderCamera::Flag::DisableAsyncPSOBuild);
        frameSky.pso = renderSystem->GetAtmosphereSkyRenderer().GetPipeline(renderDest, allowAsyncPSOBuild);
        frameSky.maxSceneLuminance = renderDest.renderTargetFormats[0] == RHI::Format::R32G32B32A32_FLOAT ? FLT_MAX : 65504.0f;
        frameSky.skyHorizonFadeSin = skyAtmosphere.horizonFadeSin;

        // LUT 생성과 하늘 그리기에 필요한 PSO 가 모두 준비될 때까지 하늘 그리기를 보류한다.
        drawSky = frameSky.pso && AreAtmosphereLUTPipelinesReady(hasAtmosphereLights, needsMS);
        if (!drawSky) {
            frameSky.pso = nullptr;
        }
    }

    // 밤하늘만 있는 경우에도 대기 투과율이 필요하다.
    if (drawSky || useAP || frameSky.applyToDirectionalLight) {
        SetupFrameAtmosphereTransmittance(skyAtmosphere, frameSky);
    }

    if (drawSky || useAP) {
        frameSky.groundAlbedo = float3(desc.atmosphere.groundAlbedo);
        frameSky.miePhaseG = desc.atmosphere.miePhaseG;

        if (needsMS) {
            frameSky.multipleScatteringLUT = skyAtmosphere.GetMultipleScatteringLUT();
        }
    }

    if (drawSky && hasAtmosphereLights) {
        const BE1::Vec3 up(frameSky.planetUp.x, frameSky.planetUp.y, frameSky.planetUp.z);
        const bool drawLightDisks = !BE1::HasFlag(frameCamera->flags, RenderCamera::Flag::SkipAtmosphereLightDisks);

        for (uint32_t lightIndex = 0; lightIndex < AtmosphereMaxLights; ++lightIndex) {
            if (!(atmosphereLightMask & BIT(lightIndex))) {
                continue;
            }

            FrameAtmosphereLight &atmosphereLight = frameSky.atmosphereLights[lightIndex];
            atmosphereLight.zenithCosine = BE1::Clamp(up.Dot(atmosphereLight.direction), -1.0f, 1.0f);
            atmosphereLight.skyViewLUT = renderCamera->EnsureAtmosphereSkyViewLUT(lightIndex);

            if (drawLightDisks) {
                atmosphereLight.chordRadius = skyAtmosphere.diskParams[lightIndex].chordRadius;
                atmosphereLight.illuminanceToLuminanceScale = skyAtmosphere.diskParams[lightIndex].illuminanceToLuminanceScale;
            }
        }
    }
}

void RenderWorld::AddSkyBoxMeshes(RenderFrame *frame, const RenderCamera *renderCamera, FrameCamera *frameCamera) {
    PROFILER_CPU_SCOPED_EVENT("RenderWorld::AddSkyBoxMeshes");

    const RenderCamera::Desc &cameraDesc = renderCamera->GetDesc();
    if (cameraDesc.clearMethod != RenderCamera::ClearMethod::Sky) {
        return;
    }

    if (IsSkyAtmosphereEnabled() || GetSkyboxState() != SkyState::Ready) {
        return;
    }

    FrameObject *frameObject = frame->AllocFrameObject();
    if (!frameObject) {
        return;
    }

    const BE1::Mat3 &axis = BE1::HasFlag(cameraDesc.flags, RenderCamera::Flag::SkipSkyboxLighting) ? BE1::Mat3::identity : skyboxAxis;
    frameObject->worldMatrix.SetTRS(cameraDesc.origin, axis, BE1::Vec3(1, 1, 1));
    frameObject->prevWorldMatrix = frameObject->worldMatrix;
    frameObject->flags |= FrameObject::Flag::CameraVisible;
    Material *material = frame->RetainMaterial(skyboxMaterial);

    const Mesh::Surface *meshSurf = meshManager.defaultBoxMesh->GetSurface(0);
    AddFrameSurf(frame, frameCamera, frameObject, material, meshSurf->subMesh, FrameSurf::Flag::CameraVisible | FrameSurf::Flag::SkipSelection | FrameSurf::Flag::Skybox, 0);
}

void RenderWorld::InsertOrdinaryDirectionalLight(RenderLight *newLight, RenderLight **sortedLights, uint32_t &count) {
    if (newLight->intensityRGB == BE1::Color3::black) {
        return;
    }

    const auto precedes = [](const RenderLight *a, const RenderLight *b) {
        if (a->desc.intensity != b->desc.intensity) {
            return a->desc.intensity > b->desc.intensity;
        }
        return a->lightId < b->lightId;
    };

    if (count == ShaderMaxOrdinaryDirectionalLights) {
        if (!precedes(newLight, sortedLights[count - 1])) {
            return;
        }
        --count;
    }

    uint32_t slot = count++;
    while (slot > 0 && precedes(newLight, sortedLights[slot - 1])) {
        sortedLights[slot] = sortedLights[slot - 1];
        --slot;
    }
    sortedLights[slot] = newLight;
}

void RenderWorld::FindFrameLights(RenderFrame *frame, RenderCamera *renderCamera, FrameCamera *frameCamera) {
    PROFILER_CPU_SCOPED_EVENT("RenderWorld::FindFrameLights");

    localShadowLightCandidates.SetCount(0, false);

    const RenderFrameSettings &frameSettings = frame->GetRenderFrameSettings();
    const bool skipViewCulling = frameSettings.skipViewCulling;
    const bool localShadowsEnabled = frameSettings.shadows && frameSettings.shadowAtlasMaxViews > 0;

    const RenderCamera::Desc &cameraDesc = renderCamera->GetDesc();
    const bool useShadowResolutionHistory = localShadowsEnabled && !BE1::HasFlag(cameraDesc.flags, RenderCamera::Flag::DisableTemporalHistory);
    if (useShadowResolutionHistory) {
        renderCamera->localShadowResolutionHistory.BeginView();
    } else {
        renderCamera->localShadowResolutionHistory.Reset();
    }

    const bool renderStaticOnly = BE1::HasFlag(cameraDesc.flags, RenderCamera::Flag::StaticOnly);
    const bool hasVFogLightScattering = frameCamera->fog.volumetric.HasLightScattering();
    const float vfogReceiverNearDepth = hasVFogLightScattering ? BE1::Min(cameraDesc.zNear, frameCamera->fog.volumetric.vfogParams.nearDepth) : cameraDesc.zNear;
    const BE1::Vec3 &viewZAxis = cameraDesc.axis[EngineAxis::Forward];
    const float viewZOffset = -viewZAxis.Dot(cameraDesc.origin);

    // 현재 카메라의 local light 참조가 시작되는 프레임 공용 ShaderLightRef 테이블의 오프셋을 기록한다.
    frameCamera->lightCulling.lightRefTableOffset = frame->NumFrameLocalLights();

    // 등록된 Point/Spot 수만큼 현재 뷰의 로컬 광원 포인터를 예약한다.
    if (numLocalLights > 0) {
        frameCamera->frameLocalLights = (const FrameLight **)frame->MemAlloc(numLocalLights * sizeof(frameCamera->frameLocalLights[0]));
    }

    RenderLight *selectedDirectionals[ShaderMaxDirectionalLightsPerView] = {};
    uint32_t numOrdinaryDirectionals = 0;
    const bool atmosphereEnabled = IsSkyAtmosphereEnabled();
    FrameAtmosphereSky &frameSky = frameCamera->atmosphereSky;

    // 로컬 광원은 컬링 직후 등록한다. 방향광은 같은 순회에서 카메라별 후보를 고른 뒤 등록한다.
    for (RenderLight *renderLight : renderLights) {
        if (!renderLight) {
            continue;
        }

        const bool visible = IsRenderLayerVisible(cameraDesc.layerMask, renderLight->desc.layer) && (!renderStaticOnly || BE1::HasFlag(renderLight->desc.flags, RenderLight::Flag::Static));
        if (!visible) {
            if (renderLight->desc.type != RenderLight::Type::Directional || renderLight->GetAtmosphereRole() == RenderLight::AtmosphereRole::None) {
                continue;
            }
        }

        if (renderLight->desc.type == RenderLight::Type::Directional) {
            if (renderLight->GetAtmosphereRole() != RenderLight::AtmosphereRole::None) {
                const uint32_t index = renderLight->GetAtmosphereRole() == RenderLight::AtmosphereRole::Sun ? AtmosphereLightIndex::Sun : AtmosphereLightIndex::Moon;

                // Atmosphere Sky 는 레이어 마스크와 관계없이 천체를 사용한다. surface/fog 의 직사광은 카메라 가시성을 따른다.
                if (atmosphereEnabled) {
                    FrameAtmosphereLight &atmosphereLight = frameSky.atmosphereLights[index];
                    atmosphereLight.direction = -renderLight->desc.axis[0].Normalized();
                    atmosphereLight.illuminance = renderLight->intensityRGB;
                    frameSky.atmosphereLightMask |= BIT(index);
                }

                if (visible) {
                    selectedDirectionals[index] = renderLight;
                }
            } else {
                InsertOrdinaryDirectionalLight(renderLight, selectedDirectionals + AtmosphereMaxLights, numOrdinaryDirectionals);
            }
        } else {
            // 보이는 메시와 겹치지 않아도 포그 영역에 영향을 주는 라이트는 유지한다.
            bool affectsVFog = false;
            if (hasVFogLightScattering && renderLight->desc.fogScatteringIntensity > 0.0f) {
                affectsVFog = cameraDesc.orthogonal
                    ? renderLight->IsIntersectOBB(frameCamera->fog.volumetric.receiverBox)
                    : renderLight->IsIntersectFrustum(frameCamera->fog.volumetric.receiverFrustum);
            }

            if (!skipViewCulling && !affectsVFog) {
                if (renderLight->Cull(*renderCamera) || !renderLight->IsIntersectAABB(frameCamera->worldAABB)) {
                    continue;
                }
            }

            // 라이트의 bounding volume 을 camera forward axis 에 투영해서 linear view Z min/max (화면 안쪽이 양수) 를 계산한다.
            float viewZMin;
            float viewZMax;
            renderLight->ProjectOnAxis(viewZAxis, viewZMin, viewZMax);
            viewZMin += viewZOffset;
            viewZMax += viewZOffset;

            // 라이트가 표면과 fog 를 포함하는 수신 깊이 범위 밖에 있으면 제외한다.
            const float receiverNearDepth = affectsVFog ? vfogReceiverNearDepth : cameraDesc.zNear;
            if (viewZMax < receiverNearDepth || viewZMin > cameraDesc.zFar) {
                continue;
            }

            // 라이트의 clipRect 를 계산하고, 화면 밖이라면 제외
            BE1::Rect screenClipRect;
            // 스팟 라이트의 프러스텀 투영은 지오메트리 near plane 에서 잘리므로, 그 앞의 포그 영역이 누락되지 않도록 라이트의 구형 영향 범위로 보수적인 화면 경계를 계산한다.
            const bool needsFogNearCoverage = affectsVFog && viewZMin < cameraDesc.zNear;
            const bool hasClipRect = needsFogNearCoverage
                ? renderCamera->CalcClipRectFromSphere(renderLight->worldSphere, screenClipRect)
                : renderLight->ComputeScreenClipRect(*renderCamera, screenClipRect);
            if (!hasClipRect) {
                continue;
            }

            FrameLight *frameLight = RegisterFrameLight(frame, renderLight);
            if (!frameLight) {
                continue;
            }

            frameLight->viewZMin = viewZMin;
            frameLight->viewZMax = viewZMax;

            // 광원의 light culling 타일 범위와 화면 투영 크기를 계산한다.
            const uint32_t projectedSize = LightCullingBuilder::ComputeTileRange(frameCamera, screenClipRect, frameLight->packedTileMin, frameLight->packedTileMax);
            frameLight->projectedSize = projectedSize;

            if (localShadowsEnabled && BE1::HasFlag(frameLight->flags, RenderLight::Flag::CastShadows) && (frameLight->type == RenderLight::Type::Spot || frameLight->type == RenderLight::Type::Point)) {
                // 투영 영역의 긴 변이 최소 크기 미만이면 shadow light 후보에서 제외한다.
                if (projectedSize >= RenderFrameSettings::LocalShadowMinProjectedSize) {
                    const float projectedSizeScale = frameLight->type == RenderLight::Type::Spot ? frameSettings.shadowMapProjectedSizeScaleSpot : frameSettings.shadowMapProjectedSizeScalePoint;
                    const float scaledProjectedSize = projectedSize * projectedSizeScale;

                    if (useShadowResolutionHistory) {
                        // 광원 영향 영역에 해상도 배율을 적용해 요청 해상도를 근사하고, 카메라별 history 로 경계 부근의 반복 변경을 막는다.
                        // shadow atlas 의 공간 부족으로 축소된 실제 할당 해상도는 요청 history 에 반영하지 않는다.
                        frameLight->shadowRequestedResolution = renderCamera->localShadowResolutionHistory.Update(renderLight->index, renderLight->lightId, frameSettings.shadowAtlasMaxTileResolution, scaledProjectedSize);
                    } else {
                        frameLight->shadowRequestedResolution = ShadowResolutionHistory::SelectResolution(0, frameSettings.shadowAtlasMaxTileResolution, scaledProjectedSize);
                    }
                    localShadowLightCandidates.Alloc() = frameLight;
                }
            }

            frameCamera->frameLocalLights[frameCamera->numFrameLocalLights++] = frameLight;
            renderLight->visibleFrameIndex = frameIndex;
        }
    }

    // 선택된 방향광의 스냅샷은 여러 FrameCamera 가 공유한다. 카메라 슬롯은 빈 천체 자리를 건너뛰어 연속으로 채운다.
    for (uint32_t i = 0; i < AtmosphereMaxLights + numOrdinaryDirectionals; ++i) {
        RenderLight *renderLight = selectedDirectionals[i];
        if (!renderLight) {
            continue;
        }

        const FrameLight *frameDirectionalLight = frame->FindFrameDirectionalLight(renderLight->lightId);
        if (!frameDirectionalLight) {
            frameDirectionalLight = RegisterFrameLight(frame, renderLight);
            if (!frameDirectionalLight) {
                continue;
            }
        }

        frameCamera->frameDirectionalLights[frameCamera->numFrameDirectionalLights++] = frameDirectionalLight;
        renderLight->visibleFrameIndex = frameIndex;

        if (i < AtmosphereMaxLights && atmosphereEnabled && skyAtmosphere.GetDesc().applyToDirectionalLight) {
            frameSky.applyToDirectionalLight = true;
            frameSky.atmosphereLights[i].sinAngularRadius = skyAtmosphere.diskParams[i].sinAngularRadius;
        }
    }
}

void RenderWorld::SetupFrameShadowAtlas(RenderFrame *frame, RenderCamera *renderCamera, FrameCamera *frameCamera) {
    PROFILER_CPU_SCOPED_EVENT("RenderWorld::SetupFrameShadowAtlas");

    const RenderFrameSettings &frameSettings = frame->GetRenderFrameSettings();
    if (!renderCamera->EnsureShadowAtlas(frameSettings, localShadowLightCandidates.Count() > 0)) {
        BE_WARNLOG("RenderWorld::SetupFrameShadowAtlas: failed to update camera shadow atlas\n");
        return;
    }
    ShadowAtlas &shadowAtlas = renderCamera->GetShadowAtlas();

    // 타일 할당은 광원별로 유지한다. 같은 카메라를 여러 번 제출해도 이전 호출의 좌표는 frame snapshot 에 보존된다.
    frameCamera->frameShadowAtlas = frame->AllocFrameShadowAtlas(shadowAtlas);
    if (localShadowLightCandidates.Count() == 0) {
        shadowAtlas.FreeUnusedEntries();
        return;
    }

    if (!frameCamera->frameShadowAtlas) {
        return;
    }

    FrameShadowAtlas *frameShadowAtlas = frameCamera->frameShadowAtlas;
    frameShadowAtlas->numCandidates = static_cast<uint32_t>(localShadowLightCandidates.Count());
    const BE1::Plane *viewPlanes = frameCamera->fog.volumetric.HasLightScattering() ? frameCamera->fog.volumetric.lightReceiverViewPlanes : renderCamera->GetViewPlanes();
    const uint32_t shadowMapQuality = frameSettings.shadowMapQuality;
    const uint32_t frameCount = frame->GetFrameCount();
    const uint32_t casterLayerMask = renderCamera->GetDesc().layerMask;

    // Q3 최대 filter radius 를 기준으로 border 를 확보하여 radius 조절 시 projection 을 유지한다.
    constexpr float referenceUsableResolution = static_cast<float>(RenderFrameSettings::ShadowMapReferenceResolution - 2 * RenderFrameSettings::ShadowMapReferenceBorderTexels);
    constexpr float filterRadiusScale = RenderFrameSettings::ShadowMapReferenceMaxRadius / referenceUsableResolution;

    // 그림자 라이트 후보들을 shadow 요청 해상도가 크고, 카메라에 가까운 순으로 정렬한다.
    if (localShadowLightCandidates.Count() > 1) {
        std::sort(localShadowLightCandidates.Ptr(), localShadowLightCandidates.Ptr() + localShadowLightCandidates.Count(), [](const FrameLight *lhs, const FrameLight *rhs) {
            if (lhs->shadowRequestedResolution != rhs->shadowRequestedResolution) {
                return lhs->shadowRequestedResolution > rhs->shadowRequestedResolution;
            }
            const float lhsDistance = BE1::Max(0.0f, lhs->viewZMin);
            const float rhsDistance = BE1::Max(0.0f, rhs->viewZMin);
            if (lhsDistance != rhsDistance) {
                return lhsDistance < rhsDistance;
            }
            return lhs->index < rhs->index;
        });
    }

    // 새 타일 묶음을 할당 전에 재사용 가능한 타일 묶음을 keep 처리한다.
    // 면 수가 같으며 기존 요청 해상도 또는 실제 해상도가 새 요청 해상도와 일치하는 라이트의 타일 묶음만 유지한다.
    uint32_t reservedShadowViews = 0;
    for (const FrameLight *shadowLight : localShadowLightCandidates) {
        if (reservedShadowViews == frameShadowAtlas->maxShadowViews) {
            break;
        }

        const uint32_t shadowViewCount = shadowLight->GetShadowViewCount();
        if (shadowViewCount > frameShadowAtlas->maxShadowViews - reservedShadowViews) {
            continue;
        }

        reservedShadowViews += shadowViewCount;
        const uint32_t requestedResolution = BE1::Min(shadowLight->shadowRequestedResolution, shadowAtlas.GetMaxTileResolution());
        shadowAtlas.KeepEntry(shadowLight->lightId, requestedResolution, shadowViewCount);
    }
    shadowAtlas.FreeUnusedEntries();

    for (uint32_t candidateIndex = 0; candidateIndex < frameShadowAtlas->numCandidates; ++candidateIndex) {
        if (frameShadowAtlas->numShadowViews >= frameShadowAtlas->maxShadowViews) {
            // shadow view 예산을 초과했다면 남은 라이트 후보는 추가 순회 없이 제외된 라이트로 집계한다.
            frameShadowAtlas->numSkippedLights += frameShadowAtlas->numCandidates - candidateIndex;
            break;
        }

        FrameLight *shadowLight = localShadowLightCandidates[candidateIndex];
        const uint32_t shadowViewCount = shadowLight->GetShadowViewCount();
        assert(shadowViewCount > 0);
        if (shadowViewCount > frameShadowAtlas->maxShadowViews - frameShadowAtlas->numShadowViews) {
            frameShadowAtlas->numSkippedLights++;
            continue;
        }

        const uint32_t requestedResolution = BE1::Min(shadowLight->shadowRequestedResolution, shadowAtlas.GetMaxTileResolution());

        // 아틀라스에 shadow entry 가 존재하지 않는다면 새로 할당한다.
        ShadowAtlas::Entry *entry = shadowAtlas.FindEntry(shadowLight->lightId);
        const bool newAllocation = entry == nullptr;
        if (newAllocation) {
            // 포인트 라이트의 6면은 동일한 해상도로 함께 할당하며, 부족하면 allocator 가 해상도를 절반씩 낮춘다.
            entry = shadowAtlas.Alloc(shadowLight->lightId, requestedResolution, shadowViewCount);
            if (!entry) {
                frameShadowAtlas->numAllocationFailures++;
                continue;
            }
        }

        // 라이트의 shadow 와 shadowViews 를 할당한다.
        FrameLocalShadow *frameShadow = frame->AllocFrameLocalShadow(frameShadowAtlas, shadowLight);
        if (!frameShadow) {
            // 프레임 데이터 생성을 실패했다면 아틀라스에서도 제거한다.
            if (newAllocation) {
                const bool freed = shadowAtlas.Free(shadowLight->lightId);
                assert(freed);
                (void)freed;
            }
            break;
        }

        // 백엔드의 depth 기록 결과를 관리하는 상태를 entry 와 공유한다.
        frameShadow->renderState = entry->renderState;

        frameShadow->requestedResolution = shadowLight->shadowRequestedResolution;
        frameShadow->resolution = entry->tiles[0].resolution;
        if (frameShadow->resolution < requestedResolution) {
            frameShadowAtlas->numResolutionDowngrades++;
        }
        assert(frameShadow->numShadowViews == shadowViewCount);

        const bool staticShadows = BE1::HasFlag(shadowLight->flags, RenderLight::Flag::StaticShadows);
        const uint32_t borderTexels = shadowMapQuality < 3 ? 2 : CalcShadowMapBorderTexels(frameShadow->resolution, filterRadiusScale);

        // 라이트 설정/플래그, caster 레이어 또는 투영 border 가 바뀌면 이전 depth 를 재사용할 수 없다.
        // 신규/재할당 타일과 이전 기록 실패도 백엔드의 유효성 확인을 통과하지 못한다.
        frameShadow->hasValidDepth = entry->shadowRevision == shadowLight->shadowRevision && entry->casterLayerMask == casterLayerMask && entry->borderTexels == borderTexels && entry->renderState->HasValidDepth();

        // static shadows 는 유효한 depth 를 계속 유지한다. 무효화된 그림자는 load balancing 과 무관하게 즉시 갱신한다.
        frameShadow->updateDepth = !staticShadows || !frameShadow->hasValidDepth;
        if (!staticShadows && frameSettings.shadowAtlasLoadBalancing && frameShadow->hasValidDepth) {
            // 투영 크기가 기준 크기의 절반이 될 때마다 갱신 간격을 2배로 늘린다.
            uint32_t updateInterval = 1;
            uint32_t projectedSize = shadowLight->projectedSize;

            while (projectedSize < frameSettings.shadowMapUpdateMinProjectedSize && updateInterval < RenderFrameSettings::ShadowAtlasMaxUpdateInterval) {
                projectedSize <<= 1;
                updateInterval <<= 1;
            }

            // Light ID 로 갱신 프레임을 분산하며, 포인트 라이트 그림자의 6면은 함께 갱신한다.
            const uint32_t frameMask = updateInterval - 1;
            frameShadow->updateDepth = (frameCount & frameMask) == (shadowLight->lightId & frameMask);
        }

        // 갱신할 때만 실제 해상도와 현재 품질에 맞는 PCF/bilinear footprint 용 border 를 적용한다.
        if (frameShadow->updateDepth) {
            entry->shadowRevision = shadowLight->shadowRevision;
            entry->casterLayerMask = casterLayerMask;
            entry->borderTexels = borderTexels;
            frameShadow->hasValidDepth = false; // 갱신 결과는 백엔드에서 depth 기록 후 확정한다.
        }

        FrameLocalShadowView *shadowViews = &frameShadowAtlas->shadowViews[frameShadow->firstShadowView];
        for (uint32_t viewIndex = 0; viewIndex < shadowViewCount; ++viewIndex) {
            const ShadowAtlas::Tile &tile = entry->tiles[viewIndex];
            assert(tile.resolution == frameShadow->resolution);
            shadowViews[viewIndex].tileRect = BE1::Rect(tile.x, tile.y, tile.resolution, tile.resolution);
            shadowViews[viewIndex].borderTexels = entry->borderTexels;
        }

        if (frameShadow->updateDepth) {
            // 갱신할 그림자의 컬링 공통 계산은 카메라마다 한 번 준비한다.
            if (shadowLight->type == RenderLight::Type::Point) {
                const float lightRadius = shadowLight->range;
                frameShadow->squaredRadius = lightRadius * lightRadius;

                entry->pointOrigin = shadowLight->origin;
                entry->depthScaleBias = shadowLight->CalcPointShadowProjections(shadowViews);
            } else {
                entry->depthScaleBias = shadowLight->CalcSpotShadowProjection(shadowViews[0]);
                entry->spotViewProjMatrix = shadowViews[0].viewProjMatrix;
            }

            if (!staticShadows) {
                for (int planeIndex = 0; planeIndex < 6; ++planeIndex) {
                    frameShadow->viewPlaneToOriginDistances[planeIndex] = viewPlanes[planeIndex].Distance(shadowLight->origin);
                }
            }
        }

        // 스킵 프레임도 기존 depth 와 같은 좌표계로 샘플링한다. 컬링용 frustum/평면은 갱신할 때만 필요하다.
        frameShadow->depthScaleBias = entry->depthScaleBias;

        if (shadowLight->type == RenderLight::Type::Point) {
            frameShadow->pointOrigin = entry->pointOrigin;
        } else if (!frameShadow->updateDepth) {
            shadowViews[0].viewProjMatrix = entry->spotViewProjMatrix;
        }
    }
}

void RenderWorld::BuildDebugDraw(RenderFrame *frame, FrameCamera *frameCamera) {
    PROFILER_CPU_SCOPED_EVENT("RenderWorld::BuildDebugDraw");

    if (BE1::HasFlag(frameCamera->flags, RenderCamera::Flag::SkipDebugDraw)) {
        return;
    }

    frameCamera->showDebugLights = frame->GetRenderFrameSettings().showDebugLights && frameCamera->numFrameLocalLights > 0;
    frameCamera->showDebugLocalFogVolumes = frame->GetRenderFrameSettings().showDebugLocalFogVolumes && frameCamera->numFrameLocalFogVolumes > 0;

    // 현재 debug primitive 저장소의 프레임 snapshot 을 카메라에 연결한다.
    frameCamera->debugDrawData = BuildDebugDrawData(frame);
    PrepareDebugDrawPipelines(frameCamera);
}

const DebugDrawData *RenderWorld::BuildDebugDrawData(RenderFrame *frame) {
    static_assert(static_cast<uint32_t>(DebugDrawPipelineId::Count) == DebugDrawData::MaxBatches);
    if (debugPrimitiveVertexCount == 0) {
        assert(debugPrimitiveCount == 0);
        return nullptr;
    }

    RHI::VertexBuffer *vertexBuffer = frame->GetThreadData(0)->AllocVertex(sizeof(DebugDrawVertex), debugPrimitiveVertexCount);
    if (!vertexBuffer || !vertexBuffer->mappedPtr) {
        BE_WARNLOG("RenderWorld::BuildDebugDrawData: failed to allocate debug primitive vertex buffer\n");
        return nullptr;
    }

    DebugDrawData *newDebugDrawData = new (frame->MemAlloc(sizeof(DebugDrawData))) DebugDrawData();
    newDebugDrawData->vertexBuffer = vertexBuffer;
    newDebugDrawData->numVerts = debugPrimitiveVertexCount;

    DebugDrawVertex *dstVerts = static_cast<DebugDrawVertex *>(vertexBuffer->mappedPtr);
    uint32_t firstVertex = 0;

    // 각 bucket 으로 batch 를 만든다.
    for (uint32_t bucketIndex = 0; bucketIndex < DebugDrawData::MaxBatches; ++bucketIndex) {
        const DebugPrimitiveBucket &bucket = debugPrimitiveBuckets[bucketIndex];
        const uint32_t numBucketVerts = static_cast<uint32_t>(bucket.vertices.Count());
        if (numBucketVerts == 0) {
            continue;
        }

        BE1::simdProcessor->Memcpy(dstVerts + firstVertex, bucket.vertices.Ptr(), numBucketVerts * sizeof(DebugDrawVertex));

        DebugDrawBatch &batch = newDebugDrawData->batches[newDebugDrawData->numBatches++];
        batch.pipelineId = static_cast<DebugDrawPipelineId>(bucketIndex);
        batch.firstVertex = firstVertex;
        batch.numVerts = numBucketVerts;

        firstVertex += numBucketVerts;
    }

    assert(firstVertex == debugPrimitiveVertexCount);
    assert(newDebugDrawData->numBatches > 0);

    return newDebugDrawData;
}

void RenderWorld::PrepareDebugDrawPipelines(FrameCamera *frameCamera) {
    const DebugDrawData *drawData = frameCamera->debugDrawData;
    if (!drawData && !frameCamera->showDebugLights && !frameCamera->showDebugLocalFogVolumes) {
        return;
    }

    struct DebugDrawPipelineState {
        RHI::PrimitiveTopology primitiveTopology;
        bool depthTest;
        bool twoSided;
    };

    static constexpr DebugDrawPipelineState pipelineStates[] = {
        { RHI::PrimitiveTopology::TriangleList, true,  false },
        { RHI::PrimitiveTopology::TriangleList, true,  true  },
        { RHI::PrimitiveTopology::LineList,     true,  false },
        { RHI::PrimitiveTopology::TriangleList, false, false },
        { RHI::PrimitiveTopology::TriangleList, false, true  },
        { RHI::PrimitiveTopology::LineList,     false, false }
    };
    static_assert(COUNT_OF(pipelineStates) == DebugDrawData::MaxBatches);

    // Debug primitives 별로 graphics pipeline 의 필요 여부를 requiredPipelines 에 표시한다.
    bool requiredPipelines[DebugDrawData::MaxBatches] = {};

    if (drawData) {
        for (uint32_t batchIndex = 0; batchIndex < drawData->numBatches; ++batchIndex) {
            const DebugDrawBatch &batch = drawData->batches[batchIndex];
            requiredPipelines[static_cast<int>(batch.pipelineId)] = true;
        }
    }

    if (frameCamera->showDebugLights || frameCamera->showDebugLocalFogVolumes) {
        requiredPipelines[static_cast<int>(DebugDrawPipelineId::DepthTestedLines)] = true;
    }

    GraphicsPipelineDesc graphicsPipelineDesc;
    graphicsPipelineDesc.inputLayout = &VertexInputLayoutFactory::Get(VertexInputLayoutId::XyzColor);
    graphicsPipelineDesc.blendStateType = RHI::BlendStateType::AlphaBlend;
    RenderContext::activeContext->GetMainRenderDest(graphicsPipelineDesc.renderDest, frameCamera->taaResolve);

    // 필요한 graphics pipeline 들을 준비한다.
    for (uint32_t pipelineIndex = 0; pipelineIndex < DebugDrawData::MaxBatches; ++pipelineIndex) {
        if (!requiredPipelines[pipelineIndex]) {
            continue;
        }

        const DebugDrawPipelineState &pipelineState = pipelineStates[pipelineIndex];
        const bool linePrimitive = pipelineState.primitiveTopology == RHI::PrimitiveTopology::LineList;

        graphicsPipelineDesc.primitiveTopology = pipelineState.primitiveTopology;
        graphicsPipelineDesc.rasterizerStateType = linePrimitive || pipelineState.twoSided ? RHI::RasterizerStateType::SolidTwoSided : RHI::RasterizerStateType::SolidFrontSided;
        if (!pipelineState.depthTest) {
            graphicsPipelineDesc.depthStencilStateType = RHI::DepthStencilStateType::Disabled;
        } else {
            graphicsPipelineDesc.depthStencilStateType = frameCamera->projectionPolicy.reverseZ ? RHI::DepthStencilStateType::GEqualNoWrite : RHI::DepthStencilStateType::LEqualNoWrite;
        }

        ShaderPipeline *shaderPipeline = shaderPipelineCache.GetGraphicsPipelinePtr(shaderTemplateManager.debugDrawShaderTemplate, {}, graphicsPipelineDesc);
        frameCamera->debugDrawPSOs[pipelineIndex] = ShaderPipeline::GetReadyPSO(shaderPipeline);
    }
}

void RenderWorld::RenderGUI(GuiMesh &guiMesh) {
    PROFILER_CPU_SCOPED_EVENT("RenderWorld::RenderGUI");

    assert(BE1::Engine::IsInMainThread());
    assert(frameActive);

    if (guiMesh.NumSurfaces() == 0) {
        return;
    }

    RenderFrame *frame = RenderContext::activeContext->GetCurrentFrontendFrame();

    uint32_t screenWidth = RenderContext::activeContext->GetWidth();
    uint32_t screenHeight = RenderContext::activeContext->GetHeight();

    // guiMesh 를 기반으로 GUI FrameCamera 를 구성하여, 렌더링 커맨드에 DrawCamera 명령을 기록한다.
    DrawGUICamera(frame, screenWidth, screenHeight, guiMesh);
}

void RenderWorld::DrawGUICamera(RenderFrame *frame, uint32_t screenWidth, uint32_t screenHeight, GuiMesh &guiMesh) {
    PROFILER_CPU_SCOPED_EVENT("RenderWorld::DrawGUICamera");

    FrameCamera *frameCamera = frame->AllocFrameCamera();
    if (!frameCamera) {
        return;
    }

    frameCamera->maxFrameSurfs = guiMesh.NumSurfaces();
    frameCamera->frameSurfs = (const FrameSurf **)frame->MemAlloc(frameCamera->maxFrameSurfs * sizeof(FrameSurf *));
    frameCamera->numRenderPasses = 0;
    frameCamera->renderPasses = (RenderPass *)frame->MemAlloc(FrameCamera::MaxRenderPasses * sizeof(RenderPass));
    frameCamera->origin = BE1::Vec3::origin;
    frameCamera->axis = BE1::Mat3::identity;
    frameCamera->outputRect = BE1::Rect(0, 0, screenWidth, screenHeight);
    frameCamera->renderWidth = screenWidth;
    frameCamera->renderHeight = screenHeight;
    frameCamera->clearMethod = RenderCamera::ClearMethod::NoClear;
    frameCamera->projectionPolicy = RHI::renderer->GetProjectionPolicy();
    frameCamera->flags = RenderCamera::Flag::SkipPostProcess;
    //frameCamera->time = BE1::PlatformTime::Milliseconds();
    //frameCamera->orthogonal = true;
    //frameCamera->zNear = 0.0f;
    //frameCamera->zFar = 1.0f;
    frameCamera->viewMatrix = BE1::Mat4::identity;
    frameCamera->viewProjMatrix.SetOrthoRH(0, screenWidth, screenHeight, 0, -1.0, 1.0, false, frameCamera->projectionPolicy.reverseZ); // Y 를 뒤집고 NDC Z 는 [0, 1] 을 사용한다.
    frameCamera->invViewProjMatrix = frameCamera->viewProjMatrix.Inverse();
    frameCamera->projectionScaleBiasXY = BE1::Vec4(frameCamera->viewProjMatrix[0][0], frameCamera->viewProjMatrix[1][1], frameCamera->viewProjMatrix[0][3], frameCamera->viewProjMatrix[1][3]);
    frameCamera->projectionScaleBiasZ = BE1::Vec2(frameCamera->viewProjMatrix[2][2], frameCamera->viewProjMatrix[2][3]);
    frameCamera->projectionOrthogonal = true;
    frameCamera->projectionInfiniteZFar = false;

    frameCamera->prevViewProjMatrix = frameCamera->viewProjMatrix;
    frameCamera->prevInvViewProjMatrix = frameCamera->invViewProjMatrix;
    frameCamera->prevOrigin = frameCamera->origin;
    frameCamera->prevForward = frameCamera->axis[EngineAxis::Forward];
    frameCamera->ndcJitter = BE1::Vec2::zero;
    frameCamera->prevNdcJitter = BE1::Vec2::zero;
    frameCamera->hiZCullViewProjMatrix = frameCamera->viewProjMatrix;
    frameCamera->worldAABB.Clear();
    frameCamera->is2D = true;

    FrameObject *frameObject = frame->AllocFrameObject();
    if (!frameObject) {
        return;
    }

    frameObject->worldMatrix.SetIdentity();
    frameObject->prevWorldMatrix.SetIdentity();

    guiMesh.CacheIndexes(frame->GetThreadData(0));

    const int numSurfaces = guiMesh.NumSurfaces();
    for (int surfaceIndex = 0; surfaceIndex < numSurfaces; surfaceIndex++) {
        const GuiMesh::Surface *guiSurf = guiMesh.GetSurface(surfaceIndex);
        if (!guiSurf->numIndexes) {
            break;
        }

        if (!guiSurf->indexBuffer) {
            continue;
        }

        SubMesh *subMesh = (SubMesh *)frame->MemAlloc(sizeof(SubMesh));
        new (subMesh) SubMesh();

        subMesh->numIndexes = guiSurf->numIndexes;
        subMesh->numVerts = guiSurf->numVerts;
        subMesh->vertexBuffer = guiSurf->vertexBuffer;
        subMesh->indexBuffer = guiSurf->indexBuffer;

        AddFrameSurf(frame, frameCamera, frameObject, guiSurf->material, subMesh, FrameSurf::Flag::None, 0);
    }

    guiMesh.Clear();

    renderPassBuilder.BuildGuiPass(frame, frameCamera);

    frame->CmdDrawCamera(frameCamera);

    viewCount++;
}
