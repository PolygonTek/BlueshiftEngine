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
#include "RenderPassBuilder.h"
#include "Render/RenderContext.h"
#include "Render/RenderFrame.h"
#include "Render/RenderInternal.h"
#include "Render/Material/Material.h"
#include "Render/ShaderPipeline/ShaderTemplate.h"
#include "Render/ShaderPipeline/VertexInputLayoutFactory.h"

// float 값을 작은 수에서 큰 수 순으로 정렬할 수 있도록 uint32_t 값을 계산한다.
static uint32_t FloatToAscendingSortKey(float value) {
    uint32_t bits;
    memcpy(&bits, &value, sizeof(bits));
    return (bits & 0x80000000u) ? ~bits : (bits ^ 0x80000000u);
}

// float 값을 큰 수에서 작은 수 순으로 정렬할 수 있도록 uint32_t 값을 계산한다.
static uint32_t FloatToDescendingSortKey(float value) {
    return FloatToAscendingSortKey(value) ^ 0xFFFFFFFFu;
}

static uint64_t BuildOpaqueSortKey(const FrameSurf *frameSurf, RHI::PipelineState *pso) {
    //--------------------------------------------------------------
    // 0xFFFF000000000000 (16비트, 0~65535)  : PSO sort ID
    // 0x0000FFFF00000000 (16비트, 0~65535)  : subMesh index
    // 0x00000000F0000000 ( 4비트, 0~15)     : LOD level
    // 0x000000000FFFF000 (16비트, 0~65535)  : shader material index
    // 0x0000000000000FFF (12비트, 0~4095)   : rough view depth
    //--------------------------------------------------------------
    const uint64_t psoSortId = pso ? (pso->sortId & 0xFFFF) : 0;
    const uint64_t subMeshIndex = frameSurf->subMesh ? (frameSurf->subMesh->GetID() & 0xFFFF) : 0;
    const uint64_t lodLevel = frameSurf->lodLevel & 0xF;
    const uint64_t shaderMaterialIndex = frameSurf->shaderMaterialIndex & 0xFFFF;
    const uint64_t roughDepth = (FloatToDescendingSortKey(frameSurf->viewZ) >> 20) & 0xFFF;

    return (psoSortId << 48) | (subMeshIndex << 32) | (lodLevel << 28) | (shaderMaterialIndex << 12) | roughDepth;
}

static uint64_t BuildDepthSortKey(const FrameSurf *frameSurf, const RHI::PipelineState *pso) {
    const uint64_t depthKey = FloatToDescendingSortKey(frameSurf->viewZ);
    const uint32_t flags = frameSurf->baseFeatureSet.flags;

    if (flags & ShaderFeatureSet::AlphaTestMask) {
        // Alpha-test bucket (1 bit), shader material index (31 bits), near-to-far depth (32 bits).
        const uint64_t shaderMaterialIndex = frameSurf->shaderMaterialIndex & 0x7FFFFFFFu;
        return (1ull << 63) | (shaderMaterialIndex << 32) | depthKey;
    }

    // 깊이 상위 12비트로 front-to-back 순서를 유지하고, 버킷 안에서 인스턴싱 가능한 표면을 모은다.
    // Alpha test (1) | Depth bucket (12) | PSO (13) | SubMesh (11) | LOD (7) | Fine depth (20)
    static_assert(SubMesh::MaxLODLevel <= 0x7F);
    const uint64_t depthBucket = depthKey >> 20;
    const uint64_t psoSortId = pso ? (pso->sortId & 0x1FFFu) : 0;
    const uint64_t subMeshIndex = frameSurf->subMesh->GetID() & 0x7FFu;
    const uint64_t lodLevel = frameSurf->lodLevel;
    const uint64_t fineDepth = depthKey & 0xFFFFFu;
    return (depthBucket << 51) | (psoSortId << 38) | (subMeshIndex << 27) | (lodLevel << 20) | fineDepth;
}

static uint64_t BuildTransparentSortKey(const FrameSurf *frameSurf) {
    // viewZ 는 전방이 음수를 나타내므로, 먼 물체에서 가까운 물체 순으로 정렬하도록 한다.
    return FloatToAscendingSortKey(frameSurf->viewZ);
}

static ShaderFeatureSet BuildSurfaceFeatureSet(const FrameSurf *frameSurf, const RenderPass *renderPass, bool directLighting, bool indirectLighting) {
    ShaderFeatureSet featureSet = frameSurf->baseFeatureSet | renderPass->featureSet;
    const SharedPtr<ShaderTemplate> &shaderTemplate = frameSurf->material->GetShaderTemplate();
    if (!shaderTemplate) {
        return featureSet;
    }

    if (directLighting && shaderTemplate->SupportsFeature(ShaderFeature::DirectLighting)) {
        featureSet.EnableFeature(ShaderFeature::DirectLighting);
    }
    if (indirectLighting && shaderTemplate->SupportsFeature(ShaderFeature::IndirectLighting)) {
        featureSet.EnableFeature(ShaderFeature::IndirectLighting);
    }
    return featureSet;
}

static bool IsTransparentSSRReceiver(const FrameSurf *frameSurf) {
    const SharedPtr<ShaderTemplate> &shaderTemplate = frameSurf->material->GetShaderTemplate();
    // TransparentSSRPrepass declares support for receiving transparent SSR.
    return shaderTemplate &&
        shaderTemplate->SupportsFeature(ShaderProgram::Prepass, ShaderFeature::TransparentSSRPrepass) &&
        shaderTemplate->SupportsFeature(ShaderProgram::Prepass, ShaderFeature::OutputNormal) &&
        shaderTemplate->SupportsFeature(ShaderProgram::Prepass, ShaderFeature::OutputVelocity) &&
        shaderTemplate->SupportsFeature(ShaderProgram::Prepass, ShaderFeature::OutputRoughness);
}

void RenderPassBuilder::AllocDrawSurfs(RenderFrame *frame, FrameCamera *frameCamera, uint32_t maxDrawSurfs) {
    assert(!frameCamera->renderPassDrawSurfs);
    assert(!frameCamera->renderPassDrawSurfStorage);

    frameCamera->maxRenderPassDrawSurfs = maxDrawSurfs;
    frameCamera->numRenderPassDrawSurfs = 0;
    frameCamera->renderPassDrawSurfs = (const DrawSurf2 **)frame->MemAlloc(maxDrawSurfs * sizeof(DrawSurf2 *));
    frameCamera->renderPassDrawSurfStorage = (DrawSurf2 *)frame->MemAlloc(maxDrawSurfs * sizeof(DrawSurf2));
}

RenderPass *RenderPassBuilder::AllocRenderPass(FrameCamera *frameCamera, RenderPassType type, ShaderFeatureSet passFeatureSet, VertexInputLayoutId passBaseInputLayoutId, uint32_t maxDrawSurfs) {
    assert(frameCamera->numRenderPasses < FrameCamera::MaxRenderPasses);
    assert(frameCamera->numRenderPassDrawSurfs + maxDrawSurfs <= frameCamera->maxRenderPassDrawSurfs);

    if (maxDrawSurfs <= 0) {
        return nullptr;
    }

    RenderPass *renderPass = &frameCamera->renderPasses[frameCamera->numRenderPasses++];
    renderPass->type = type;
    renderPass->featureSet = passFeatureSet;
    renderPass->baseInputLayoutId = passBaseInputLayoutId;

    renderPass->graphicsPipelineDesc = {};
    renderPass->graphicsPipelineDesc.inputLayout = &VertexInputLayoutFactory::Get(passBaseInputLayoutId);

    renderPass->maxDrawSurfs = maxDrawSurfs;
    renderPass->numDrawSurfs = 0;
    renderPass->drawSurfs = frameCamera->renderPassDrawSurfs + frameCamera->numRenderPassDrawSurfs;
    renderPass->drawSurfStorage = frameCamera->renderPassDrawSurfStorage + frameCamera->numRenderPassDrawSurfs;
    frameCamera->numRenderPassDrawSurfs += maxDrawSurfs;

    return renderPass;
}

static RHI::DepthStencilStateType GetDepthState(const RHI::ProjectionPolicy &projectionPolicy, bool write) {
    if (projectionPolicy.reverseZ) {
        return write ? RHI::DepthStencilStateType::GEqualWrite : RHI::DepthStencilStateType::GEqualNoWrite;
    }
    return write ? RHI::DepthStencilStateType::LEqualWrite : RHI::DepthStencilStateType::LEqualNoWrite;
}

// Shadow 패스를 설정하고 caster 가 있을 때만 DrawSurf 메모리를 할당한다.
static bool PrepareShadowPass(RenderFrame *frame, RenderPass *shadowPass) {
    assert(shadowPass);
    assert(!shadowPass->drawSurfs && !shadowPass->drawSurfStorage);
    assert(shadowPass->graphicsPipelineDesc.renderDest.renderTargetCount == 0);
    assert(shadowPass->graphicsPipelineDesc.renderDest.depthStencilFormat != RHI::Format::Unknown);

    shadowPass->type = RenderPassType::Shadow;
    shadowPass->baseInputLayoutId = VertexInputLayoutId::XyzStColor;
    shadowPass->graphicsPipelineDesc.inputLayout = &VertexInputLayoutFactory::Get(shadowPass->baseInputLayoutId);

    // Caster 가 없는 패스도 depth clear 에 사용할 수 있도록 설정은 유지하고 draw 메모리만 생략한다.
    const uint32_t numShadowDrawSurfs = shadowPass->maxDrawSurfs;
    if (numShadowDrawSurfs == 0) {
        return false;
    }

    shadowPass->drawSurfs = (const DrawSurf2 **)frame->MemAlloc(numShadowDrawSurfs * sizeof(DrawSurf2 *));
    shadowPass->drawSurfStorage = (DrawSurf2 *)frame->MemAlloc(numShadowDrawSurfs * sizeof(DrawSurf2));
    return true;
}

// Surface 의 alpha test 와 GPU skinning 조건에 맞는 입력 레이아웃을 선택하고 Shadow PSO 를 요청한다.
bool RenderPassBuilder::ResolveShadowPSO(const RenderPass *shadowPass, const FrameSurf *frameSurf, bool allowAsyncPSOBuild, RenderPassPSOResolver::ResolveResult &result) {
    const SharedPtr<ShaderTemplate> &shaderTemplate = frameSurf->material->GetShaderTemplate();
    if (!shaderTemplate || !shaderTemplate->HasProgram(ShaderProgram::Shadow)) {
        return false;
    }

    // 그림자 렌더링에 필요한 alpha test 와 GPU skinning feature 만 남긴다.
    ShaderFeatureSet featureSet = frameSurf->baseFeatureSet | shadowPass->featureSet;
    featureSet.flags &= ShaderFeatureSet::AlphaTestMask | ShaderFeatureSet::GpuSkinningWeightMask;
    featureSet = shaderTemplate->MaskSupportedFeatures(ShaderProgram::Shadow, featureSet);

    // alpha 가 필요한 경우만 UV/color 를 사용한다.
    const VertexInputLayoutId inputLayoutId = (featureSet.flags & (ShaderFeatureSet::Perforated | ShaderFeatureSet::Dithered)) ? shadowPass->baseInputLayoutId : VertexInputLayoutId::Xyz;

    // Shadow 패스에서는 alpha test 나 object fade 가 필요할 때만 fragment shader 를 사용한다.
    result = shadowPSOResolver.Resolve(frameSurf, featureSet, inputLayoutId, allowAsyncPSOBuild);
    return true;
}

void RenderPassBuilder::BuildShadowCascadePasses(RenderFrame *frame, const FrameCamera *frameCamera, bool allowAsyncPSOBuild) {
    PROFILER_CPU_SCOPED_EVENT("RenderPassBuilder::BuildShadowCascadePasses");

    FrameCascadedShadow *cascadedShadow = frameCamera->frameCascadedShadow;
    assert(cascadedShadow);
    assert(cascadedShadow->depthTexture);
    assert(cascadedShadow->cascadeCount > 0 && cascadedShadow->cascadeCount <= RenderFrameSettings::CSMCascadeMaxCount);
    assert(frameCamera->frameSurfs || frameCamera->numFrameSurfs == 0);

    // 각 cascade 는 독립된 view/DSV/draw 목록을 사용하고 PSO 설정과 프레임에 캡처한 slope bias 배율을 공유한다.
    GraphicsPipelineDesc pipelineDesc = {};
    pipelineDesc.depthStencilStateType = RHI::DepthStencilStateType::GEqualWrite;
    pipelineDesc.renderDest.renderTargetCount = 0;
    pipelineDesc.renderDest.depthStencilFormat = RenderContext::activeContext->GetCSMDepthFormat();
    pipelineDesc.renderDest.sampleCount = cascadedShadow->depthTexture->GetSampleCount();
    pipelineDesc.depthClipEnabled = false; // depth clipping 을 꺼서 near 밖 caster 를 reverse-Z 의 depth 1 에 clamp 한다 (shadow pancaking).
    pipelineDesc.depthBiasOverride = true;
    pipelineDesc.slopeScaledDepthBias = -frame->GetRenderFrameSettings().csmSlopeScaledDepthBias;

    RenderPass *cascadePasses[RenderFrameSettings::CSMCascadeMaxCount];
    uint32_t casterMask = 0;

    for (uint32_t i = 0; i < cascadedShadow->cascadeCount; ++i) {
        CSMCascade &cascade = cascadedShadow->cascades[i];
        assert(cascade.depthDSV.IsValid());

        RenderPass *shadowPass = &cascade.renderPass;
        shadowPass->graphicsPipelineDesc = pipelineDesc;
        cascadePasses[i] = shadowPass;

        if (PrepareShadowPass(frame, shadowPass)) {
            casterMask |= 1u << i;
        }
    }

    if (!casterMask) {
        return;
    }

    // 모든 cascade 의 입력 레이아웃과 shader feature 가 같으므로 CSM 전체에 하나의 PSO 캐시를 사용한다.
    const RenderPass *sharedPass = cascadePasses[0];
    shadowPSOResolver.Prepare(sharedPass, ShaderProgram::Shadow, BE1::Min(frameCamera->numFrameSurfs, 24u));

    for (uint32_t i = 0; i < frameCamera->numFrameSurfs; ++i) {
        const FrameSurf *frameSurf = frameCamera->frameSurfs[i];
        uint32_t mask = frameSurf->shadowCascadeMask & casterMask;
        if (!mask) {
            continue;
        }

        RenderPassPSOResolver::ResolveResult rr;
        if (!ResolveShadowPSO(sharedPass, frameSurf, allowAsyncPSOBuild, rr)) {
            continue;
        }

        // Surface 당 한 번 구한 PSO 와 정렬 키를 mask 에 포함된 모든 cascade 에 사용한다.
        const uint64_t sortKey = BuildOpaqueSortKey(frameSurf, rr.pso);
        do {
            const uint32_t cascadeIndex = CountTrailingZeros(mask);
            AddDrawSurf(cascadePasses[cascadeIndex], frameSurf, sortKey, rr.inputLayoutId, rr.pso);
            mask &= mask - 1u;
        } while (mask);
    }

    for (uint32_t i = 0; i < cascadedShadow->cascadeCount; ++i) {
        if (cascadePasses[i]->numDrawSurfs > 1) {
            SortDrawSurfs(frame, cascadePasses[i]);
        }
    }
}

void RenderPassBuilder::BuildLocalShadowPass(RenderFrame *frame, FrameShadowAtlas *shadowAtlas, uint32_t shadowViewIndex, bool allowAsyncPSOBuild) {
    PROFILER_CPU_SCOPED_EVENT("RenderPassBuilder::BuildLocalShadowPass");

    assert(shadowAtlas);
    assert(shadowAtlas->shadowTexture);
    assert(shadowAtlas->shadowDSV.IsValid());
    assert(shadowViewIndex < shadowAtlas->numShadowViews);

    FrameLocalShadowView &shadowView = shadowAtlas->shadowViews[shadowViewIndex];
    RenderPass *shadowPass = &shadowView.renderPass;

    GraphicsPipelineDesc &pipelineDesc = shadowPass->graphicsPipelineDesc;
    pipelineDesc = {};
    pipelineDesc.depthStencilStateType = RHI::DepthStencilStateType::GEqualWrite;
    pipelineDesc.renderDest.renderTargetCount = 0;
    // ShadowAtlas 의 DSV 포맷. Typeless texture 의 리소스 포맷을 사용하지 않는다.
    pipelineDesc.renderDest.depthStencilFormat = RHI::Format::D32_FLOAT;
    pipelineDesc.renderDest.sampleCount = shadowAtlas->shadowTexture->GetSampleCount();

    // Local shadow 는 유한한 perspective 투영의 near/far 범위로 depth 를 clip 한다.
    pipelineDesc.depthClipEnabled = true;

    // View 별 caster/submesh 컬링을 마친 목록은 CSM mask 와 무관하게 그대로 사용한다.
    assert(shadowView.shadowSurfs || shadowView.numShadowSurfs == 0);
    shadowPass->maxDrawSurfs = shadowView.numShadowSurfs;
    if (!PrepareShadowPass(frame, shadowPass)) {
        return;
    }

    shadowPSOResolver.Prepare(shadowPass, ShaderProgram::Shadow, BE1::Min(shadowView.numShadowSurfs, 24u));

    for (uint32_t i = 0; i < shadowView.numShadowSurfs; ++i) {
        const FrameSurf *frameSurf = shadowView.shadowSurfs[i];
        RenderPassPSOResolver::ResolveResult rr;

        if (!ResolveShadowPSO(shadowPass, frameSurf, allowAsyncPSOBuild, rr)) {
            continue;
        }
        AddDrawSurf(shadowPass, frameSurf, BuildOpaqueSortKey(frameSurf, rr.pso), rr.inputLayoutId, rr.pso);
    }

    SortDrawSurfs(frame, shadowPass);
}

struct RenderPassBuilder::ScenePassCounts {
    int prepass = 0;
    int opaque = 0;
    int skybox = 0;
    int transparentSSR = 0;
    int blend = 0;

    uint32_t Total() const { return prepass + opaque + skybox + transparentSSR + blend; }
};

struct RenderPassBuilder::ScenePasses {
    RenderPass *prepass;
    RenderPass *opaquePass;
    RenderPass *skyboxPass;
    RenderPass *transparentSSRPrepass;
    RenderPass *blendPass;
};

void RenderPassBuilder::BuildScenePasses(RenderFrame *frame, FrameCamera *frameCamera) {
    PROFILER_CPU_SCOPED_EVENT("RenderPassBuilder::BuildScenePasses");

    if (frameCamera->numFrameSurfs == 0) {
        return;
    }

    const ScenePassCounts counts = CountSceneDrawSurfs(frameCamera);
    const uint32_t numDrawSurfs = counts.Total();
    if (numDrawSurfs == 0) {
        return;
    }

    // RenderPass 에서 필요한 모든 DrawSurf2 를 미리 할당한다.
    AllocDrawSurfs(frame, frameCamera, numDrawSurfs);

    const ScenePasses passes = CreateScenePasses(frameCamera, counts);
    AddSceneDrawSurfs(frameCamera, passes);
    SortSceneDrawSurfs(frame, passes);
}

RenderPassBuilder::ScenePassCounts RenderPassBuilder::CountSceneDrawSurfs(const FrameCamera *frameCamera) {
    ScenePassCounts counts;
    for (int i = 0; i < frameCamera->numFrameSurfs; ++i) {
        const FrameSurf *frameSurf = frameCamera->frameSurfs[i];

        if (!BE1::HasFlag(frameSurf->flags, FrameSurf::Flag::CameraVisible)) {
            continue;
        }

        if (BE1::HasFlag(frameSurf->flags, FrameSurf::Flag::Skybox)) {
            counts.skybox++;
        } else if (frameSurf->material->GetRenderingMode() == Material::RenderingMode::Blend) {
            counts.blend++;
            if (frameCamera->traceTransparentSSR && IsTransparentSSRReceiver(frameSurf)) {
                counts.transparentSSR++;
            }
        } else {
            counts.opaque++;
        }
    }

    counts.prepass = frameCamera->NeedsPrepass() ? counts.opaque : 0;
    return counts;
}

RenderPassBuilder::ScenePasses RenderPassBuilder::CreateScenePasses(FrameCamera *frameCamera, const ScenePassCounts &counts) {
    // AllocRenderPass 호출 순서대로 백엔드에서 RenderPass 가 렌더링된다.
    // 
    // 1. Prepass RenderPass 를 할당한다.
    ShaderFeatureSet prepassFeatureSet;
    // AO 와 SSR 은 같은 material shading normal 을 사용한다.
    if (frameCamera->needRoughnessOutput) {
        prepassFeatureSet.EnableFeature(ShaderFeature::OutputRoughness);
    }

    if (frameCamera->needNormalOutput) {
        prepassFeatureSet.EnableFeature(ShaderFeature::OutputNormal);
    }

    if (frameCamera->needVelocityOutput) {
        prepassFeatureSet.EnableFeature(ShaderFeature::OutputVelocity);
    }

    // 재질의 Prepass 프로그램으로 depth 와 요청된 surface 출력을 기록한다.
    // Alpha/parallax 에 필요한 입력도 제공하며, 실제 입력 사용은 재질 HLSL 에서 결정한다.
    const VertexInputLayoutId prepassInputLayout = VertexInputLayoutId::XyzStColorNormalTangent;
    RenderPass *prepass = AllocRenderPass(frameCamera, RenderPassType::Prepass, prepassFeatureSet, prepassInputLayout, counts.prepass);
    if (prepass) {
        prepass->graphicsPipelineDesc.depthStencilStateType = GetDepthState(frameCamera->projectionPolicy, true);
        RHI::RenderDest &renderDest = prepass->graphicsPipelineDesc.renderDest;
        renderDest = RHI::RenderDest();
        renderDest.renderTargetCount = 0;

        if (frameCamera->needNormalOutput || frameCamera->needRoughnessOutput) {
            renderDest.renderTargetFormats[renderDest.renderTargetCount++] = frameCamera->normalRoughnessTexture->GetFormat();
        }

        if (frameCamera->needVelocityOutput) {
            renderDest.renderTargetFormats[renderDest.renderTargetCount++] = RHI::Format::R16G16_FLOAT;
        }

        renderDest.depthStencilFormat = RenderContext::activeContext->GetMainRTDepthFormat();
        renderDest.sampleCount = frameCamera->depthTexture->GetSampleCount();

        prepassPSOResolver.Prepare(prepass, ShaderProgram::Prepass, BE1::Min(counts.prepass, 1024));
    }

    // 2. Opaque RenderPass 를 할당한다.
    RenderPass *opaquePass = AllocRenderPass(frameCamera, RenderPassType::Opaque, {}, VertexInputLayoutId::XyzStColorNormalTangent, counts.opaque);
    if (opaquePass) {
        opaquePass->graphicsPipelineDesc.depthStencilStateType = prepass ? RHI::DepthStencilStateType::EqualNoWrite : GetDepthState(frameCamera->projectionPolicy, true);
        RenderContext::activeContext->GetMainRenderDest(opaquePass->graphicsPipelineDesc.renderDest, false);

        opaquePSOResolver.Prepare(opaquePass, ShaderProgram::Main, BE1::Min(counts.opaque, 1024));
    }

    // 3. Skybox RenderPass 를 할당한다.
    RenderPass *skyboxPass = AllocRenderPass(frameCamera, RenderPassType::Skybox, {}, VertexInputLayoutId::XyzStColor, counts.skybox);
    if (skyboxPass) {
        skyboxPass->graphicsPipelineDesc.depthStencilStateType = GetDepthState(frameCamera->projectionPolicy, false);
        RenderContext::activeContext->GetMainRenderDest(skyboxPass->graphicsPipelineDesc.renderDest, false);

        skyboxPSOResolver.Prepare(skyboxPass, ShaderProgram::Main, BE1::Min(counts.skybox, 1));
    }

    // 4. Transparent SSR receiver prepass 를 할당한다. 별도 depth 로 가장 가까운 한 layer 만 보존한다.
    ShaderFeatureSet transparentSSRPrepassFeatureSet;
    transparentSSRPrepassFeatureSet.EnableFeature(ShaderFeature::TransparentSSRPrepass);
    transparentSSRPrepassFeatureSet.EnableFeature(ShaderFeature::OutputNormal);
    transparentSSRPrepassFeatureSet.EnableFeature(ShaderFeature::OutputVelocity);
    transparentSSRPrepassFeatureSet.EnableFeature(ShaderFeature::OutputRoughness);
    RenderPass *transparentSSRPrepass = AllocRenderPass(frameCamera, RenderPassType::TransparentSSRPrepass, transparentSSRPrepassFeatureSet, VertexInputLayoutId::XyzStColorNormalTangent, counts.transparentSSR);
    if (transparentSSRPrepass) {
        transparentSSRPrepass->graphicsPipelineDesc.depthStencilStateType = GetDepthState(frameCamera->projectionPolicy, true);
        RHI::RenderDest &renderDest = transparentSSRPrepass->graphicsPipelineDesc.renderDest;
        renderDest.renderTargetCount = 2;
        renderDest.renderTargetFormats[0] = frameCamera->transparentSSRNormalRoughnessTexture->GetFormat();
        renderDest.renderTargetFormats[1] = frameCamera->transparentSSRVelocityTexture->GetFormat();
        renderDest.depthStencilFormat = RenderContext::activeContext->GetMainRTDepthFormat();
        renderDest.sampleCount = 1;
        transparentSSRPrepassPSOResolver.Prepare(transparentSSRPrepass, ShaderProgram::Prepass, BE1::Min(counts.transparentSSR, 256));
    }

    // 5. Blend RenderPass 를 할당한다.
    RenderPass *blendPass = AllocRenderPass(frameCamera, RenderPassType::Transparent, {}, VertexInputLayoutId::XyzStColorNormalTangent, counts.blend);
    if (blendPass) {
        blendPass->graphicsPipelineDesc.depthStencilStateType = GetDepthState(frameCamera->projectionPolicy, false);
        RenderContext::activeContext->GetMainRenderDest(blendPass->graphicsPipelineDesc.renderDest, frameCamera->taaResolve);

        blendPSOResolver.Prepare(blendPass, ShaderProgram::Main, BE1::Min(counts.blend, 256));
    }

    return { prepass, opaquePass, skyboxPass, transparentSSRPrepass, blendPass };
}

void RenderPassBuilder::AddSceneDrawSurfs(const FrameCamera *frameCamera, const ScenePasses &passes) {
    const bool allowAsyncPSOBuild = !BE1::HasFlag(frameCamera->flags, RenderCamera::Flag::DisableAsyncPSOBuild);
    const bool directLighting = frameCamera->numFrameDirectionalLights > 0 || frameCamera->numFrameLocalLights > 0;
    const bool indirectLighting = frameCamera->skyLightDiffuseIrradianceCubeMap && frameCamera->skyLightSpecularPrefilteredCubeMap;
    RenderPass *skyboxPass = passes.skyboxPass;
    RenderPass *transparentSSRPrepass = passes.transparentSSRPrepass;
    RenderPass *blendPass = passes.blendPass;

    // 카메라에 보이는 모든 surfaces 를 순회하면서, 각 render pass 에 visible surfaces 를 추가한다.
    for (int i = 0; i < frameCamera->numFrameSurfs; ++i) {
        const FrameSurf *frameSurf = frameCamera->frameSurfs[i];

        if (!BE1::HasFlag(frameSurf->flags, FrameSurf::Flag::CameraVisible)) {
            continue;
        }

        // 각 surface 의 특성 (material, featureSet, maxVertexWeights) 에 따라 PSO, inputLayoutId 를 얻고, DrawSurf2 를 추가한다.
        if (BE1::HasFlag(frameSurf->flags, FrameSurf::Flag::Skybox)) {
            assert(skyboxPass);
            const RenderPassPSOResolver::ResolveResult rr = skyboxPSOResolver.Resolve(frameSurf, frameSurf->baseFeatureSet | skyboxPass->featureSet, allowAsyncPSOBuild);
            AddDrawSurf(skyboxPass, frameSurf, 0, rr.inputLayoutId, rr.pso);
        } else if (frameSurf->material->GetRenderingMode() == Material::RenderingMode::Blend) {
            if (transparentSSRPrepass && IsTransparentSSRReceiver(frameSurf)) {
                const ShaderFeatureSet featureSet = frameSurf->baseFeatureSet | transparentSSRPrepass->featureSet;
                const RenderPassPSOResolver::ResolveResult rr = transparentSSRPrepassPSOResolver.Resolve(frameSurf, featureSet, allowAsyncPSOBuild);
                AddDrawSurf(transparentSSRPrepass, frameSurf, BuildDepthSortKey(frameSurf, rr.pso), rr.inputLayoutId, rr.pso);
            }
            assert(blendPass);
            const ShaderFeatureSet featureSet = BuildSurfaceFeatureSet(frameSurf, blendPass, directLighting, indirectLighting);
            const RenderPassPSOResolver::ResolveResult rr = blendPSOResolver.Resolve(frameSurf, featureSet, allowAsyncPSOBuild);
            AddDrawSurf(blendPass, frameSurf, BuildTransparentSortKey(frameSurf), rr.inputLayoutId, rr.pso);
        } else {
            AddOpaqueDrawSurfs(frameSurf, passes, directLighting, indirectLighting, allowAsyncPSOBuild);
        }
    }
}

void RenderPassBuilder::AddOpaqueDrawSurfs(const FrameSurf *frameSurf, const ScenePasses &passes, bool directLighting, bool indirectLighting, bool allowAsyncPSOBuild) {
    RenderPass *prepass = passes.prepass;
    RenderPass *opaquePass = passes.opaquePass;
    assert(opaquePass);

    RHI::PipelineState *prepassPSO = nullptr;
    VertexInputLayoutId prepassInputLayoutId = VertexInputLayoutId::XyzStColorNormalTangent;
    if (prepass) {
        const ShaderFeatureSet featureSet = frameSurf->baseFeatureSet | prepass->featureSet;
        const RenderPassPSOResolver::ResolveResult rr = prepassPSOResolver.Resolve(frameSurf, featureSet, allowAsyncPSOBuild);
        prepassPSO = rr.pso;
        prepassInputLayoutId = rr.inputLayoutId;
    }

    ShaderFeatureSet featureSet = BuildSurfaceFeatureSet(frameSurf, opaquePass, directLighting, indirectLighting);
    if (prepass) {
        // Alpha cutoff/dither coverage 는 prepass 에서만 수행하고 color 는 일반 opaque permutation 을 재사용한다.
        featureSet.flags &= ~ShaderFeatureSet::AlphaTestMask;
    }
    const RenderPassPSOResolver::ResolveResult rr = opaquePSOResolver.Resolve(frameSurf, featureSet, allowAsyncPSOBuild);

    if (prepass) {
        // 두 PSO 를 모두 요청한 뒤 함께 등록하여 비동기 컴파일 중 Prepass 또는 Main 만 그려지는 것을 막는다.
        if (!prepassPSO || !rr.pso) {
            return;
        }
        AddDrawSurf(prepass, frameSurf, BuildDepthSortKey(frameSurf, prepassPSO), prepassInputLayoutId, prepassPSO);
    }
    AddDrawSurf(opaquePass, frameSurf, BuildOpaqueSortKey(frameSurf, rr.pso), rr.inputLayoutId, rr.pso);
}

template <uint32_t BitsPerPass, typename Counter>
static void RadixSortDrawSurfs(const DrawSurf2 **drawSurfs, uint32_t numDrawSurfs, const DrawSurf2 **tempDrawSurfs) {
    constexpr uint32_t NumBuckets = 1u << BitsPerPass;
    constexpr uint32_t BucketMask = NumBuckets - 1;
    constexpr uint32_t NumPasses = (64 + BitsPerPass - 1) / BitsPerPass;
    assert(numDrawSurfs > 0 && numDrawSurfs <= std::numeric_limits<Counter>::max());

    Counter buckets[NumPasses][NumBuckets] = {};
    for (uint32_t i = 0; i < numDrawSurfs; ++i) {
        const uint64_t key = drawSurfs[i]->sortKey;
        for (uint32_t pass = 0; pass < NumPasses; ++pass) {
            ++buckets[pass][(key >> (pass * BitsPerPass)) & BucketMask];
        }
    }

    const DrawSurf2 **src = drawSurfs;
    const DrawSurf2 **dst = tempDrawSurfs;
    for (uint32_t pass = 0; pass < NumPasses; ++pass) {
        const uint32_t shift = pass * BitsPerPass;
        Counter *offsets = buckets[pass];

        // 모든 키가 같은 버킷에 속하면 현재 순서를 그대로 유지한다.
        if (offsets[(src[0]->sortKey >> shift) & BucketMask] == numDrawSurfs) {
            continue;
        }

        uint32_t sum = 0;
        for (uint32_t i = 0; i < NumBuckets; ++i) {
            const uint32_t count = offsets[i];
            offsets[i] = static_cast<Counter>(sum);
            sum += count;
        }

        for (uint32_t i = 0; i < numDrawSurfs; ++i) {
            const DrawSurf2 *drawSurf = src[i];
            const uint32_t bucket = (drawSurf->sortKey >> shift) & BucketMask;
            dst[offsets[bucket]++] = drawSurf;
        }
        std::swap(src, dst);
    }

    // 실제 정렬 횟수가 홀수이면 최종 목록이 임시 버퍼에 남는다.
    if (src != drawSurfs) {
        memcpy(drawSurfs, src, numDrawSurfs * sizeof(drawSurfs[0]));
    }
}

static void RadixSortDrawSurfs(const RenderPass *renderPass, const DrawSurf2 **tempDrawSurfs) {
    const uint32_t numDrawSurfs = renderPass->numDrawSurfs;
    const DrawSurf2 **drawSurfs = renderPass->drawSurfs;

    // DrawSurf 가 1280 개 이상이면 11 또는 12 비트씩 처리해 최대 정렬 횟수를 8 회에서 6 회로 줄인다.
    // 11 비트와 12 비트 정렬은 65535 개까지 16 비트 카운터를 사용해 집계 테이블 크기를 절반으로 줄인다.
    if (numDrawSurfs < 1280) {
        RadixSortDrawSurfs<8, uint32_t>(drawSurfs, numDrawSurfs, tempDrawSurfs);
    } else if (numDrawSurfs < 2816) {
        RadixSortDrawSurfs<11, uint16_t>(drawSurfs, numDrawSurfs, tempDrawSurfs);
    } else if (numDrawSurfs <= UINT16_MAX) {
        RadixSortDrawSurfs<12, uint16_t>(drawSurfs, numDrawSurfs, tempDrawSurfs);
    } else {
        RadixSortDrawSurfs<12, uint32_t>(drawSurfs, numDrawSurfs, tempDrawSurfs);
    }
}

void RenderPassBuilder::SortSceneDrawSurfs(RenderFrame *frame, const ScenePasses &passes) {
    // 필요한 경우 각 render pass 마다 surface 들을 sorting 한다.
    if (passes.prepass) {
        SortDrawSurfs(frame, passes.prepass);
    }

    if (passes.opaquePass) {
        SortDrawSurfs(frame, passes.opaquePass);
    }

    if (passes.transparentSSRPrepass) {
        SortDrawSurfs(frame, passes.transparentSSRPrepass);
    }

    if (passes.blendPass) {
        SortDrawSurfs(frame, passes.blendPass);
    }
}

void RenderPassBuilder::BuildGuiPass(RenderFrame *frame, FrameCamera *frameCamera) {
    PROFILER_CPU_SCOPED_EVENT("RenderPassBuilder::BuildGuiPass");

    if (frameCamera->numFrameSurfs == 0) {
        return;
    }

    AllocDrawSurfs(frame, frameCamera, frameCamera->numFrameSurfs);

    RenderPass *guiPass = AllocRenderPass(frameCamera, RenderPassType::Gui, {}, VertexInputLayoutId::XyzStColor, frameCamera->numFrameSurfs);
    RenderContext::activeContext->GetSwapChainRenderDest(guiPass->graphicsPipelineDesc.renderDest);
    guiPass->graphicsPipelineDesc.depthStencilStateType = RHI::DepthStencilStateType::Disabled;

    guiPSOResolver.Prepare(guiPass, ShaderProgram::Main, BE1::Min(frameCamera->numFrameSurfs, 16u));

    for (uint32_t i = 0; i < frameCamera->numFrameSurfs; ++i) {
        const FrameSurf *frameSurf = frameCamera->frameSurfs[i];
        const ShaderFeatureSet featureSet = frameSurf->baseFeatureSet | guiPass->featureSet;
        const RenderPassPSOResolver::ResolveResult rr = guiPSOResolver.Resolve(frameSurf, featureSet);

        AddDrawSurf(guiPass, frameSurf, i, rr.inputLayoutId, rr.pso);
    }
}

void RenderPassBuilder::AddDrawSurf(RenderPass *renderPass, const FrameSurf *frameSurf, uint64_t sortKey, VertexInputLayoutId inputLayoutId, RHI::PipelineState *pso) {
    assert(renderPass->numDrawSurfs < renderPass->maxDrawSurfs);

    const uint32_t drawSurfIndex = renderPass->numDrawSurfs++;
    DrawSurf2 *passDrawSurf = &renderPass->drawSurfStorage[drawSurfIndex];
    passDrawSurf->frameSurf = frameSurf;
    passDrawSurf->sortKey = sortKey;
    passDrawSurf->inputLayoutId = inputLayoutId;
    passDrawSurf->pso = pso;

    renderPass->drawSurfs[drawSurfIndex] = passDrawSurf;
}

void RenderPassBuilder::SortDrawSurfs(RenderFrame *frame, RenderPass *renderPass) {
    PROFILER_CPU_SCOPED_EVENT("RenderPassBuilder::SortDrawSurfs");

    if (renderPass->numDrawSurfs == 0) {
        return;
    }

    if (renderPass->numDrawSurfs < 128) {
        std::sort(renderPass->drawSurfs, renderPass->drawSurfs + renderPass->numDrawSurfs, [](const DrawSurf2 *lhs, const DrawSurf2 *rhs) {
            return lhs->sortKey < rhs->sortKey;
        });
        return;
    }

    const DrawSurf2 **tempDrawSurfs = (const DrawSurf2 **)frame->MemAlloc(renderPass->numDrawSurfs * sizeof(tempDrawSurfs[0]));
    RadixSortDrawSurfs(renderPass, tempDrawSurfs);
}
