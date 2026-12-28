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
#include "RenderBackend.h"
#include "Image/BayerMatrix.h"
#include "Render/RenderWork/RenderWork.h"
#include "Render/RenderContext.h"
#include "Render/RenderSystem.h"
#include "Render/RenderInternal.h"
#include "Render/ShaderPipeline/ShaderPipeline.h"
#include "Render/Texture/Texture.h"
#include "Render/Texture/TextureManager.h"
#include "Shaders/ShaderInterop.h"
#include "Shaders/Fullscreen/FullscreenOutputInterop.h"
#include "Shaders/SSR/SSRInterop.h"
#include "Shaders/Shadow/ShadowDepthInterop.h"

RHI::FrameThreadData *RenderBackend::GetFrameThreadData() const {
    assert(frame);
    return frame->GetThreadData(0);
}

const RenderFrameSettings &RenderBackend::GetFrameSettings() const {
    assert(frame);
    return frame->GetRenderFrameSettings();
}

uint32_t RenderBackend::GetFrameIndex() const {
    assert(frame);
    return frame->GetFrameCount();
}

float RenderBackend::GetFrameTime() const {
    assert(frame);
    return frame->GetFrameTime();
}

void RenderBackend::Init() {
#ifdef USE_RENDER_TASK
    drawGroupId = BE1::Engine::taskManager->CreateGroup();
#endif

    InitDebugDraw();

    gpuTiming.Init();
}

void RenderBackend::Shutdown() {
    gpuTiming.Shutdown();

#ifdef USE_RENDER_TASK
    if (drawGroupId >= 0) {
        const bool destroyed = BE1::Engine::taskManager->DestroyGroup(drawGroupId);
        BE_ASSERT(destroyed);
        drawGroupId = -1;
    }
#endif
}

void RenderBackend::Execute(RenderFrame *frame) {
    // 이전에 사용이 완료된 리소스들을 해제한다.
    RHI::renderer->FreeRetiredResources(false);

    // 리소스 요청 처리
    RHI::renderer->FlushResourceRequests(frame->GetThreadData(0));

    ExecuteFrame(frame);

    // 이번 프레임에 Release/Delete 를 요청한 리소스들을 retiredResources 목록에 추가한다.
    RHI::renderer->DrainReleaseRequestsToRetireList();
}

void RenderBackend::ExecuteFrame(RenderFrame *frame) {
    uint64_t renderUsec = 0;
    BE1::ScopedCpuTimer renderTimer(renderUsec, true, [this](uint64_t elapsedUsec) noexcept {
        UpdateRenderFrameTime(elapsedUsec);
    });

    // 백엔드가 처리할 프레임 데이터
    this->frame = frame;

    UpdateFramePSOs();

    frameConstantBuffer = nullptr;
    cameraConstantBuffer = nullptr;

    const void *data = frame->GetCommands()->buffer;
    bool finished = false;

    while (!finished) {
        RenderCommandId cmdId = *reinterpret_cast<const RenderCommandId *>(data);

        switch (cmdId) {
        case RenderCommandId::RenderWork:
            data = ExecuteRenderWork(data);
            continue;
        case RenderCommandId::BeginContext:
            data = ExecuteBeginContext(data);
            continue;
        case RenderCommandId::DrawCamera:
            data = ExecuteDrawCamera(data);
            continue;
        case RenderCommandId::ScreenShot:
            data = ExecuteScreenshot(data);
            continue;
        case RenderCommandId::FinalizeFrame:
            data = ExecuteFinalizeFrame(data);
            continue;
        case RenderCommandId::SwapBuffers:
            data = ExecuteSwapBuffers(data);
            continue;
        case RenderCommandId::End:
            finished = true;
            continue;
        default:
            BE_ERRLOG("RenderBackend::ExecuteFrame: invalid render command ID (%i)\n", cmdId);
            finished = true;
            continue;
        }
    }
}

void RenderBackend::UpdateRenderFrameTime(uint64_t frameUsec) {
    static constexpr int StatUpdateFrameCount = 60;

    statRenderElapsedUsec += frameUsec;
    statRenderFrameCount++;

    // 60 프레임마다 평균 렌더링 시간을 계산한다.
    if (statRenderFrameCount >= StatUpdateFrameCount) {
        statRenderAverageUsec.store((float)statRenderElapsedUsec / statRenderFrameCount);

        statRenderElapsedUsec = 0;
        statRenderFrameCount = 0;
    }
}

void RenderBackend::DiscardGpuFrameTimings(const RenderContext *renderContext) {
    gpuTiming.Discard(renderContext);
}

void RenderBackend::RecordDrawStats(uint32_t drawCount, uint64_t drawTriangleCount, uint32_t instanceTableAllocCount, uint32_t instanceTableUploadBytes) {
    if (!frame->IsStatEnabled()) {
        return;
    }

    statDrawCount += drawCount;
    statDrawTriangleCount += drawTriangleCount;
    statInstanceTableAllocCount += instanceTableAllocCount;
    statInstanceTableUploadBytes += instanceTableUploadBytes;
}

void RenderBackend::UpdateFrameStats() {
    RenderContext::Stats stats;
    stats.visibleCameraCount = frame->NumFrameCameras();
    stats.visibleObjectCount = frame->NumFrameObjects();
    stats.visiblePointLightCount = frame->NumFramePointLights();
    stats.visibleSpotLightCount = frame->NumFrameSpotLights();
    stats.drawCount = statDrawCount;
    stats.drawTriangleCount = statDrawTriangleCount;
    stats.instanceTableAllocCount = statInstanceTableAllocCount;
    stats.instanceTableUploadBytes = statInstanceTableUploadBytes;
    stats.shadowAtlasRenderedViewCount = statShadowAtlasRenderedViewCount;
    stats.lightCullingZBinCount = frame->NumLightCullingZBins();
    stats.lightCullingWordCount = frame->NumLightCullingWords();

    // 모든 렌더 태스크가 완료된 현재 프레임의 다이나믹 버퍼 사용량을 합산한다.
    for (uint32_t threadIndex = 0; threadIndex < frame->NumRenderTaskThreads(); ++threadIndex) {
        stats.dynamicBufferUsedBytes += frame->GetThreadData(static_cast<int32_t>(threadIndex))->GetUsedBytes();
    }

    const FrameCamera *frameCameras = frame->GetFrameCameras();
    for (uint32_t cameraIndex = 0; cameraIndex < frame->NumFrameCameras(); ++cameraIndex) {
        const FrameCamera &frameCamera = frameCameras[cameraIndex];

        if (frameCamera.frameShadowAtlas) {
            const FrameShadowAtlas &shadowAtlas = *frameCamera.frameShadowAtlas;
            stats.shadowAtlasCandidateCount += shadowAtlas.numCandidates;
            stats.shadowAtlasSkippedLightCount += shadowAtlas.numSkippedLights;
            stats.shadowAtlasResolutionDowngradeCount += shadowAtlas.numResolutionDowngrades;
            stats.shadowAtlasAllocationFailureCount += shadowAtlas.numAllocationFailures;

            // 갱신/재사용 대상 shadow view 를 집계한다. 갱신 대상의 shadow surface 는 view 별로, instancing 전에 센다.
            for (uint32_t shadowViewIndex = 0; shadowViewIndex < shadowAtlas.numShadowViews; ++shadowViewIndex) {
                const FrameLocalShadowView &view = shadowAtlas.shadowViews[shadowViewIndex];
                if (!shadowAtlas.shadows[view.shadowIndex].updateDepth) {
                    stats.shadowAtlasReusedViewCount++;
                    continue;
                }
                stats.shadowAtlasUpdateViewCount++;
                stats.shadowAtlasDrawSurfaceCount += view.renderPass.numDrawSurfs;
            }
        }

        if (frameCamera.lightCulling.wordsPerTile == 0) {
            continue;
        }

        const uint32_t threadGroupCountX = BE1::DivCeil(frameCamera.lightCulling.tileCountX, ShaderLightCullingThreadGroupSizeX);
        const uint32_t threadGroupCountY = BE1::DivCeil(frameCamera.lightCulling.tileCountY, ShaderLightCullingThreadGroupSizeY);

        stats.lightCullingThreadGroupCount += static_cast<uint64_t>(threadGroupCountX) * threadGroupCountY * frameCamera.lightCulling.wordsPerTile;
    }

    stats.visibleDirectionalLightCount = frame->NumFrameDirectionalLights();
    stats.visibleLightCount = frame->NumFrameLocalLights() + stats.visibleDirectionalLightCount;

    currentContext->SetStats(stats);
}

bool RenderBackend::UploadFrameConstants() {
    frameConstantBuffer = frame->GetThreadData(0)->AllocConstant(sizeof(FrameConstants));
    if (!frameConstantBuffer) {
        return false;
    }

    FrameConstants *constants = reinterpret_cast<FrameConstants *>(frameConstantBuffer->mappedPtr);
    constants->frameTime = frame->GetFrameTime();
    constants->elapsedTime = frame->GetElapsedTime();
    constants->elapsedPrevTime = frame->GetElapsedPrevTime();
    constants->frameCount = frame->GetFrameCount();

    constants->shaderMaterialTableIndex = frame->GetShaderMaterialTableBindlessIndex();
    constants->shaderSurfaceTableIndex = frame->GetShaderSurfaceTableBindlessIndex();
    constants->shaderPointLightTableIndex = frame->GetShaderPointLightTableBindlessIndex();
    constants->shaderSpotLightTableIndex = frame->GetShaderSpotLightTableBindlessIndex();
    constants->shaderLightRefTableIndex = frame->GetShaderLightRefTableBindlessIndex();
    constants->shaderLightZBinTableIndex = frame->GetShaderLightZBinTableBindlessIndex();
    constants->shaderLightTileWordTableIndex = frame->GetShaderLightTileWordTableBindlessIndex();
    constants->shaderLocalFogVolumeTableIndex = frame->GetShaderLocalFogVolumeTableBindlessIndex();
    constants->shaderAPRayMarchingParamsTableIndex = frame->PrepareAPRayMarchingParamsTable();

    constants->feedbackBufferIndex = useTextureStreamingFeedback ? currentContext->textureStreamingFeedback.GetBindlessIndex() : 0;

    constants->dfgSumGGXTextureIndex = renderSystem->dfgSumGGXTexture->GetRHITexture()->GetBindlessIndex(RHI::ViewType::SRV);

    const RenderFrameSettings &frameSettings = frame->GetRenderFrameSettings();
    constants->specularAAVariance = frameSettings.specularAAVariance;
    constants->specularAALimit = frameSettings.specularAALimit;

    constants->shaderLocalShadowTableIndex = frame->GetShaderLocalShadowTableBindlessIndex();
    constants->shaderLocalShadowViewTableIndex = frame->GetShaderLocalShadowViewTableBindlessIndex();

    constants->stbnScalarTextureIndex = renderSystem->GetSTBNScalarTexture()->GetRHITexture()->GetBindlessIndex(RHI::ViewType::SRV);
    constants->stbnUnitVec2TextureIndex = renderSystem->GetSTBNUnitVec2Texture()->GetRHITexture()->GetBindlessIndex(RHI::ViewType::SRV);
    constants->stbnVec2TextureIndex = renderSystem->GetSTBNVec2Texture()->GetRHITexture()->GetBindlessIndex(RHI::ViewType::SRV);

    return true;
}

static void RemoveProjectionJitter(BE1::Mat4 &viewProjMatrix, const BE1::Vec2 &ndcJitter) {
    if (ndcJitter.x == 0.0f && ndcJitter.y == 0.0f) {
        return;
    }

    viewProjMatrix[0] -= viewProjMatrix[3] * ndcJitter.x;
    viewProjMatrix[1] -= viewProjMatrix[3] * ndcJitter.y;
}

void RenderBackend::InitCameraShaderParams() {
    const RenderFrameSettings &frameSettings = frame->GetRenderFrameSettings();

    uint32_t flags = currentFrameCamera->numFrameDirectionalLights << ShaderCameraDirectionalLightCountShift;
    if (currentFrameCamera->projectionOrthogonal) {
        flags |= ShaderCameraFlag::ProjectionOrthogonal;
    }

    if (frameSettings.lightCullingZBin) {
        flags |= ShaderCameraFlag::UseLightZBin;
    }

    if (frameSettings.specularAA) {
        flags |= ShaderCameraFlag::UseSpecularAA;
    }

    cameraShaderFlags = flags;
    lightTransmittance = {};
    aerialPerspective = {};
    apRayMarchingParamsTableOffset = AerialPerspectiveInvalidOffset;
}

void RenderBackend::UploadCameraConstants(const ShaderCSMData *csmData, const ShaderShadowAtlasData &shadowAtlasData) {
    PROFILER_CPU_SCOPED_EVENT("RenderBackend::UploadCameraConstants");

    const RenderFrameSettings &frameSettings = frame->GetRenderFrameSettings();
    CameraConstants *constants = reinterpret_cast<CameraConstants *>(cameraConstantBuffer->mappedPtr);

    ALIGN_AS32 BE1::Mat4 unjitteredViewProjMatrix = currentFrameCamera->viewProjMatrix;
    ALIGN_AS32 BE1::Mat4 prevUnjitteredViewProjMatrix = currentFrameCamera->prevViewProjMatrix;

    // jittered view projection matrix 에서 jittering 제거
    RemoveProjectionJitter(unjitteredViewProjMatrix, currentFrameCamera->ndcJitter);
    RemoveProjectionJitter(prevUnjitteredViewProjMatrix, currentFrameCamera->prevNdcJitter);

    BE1::simdProcessor->Memcpy(&constants->viewProjMatrix, &currentFrameCamera->viewProjMatrix, sizeof(constants->viewProjMatrix));
    BE1::simdProcessor->Memcpy(&constants->invViewProjMatrix, &currentFrameCamera->invViewProjMatrix, sizeof(constants->invViewProjMatrix));
    BE1::simdProcessor->Memcpy(&constants->unjitteredViewProjMatrix, &unjitteredViewProjMatrix, sizeof(constants->unjitteredViewProjMatrix));
    BE1::simdProcessor->Memcpy(&constants->prevViewProjMatrix, &currentFrameCamera->prevViewProjMatrix, sizeof(constants->prevViewProjMatrix));
    BE1::simdProcessor->Memcpy(&constants->prevInvViewProjMatrix, &currentFrameCamera->prevInvViewProjMatrix, sizeof(constants->prevInvViewProjMatrix));
    BE1::simdProcessor->Memcpy(&constants->prevUnjitteredViewProjMatrix, &prevUnjitteredViewProjMatrix, sizeof(constants->prevUnjitteredViewProjMatrix));
    BE1::simdProcessor->Memcpy(&constants->hiZCullViewProjMatrix, &currentFrameCamera->hiZCullViewProjMatrix, sizeof(constants->hiZCullViewProjMatrix));

    for (uint32_t row = 0; row < 3; ++row) {
        const BE1::Vec4 &viewRow = currentFrameCamera->viewMatrix[row];
        constants->viewRotation.m[row][0] = viewRow.x;
        constants->viewRotation.m[row][1] = viewRow.y;
        constants->viewRotation.m[row][2] = viewRow.z;
        constants->viewRotation.m[row][3] = 0.0f;
    }

    const bool useDitheredCSM = frameSettings.csmDitheredTransition && csmData && csmData->cascadeCount > 1 && csmData->invBlendWidth > 0.0f;

    constants->cameraOrigin = float3(currentFrameCamera->origin);
    constants->depthClearValue = currentFrameCamera->projectionPolicy.GetDepthClearValue();
    constants->cameraForward = float3(currentFrameCamera->axis[0]);
    constants->flags = cameraShaderFlags | (useDitheredCSM ? ShaderCameraFlag::UseDitheredCSM : 0u);
    constants->prevCameraOrigin = float3(currentFrameCamera->prevOrigin);
    constants->cameraUnchanged = currentFrameCamera->cameraUnchanged ? 1u : 0u;
    constants->prevCameraForward = float3(currentFrameCamera->prevForward);
    constants->fogAnisotropy = currentFrameCamera->fog.anisotropy;

    // prepass 와 동일한 jitter 를 사용해 뷰 공간에서 직접 복원한다.
    BE1::Vec4 projectionScaleBiasXY = currentFrameCamera->projectionScaleBiasXY;
    projectionScaleBiasXY.z += currentFrameCamera->ndcJitter.x;
    projectionScaleBiasXY.w += currentFrameCamera->ndcJitter.y;

    // clip.xy = view.xy * projectionScaleBiasXY.xy + projectionScaleBiasXY.zw * clip.w
    // clip.w = -view.z (원근 투영), 1 (직교 투영)
    // ndc.xy = view.xy * projectionScaleBiasXY.xy / clip.w + projectionScaleBiasXY.zw
    constants->projectionScaleBiasXY = float4(projectionScaleBiasXY);

    const float invProjectionScaleX = 1.0f / projectionScaleBiasXY.x;
    const float invProjectionScaleY = 1.0f / projectionScaleBiasXY.y;

    // ndc.xy = uv * float2(2, -2) + float2(-1, 1)
    // view.xy = (ndc.xy - projectionScaleBiasXY.zw) / projectionScaleBiasXY.xy * clip.w
    // view.xy = (uv * float2(2, -2) + float2(-1, 1) - projectionScaleBiasXY.zw) / projectionScaleBiasXY.xy * clip.w
    // view.xy = (uv * (float2(2, -2) / projectionScaleBiasXY.xy)) * clip.w + ((float2(-1, 1) - projectionScaleBiasXY.zw) / projectionScaleBiasXY.xy) * clip.w
    // view.xy = (uv * uvToViewScaleBiasXY.xy + uvToViewScaleBiasXY.zw) * clip.w
    constants->uvToViewScaleBiasXY = float4(
        (+2.0f * invProjectionScaleX),
        (-2.0f * invProjectionScaleY),
        (-1.0f - projectionScaleBiasXY.z) * invProjectionScaleX,
        (+1.0f - projectionScaleBiasXY.w) * invProjectionScaleY);

    constants->renderSize = float2((float)currentFrameCamera->renderWidth, (float)currentFrameCamera->renderHeight);
    constants->renderSizeRcp = float2(
        currentFrameCamera->renderWidth > 0 ? 1.0f / currentFrameCamera->renderWidth : 0.0f,
        currentFrameCamera->renderHeight > 0 ? 1.0f / currentFrameCamera->renderHeight : 0.0f);
    constants->uvJitter = float2(currentFrameCamera->ndcJitter.x * 0.5f, currentFrameCamera->ndcJitter.y * -0.5f);
    constants->localFogVolumeTableOffset = currentFrameCamera->firstFrameLocalFogVolume;
    constants->numLocalFogVolumes = currentFrameCamera->numFrameLocalFogVolumes;

    constants->projectionScaleBiasZ = float2(currentFrameCamera->projectionScaleBiasZ);
    constants->lightCullingZBinScale = currentFrameCamera->lightCulling.zBinScale;
    constants->lightCullingZBinBias = currentFrameCamera->lightCulling.zBinBias;
    constants->numLocalLights = currentFrameCamera->numFrameLocalLights;
    constants->lightCullingLightRefTableOffset = currentFrameCamera->lightCulling.lightRefTableOffset;
    constants->lightCullingZBinTableOffset = currentFrameCamera->lightCulling.zBinTableOffset;
    constants->lightCullingTileWordTableOffset = currentFrameCamera->lightCulling.tileWordTableOffset;
    constants->lightCullingTileCountX = currentFrameCamera->lightCulling.tileCountX;
    constants->lightCullingTileCountY = currentFrameCamera->lightCulling.tileCountY;
    constants->lightCullingWordsPerTile = currentFrameCamera->lightCulling.wordsPerTile;
    constants->lightCullingDebugMode = frameSettings.lightCullingDebugMode;
    constants->shadowedDirectionalLightIndex = csmData ? currentFrameCamera->shadowedDirectionalLightIndex : ShaderMaxDirectionalLightsPerView;

    constants->ssrUpsampledReflectionTextureIndex = currentFrameCamera->ssrUpsampledReflectionTexture ? currentFrameCamera->ssrUpsampledReflectionTexture->GetBindlessIndex(RHI::ViewType::SRV) : 0;
    constants->transparentSSRUpsampledReflectionTextureIndex = currentFrameCamera->transparentSSRUpsampledReflectionTexture ? currentFrameCamera->transparentSSRUpsampledReflectionTexture->GetBindlessIndex(RHI::ViewType::SRV) : 0;
    constants->transparentSSRDepthTextureIndex = currentFrameCamera->transparentSSRDepthTexture ? currentFrameCamera->transparentSSRDepthTexture->GetBindlessIndex(RHI::ViewType::SRV) : 0;

    const BE1::Mat3 &skyLightAxis = currentFrameCamera->skyLightAxis;
    constants->skyLightAxis = float3x4(
        skyLightAxis[0].x, skyLightAxis[0].y, skyLightAxis[0].z, 0.0f,
        skyLightAxis[1].x, skyLightAxis[1].y, skyLightAxis[1].z, 0.0f,
        skyLightAxis[2].x, skyLightAxis[2].y, skyLightAxis[2].z, 0.0f);
    constants->skyLightColor = float3(currentFrameCamera->skyLightColor);
    constants->skyLightIntensity = currentFrameCamera->skyLightIntensity;

    constants->skyLightDiffuseIrradianceCubeMapIndex = currentFrameCamera->skyLightDiffuseIrradianceCubeMap ? currentFrameCamera->skyLightDiffuseIrradianceCubeMap->GetBindlessIndex(RHI::ViewType::SRV) : 0;
    constants->skyLightSpecularCubeMapIndex = currentFrameCamera->skyLightSpecularPrefilteredCubeMap ? currentFrameCamera->skyLightSpecularPrefilteredCubeMap->GetBindlessIndex(RHI::ViewType::SRV) : 0;
    constants->skyLightSpecularMipCount = currentFrameCamera->skyLightSpecularPrefilteredCubeMapMipCount;
    constants->aoTextureIndex = currentFrameCamera->applyAO ? currentFrameCamera->ao.textureSet.outputTexture->GetBindlessIndex(RHI::ViewType::SRV) : 0;

    // Shadow depth 기록 결과가 확정된 뒤 최종 샘플링 데이터를 upload 메모리에 한 번만 쓴다.
    if (csmData) {
        constants->csm = *csmData;
    } else {
        constants->csm.cascadeCount = 0;
    }

    constants->shadowAtlas = shadowAtlasData;
    const BE1::Color3 &skyboxRadianceScale = currentFrameCamera->skyboxRadianceScale;
    constants->skyboxRadianceScale = float4(skyboxRadianceScale.r, skyboxRadianceScale.g, skyboxRadianceScale.b, 1.0f);

    // Ocean/Transparent 에 사용할 볼륨 텍스처는 fog 패스가 성공한 경우에만 참조한다.
    const FrameVolumetricFog &volumetric = currentFrameCamera->fog.volumetric;
    const bool useVFog = (cameraShaderFlags & ShaderCameraFlag::UseVFog) != 0;
    constants->heightFogParams = currentFrameCamera->fog.heightFogParams;
    constants->vfogParams = volumetric.vfogParams;
    constants->vfogIntegratedTextureIndex = useVFog ? volumetric.integratedTexture->GetBindlessIndex(RHI::ViewType::SRV) : 0;
    constants->fogNearDepth = currentFrameCamera->fog.nearDepth;
    constants->skyLightRadianceSHBufferIndex = currentFrameCamera->skyLightRadianceSHCoefficients ? currentFrameCamera->skyLightRadianceSHCoefficients->GetBindlessIndex(RHI::ViewType::SRV) : 0;

    constants->atmosphereLightTransmittance = lightTransmittance;
    constants->aerialPerspective = aerialPerspective;
    constants->apRayMarchingParamsTableOffset = apRayMarchingParamsTableOffset;

    for (uint32_t i = 0; i < currentFrameCamera->numFrameDirectionalLights; ++i) {
        const FrameLight *frameLight = currentFrameCamera->frameDirectionalLights[i];
        ShaderDirectionalLight &directionalLight = constants->directionalLights[i];
        directionalLight.direction = float3(frameLight->axis[0]);
        directionalLight.flags = static_cast<uint32_t>(frameLight->flags);
        directionalLight.intensityRGB = float3(frameLight->intensityRGB);

        float horizonHalfWidth = 0.0f;
        if (frameLight->atmosphereRole != RenderLight::AtmosphereRole::None) {
            const uint32_t atmosphereLightIndex = frameLight->atmosphereRole == RenderLight::AtmosphereRole::Sun ? AtmosphereLightIndex::Sun : AtmosphereLightIndex::Moon;

            // 단위 구에서 원반의 위아래 끝을 잇는 현의 길이의 절반을 halfWidth 로 간주한다. (but, shader 코드에서 나눗셈을 줄이기 위해 여기에 groundRadius 를 곱한다)
            const float sinAngularRadius = currentFrameCamera->atmosphereSky.atmosphereLights[atmosphereLightIndex].sinAngularRadius;
            horizonHalfWidth = lightTransmittance.groundRadius * sinAngularRadius;
        }
        directionalLight.atmosphereHorizonHalfWidth = horizonHalfWidth;
        directionalLight.fogScatteringIntensity = frameLight->fogScatteringIntensity;
    }
}

void RenderBackend::UpdateFramePSOs() {
    renderSystem->GetHiZ().UpdateFramePSOs();
    renderSystem->GetSSRHiZ().UpdateFramePSOs();
    renderSystem->GetSSRSceneColorHistory().UpdateFramePSOs();
    const uint32_t ssrResolutionMode = frame->GetRenderFrameSettings().ssrResolutionMode;
    frameSSRTracePSO = ShaderPipeline::GetReadyPSO(renderSystem->ssrTracePipelines[ssrResolutionMode]);
    frameSSRRadianceResolvePSO = ShaderPipeline::GetReadyPSO(renderSystem->ssrRadianceResolvePipeline);
    frameSSRTemporalPSO = ShaderPipeline::GetReadyPSO(renderSystem->ssrTemporalPipelines[ssrResolutionMode]);
    frameSSRUpsamplePSO = ShaderPipeline::GetReadyPSO(renderSystem->ssrUpsamplePipelines[ssrResolutionMode]);
    renderSystem->GetScreenSpaceAO().UpdateFramePSOs(frame->GetRenderFrameSettings());
    renderSystem->GetVolumetricFog().UpdateFramePSOs();
    renderSystem->GetBloom().UpdateFramePSOs();
    renderSystem->GetPostLuminance().UpdateFramePSOs();

    frameMSAAResolveDepthPSO = ShaderPipeline::GetReadyPSO(renderSystem->msaaResolveDepthPipeline);
    frameMSAAResolveDepthNormalPSO = ShaderPipeline::GetReadyPSO(renderSystem->msaaResolveDepthNormalPipeline);
    frameMSAAResolveVelocityPSO = ShaderPipeline::GetReadyPSO(renderSystem->msaaResolveVelocityPipeline);
    frameLightCullingPSO = ShaderPipeline::GetReadyPSO(renderSystem->lightCullingPipeline);
    frameTAAResolvePSO = ShaderPipeline::GetReadyPSO(renderSystem->taaResolvePipeline);
    frameFinalPostProcessPSO = ShaderPipeline::GetReadyPSO(renderSystem->finalPostProcessPipeline);
}

const void *RenderBackend::ExecuteRenderWork(const void *data) {
    PROFILER_CPU_SCOPED_EVENT("RenderBackend::ExecuteRenderWork");

    const RenderWorkRenderCommand *cmd = reinterpret_cast<const RenderWorkRenderCommand *>(data);
    RenderWork *renderWork = cmd->renderWork;
    if (!renderWork) {
        return (const void *)(cmd + 1);
    }

    RHI::FrameThreadData *frameThreadData = frame->GetThreadData(0);
    RHI::CommandList *commandList = frameThreadData->BeginCommandList(RHI::CommandQueueType::Graphics);

    // render work 의 커맨드 리스트를 기록한다.
    if (renderWork->RecordCommands(frameThreadData, commandList)) {
        commandList->CloseAndExecute();

        // 커맨드 리스트를 그래픽스 큐에 제출했음을 표시한다.
        renderWork->MarkCommandListSubmitted();
    } else {
        commandList->Close();
    }
    return (const void *)(cmd + 1);
}

const void *RenderBackend::ExecuteBeginContext(const void *data) {
    PROFILER_CPU_SCOPED_EVENT("RenderBackend::ExecuteBeginContext");

    const BeginContextRenderCommand *cmd = reinterpret_cast<const BeginContextRenderCommand *>(data);

    currentContext = cmd->renderContext;
    frameImagePSO = cmd->imagePSO;
    frameHDROutputPSO = cmd->hdrOutputPSO;
    useGpuTiming = cmd->useGpuTiming;
    useTextureStreamingFeedback = cmd->useTextureStreamingFeedback;
    useSwapChainOutput = cmd->useSwapChainOutput;

    // 컨텍스트 준비에 실패하면 이전 컨텍스트의 프레임 상수를 재사용하지 않는다.
    frameConstantBuffer = nullptr;
    oceanSurfaceQueryReadbackFrame = nullptr;

    // 통계 변수를 초기화한다.
    statDrawCount = 0;
    statDrawTriangleCount = 0;
    statInstanceTableAllocCount = 0;
    statInstanceTableUploadBytes = 0;
    statShadowAtlasRenderedViewCount = 0;

    mainCommandList = frame->GetThreadData(0)->BeginCommandList(RHI::CommandQueueType::Graphics);

    if (useGpuTiming) {
        gpuTiming.BeginFrame(mainCommandList, frame, currentContext);
    }

    const FrameOceanSurface *frameOceanSurface = frame->GetFrameOceanSurface();
    if (frameOceanSurface && useSwapChainOutput && currentContext == renderSystem->mainRenderContext) {
        renderSystem->gpuOcean.ApplySimulationSettings(frameOceanSurface->simulationSettings, frameOceanSurface->settingsRevision);

        // main render context 의 swap-chain 프레임마다 ocean simulation 을 한 프레임 진행한다.
        if (renderSystem->gpuOcean.Update(mainCommandList, frame->GetThreadData(0), frame->GetFrameTime())) {
            if (frameOceanSurface->surfaceQueryCount > 0) {
                // ocean surface query 결과를 GPU 에서 readback 한다.
                oceanSurfaceQueryReadbackFrame = renderSystem->gpuOceanSurface.DispatchQueries(mainCommandList, frame->GetThreadData(0), frameOceanSurface->surfaceQueries, frameOceanSurface->surfaceQueryCount, frameOceanSurface->surfaceSettings.height);
            }
        }
    }

    if (useSwapChainOutput) {
        if (currentContext->frameCompositionTextureNeedsClear) {
            // 새로 생성된 frameCompositionTexture 는 실제로 처음 사용할 때 한 번만 초기화한다.
            RHI::RenderPassImage outputImage = RHI::RenderPassImage::Color(
                currentContext->frameCompositionTexture, RHI::ViewID::PrimaryID, RHI::RenderPassImage::LoadAction::Clear, RHI::RenderPassImage::StoreAction::Store,
                RHI::GPUResourceState::ShaderResource, RHI::GPUResourceState::ShaderResource).WithClearValue(RHI::ClearValue::Color(currentContext->GetBaseClearColor()));
            RHI::renderer->BeginRenderPass(mainCommandList, &outputImage, 1);
            RHI::renderer->EndRenderPass(mainCommandList);
            currentContext->frameCompositionTextureNeedsClear = false;
        }
    }

#ifdef USE_MIPMAP_STREAMING
    if (useTextureStreamingFeedback) {
        currentContext->textureStreamingFeedback.ClearBuffer(mainCommandList);
    }
#endif

    // 각 카메라 별로 참조할 ShaderSurface 테이블을 GPU 에 업로드한다.
    if (!frame->UploadShaderSurfaceTable(frame->GetThreadData(0), mainCommandList)) {
        BE_WARNLOG("RenderBackend::ExecuteBeginContext: failed to upload shader surface table\n");
        mainCommandList->CloseAndExecute();
        return (const void *)(cmd + 1);
    }

    // 각 카메라 별로 참조할 local shadow/view 테이블을 GPU 에 업로드한다.
    if (!frame->UploadShaderShadowTable(frame->GetThreadData(0), mainCommandList)) {
        BE_WARNLOG("RenderBackend::ExecuteBeginContext: failed to upload shader shadow tables\n");
        mainCommandList->CloseAndExecute();
        return (const void *)(cmd + 1);
    }

    // 각 카메라 별로 참조할 ShaderMaterial 테이블을 GPU 에 업로드한다.
    if (!frame->UploadShaderMaterialTable(frame->GetThreadData(0), mainCommandList)) {
        BE_WARNLOG("RenderBackend::ExecuteBeginContext: failed to upload shader material table\n");
        mainCommandList->CloseAndExecute();
        return (const void *)(cmd + 1);
    }

    // 각 카메라가 참조할 로컬 매질과 프록셀 범위 테이블을 GPU 에 업로드한다.
    if (!frame->UploadShaderLocalFogVolumeTable(frame->GetThreadData(0), mainCommandList)) {
        BE_WARNLOG("RenderBackend::ExecuteBeginContext: failed to upload shader local fog volume table\n");
        // 업로드 실패 시 이전 프레임의 테이블을 참조하지 않도록 컨텍스트 준비를 중단한다.
        mainCommandList->CloseAndExecute();
        return (const void *)(cmd + 1);
    }

    // 각 카메라 별로 참조할 local light (ShaderPointLight/ShaderSpotLight) 테이블을 GPU 에 업로드한다.
    if (!frame->UploadShaderLightTable(frame->GetThreadData(0), mainCommandList)) {
        BE_WARNLOG("RenderBackend::ExecuteBeginContext: failed to upload shader light table\n");
        mainCommandList->CloseAndExecute();
        return (const void *)(cmd + 1);
    }

    // 각 카메라 별로 visible light 참조 테이블과 z-bin 테이블을 GPU 에 업로드한다.
    if (!frame->UploadShaderLightCullingTable(frame->GetThreadData(0), mainCommandList)) {
        BE_WARNLOG("RenderBackend::ExecuteBeginContext: failed to upload shader light culling table\n");
        mainCommandList->CloseAndExecute();
        return (const void *)(cmd + 1);
    }

    // 각 카메라의 visible light 화면 영역을 tile 단위 flat bit mask 로 변환한다.
    if (!DispatchLightCulling()) {
        BE_WARNLOG("RenderBackend::ExecuteBeginContext: failed to build shader light tile masks\n");
        mainCommandList->CloseAndExecute();
        return (const void *)(cmd + 1);
    }

    // 이번 프레임에 사용할 상수 데이터를 GPU 에 업로드한다.
    if (!UploadFrameConstants()) {
        BE_WARNLOG("RenderBackend::ExecuteBeginContext: failed to upload frame constants\n");
    }

    mainCommandList->CloseAndExecute();

    return (const void *)(cmd + 1);
}

static const RenderPass *FindRenderPass(const FrameCamera *frameCamera, RenderPassType renderPassType) {
    for (uint32_t passIndex = 0; passIndex < frameCamera->numRenderPasses; ++passIndex) {
        const RenderPass *renderPass = &frameCamera->renderPasses[passIndex];
        if (renderPass->type == renderPassType) {
            return renderPass;
        }
    }
    return nullptr;
}

static void InvalidateShadowAtlasUpdates(const FrameCamera *frameCamera) {
    const FrameShadowAtlas *shadowAtlas = frameCamera->frameShadowAtlas;
    if (!shadowAtlas) {
        return;
    }

    // 프런트엔드에서 border 를 갱신했어도 depth 기록을 실행하지 못했다면 이전 결과를 재사용할 수 없다.
    for (uint32_t shadowIndex = 0; shadowIndex < shadowAtlas->numShadows; ++shadowIndex) {
        const FrameLocalShadow &shadow = shadowAtlas->shadows[shadowIndex];
        if (shadow.updateDepth) {
            shadow.renderState->SetDepthValid(false);
        }
    }
}

const void *RenderBackend::ExecuteDrawCamera(const void *data) {
    PROFILER_CPU_SCOPED_EVENT("RenderBackend::ExecuteDrawCamera");

    const DrawCameraRenderCommand *cmd = reinterpret_cast<const DrawCameraRenderCommand *>(data);

    currentFrameCamera = cmd->frameCamera;

    const RenderFrameSettings &frameSettings = frame->GetRenderFrameSettings();
    if (!frameConstantBuffer ||
        (currentFrameCamera->is2D && frameSettings.skipDrawCamera2D) ||
        (!currentFrameCamera->is2D && frameSettings.skipDrawCamera3D)) {
        InvalidateShadowAtlasUpdates(currentFrameCamera);
        return (const void *)(cmd + 1);
    }

    // 커맨드 리스트 풀에서 새로운 커맨드 리스트를 얻어온다.
    mainCommandList = frame->GetThreadData(0)->BeginCommandList(RHI::CommandQueueType::Graphics);

    // Shadow 패스 전에 카메라 CB 할당 성공을 확인한다.
    cameraConstantBuffer = frame->GetThreadData(0)->AllocConstant(sizeof(CameraConstants));
    if (!cameraConstantBuffer) {
        BE_WARNLOG("RenderBackend::ExecuteDrawCamera: failed to allocate camera constants\n");
        InvalidateShadowAtlasUpdates(currentFrameCamera);
        mainCommandList->CloseAndExecute();
        return (const void *)(cmd + 1);
    }

    const ShaderCSMData *csmData = nullptr;
    ShaderShadowAtlasData shadowAtlasData;
    if (!currentFrameCamera->is2D) {
        // Directional light 의 CSM depth 를 렌더링한다.
        csmData = DrawCSMPass();

        // Spot/Point light 의 shadow depth 를 shadow atlas 에 렌더링한다.
        DrawShadowAtlasPass(shadowAtlasData);
    } else {
        shadowAtlasData = {};
    }

    InitCameraShaderParams();

    BE1::Rect viewportRect = currentFrameCamera->outputRect;
    if (!currentFrameCamera->is2D) {
        viewportRect.Set(0, 0, currentFrameCamera->renderWidth, currentFrameCamera->renderHeight);
    }

    // Shadow 패스에서 사용한 viewport/scissor 를 메인 카메라 영역으로 설정한다.
    RHI::renderer->SetViewport(mainCommandList, viewportRect);
    RHI::renderer->SetScissorRect(mainCommandList, viewportRect);

    RHI::ClearFlag clearFlags = RHI::ClearFlag::None;
    BE1::Color4 clearColor = currentContext->baseClearColor;
    bool useExplicitClearColor = false;

    if (currentFrameCamera->clearMethod == RenderCamera::ClearMethod::Color) {
        clearFlags |= (RHI::ClearFlag::Color | RHI::ClearFlag::Depth);

        if (currentFrameCamera->clearColorMode == RenderCamera::ClearColorMode::Explicit) {
            clearColor = currentFrameCamera->clearColor;
            useExplicitClearColor = true;
        }
    } else if (currentFrameCamera->clearMethod == RenderCamera::ClearMethod::DepthOnly || currentFrameCamera->clearMethod == RenderCamera::ClearMethod::Sky) {
        clearFlags |= RHI::ClearFlag::Depth;
    }

    if (currentFrameCamera->is2D) {
        DrawCamera2D(clearFlags, clearColor);
    } else {
        DrawCamera3D(clearFlags, clearColor, useExplicitClearColor);
    }

    // 메인 카메라 CB 는 커맨드 리스트 제출 직전에 최종 값을 한 번만 기록한다.
    UploadCameraConstants(csmData, shadowAtlasData);

    mainCommandList->CloseAndExecute();

    return (const void *)(cmd + 1);
}

void RenderBackend::DrawCamera2D(RHI::ClearFlag clearFlags, const BE1::Color4 &clearColor) {
    PROFILER_CPU_SCOPED_EVENT("RenderBackend::DrawCamera2D");

    if (!useSwapChainOutput) {
        BE_WARNLOG("RenderBackend::DrawCamera2D: swap chain output is disabled\n");
        return;
    }

    // 백버퍼에 바로 그리지 않고, frameCompositionTexture 에 그린다.
    const RHI::RenderPassImage::LoadAction loadAction = BE1::HasFlag(clearFlags, RHI::ClearFlag::Color) ? RHI::RenderPassImage::LoadAction::Clear : RHI::RenderPassImage::LoadAction::Load;
    RHI::RenderPassImage outputImage = RHI::RenderPassImage::Color(
        currentContext->GetFrameCompositionTexture(), RHI::ViewID::PrimaryID, loadAction, RHI::RenderPassImage::StoreAction::Store,
        RHI::GPUResourceState::ShaderResource, RHI::GPUResourceState::ShaderResource).WithClearValue(RHI::ClearValue::Color(clearColor));
    RHI::renderer->BeginRenderPass(mainCommandList, &outputImage, 1);

    for (uint32_t passIndex = 0; passIndex < currentFrameCamera->numRenderPasses; ++passIndex) {
        const RenderPass *renderPass = &currentFrameCamera->renderPasses[passIndex];
        if (renderPass->type == RenderPassType::Gui) {
            DrawGuiPass(renderPass);
        }
    }

    RHI::renderer->EndRenderPass(mainCommandList);
}

bool RenderBackend::DispatchGenHiZ() {
    return renderSystem->GetHiZ().DispatchGenerate(mainCommandList, gpuTiming, currentFrameCamera->depthTexture, currentFrameCamera->projectionPolicy, currentFrameCamera->hiZ);
}

bool RenderBackend::DispatchHiZDebugPreview() {
    return renderSystem->GetHiZ().DispatchDebugPreview(mainCommandList, cameraConstantBuffer, gpuTiming, frame->GetRenderFrameSettings().hiZDebugPreviewMipLevel, currentFrameCamera->hiZ);
}

bool RenderBackend::DispatchGenSSRHiZ() {
    return renderSystem->GetSSRHiZ().Dispatch(*this);
}

bool RenderBackend::DispatchUpdateSSRSceneColorHistory() {
    return renderSystem->GetSSRSceneColorHistory().Dispatch(*this);
}

bool RenderBackend::DispatchSSR(bool transparent, bool accumulate, bool upsample) {
    if (!DispatchSSRTrace(transparent)) {
        return false;
    }

    if (!DispatchSSRRadianceResolve()) {
        return false;
    }

    if (accumulate && !DispatchSSRTemporal(transparent)) {
        return false;
    }

    if (upsample && !DispatchSSRUpsample(transparent)) {
        return false;
    }

    return true;
}

bool RenderBackend::DispatchScreenSpaceAO(bool depthNormalResolved) {
    const FrameScreenSpaceAO &ao = currentFrameCamera->ao;
    const RenderFrameSettings &frameSettings = frame->GetRenderFrameSettings();
    ScreenSpaceAO::DispatchParams params;
    if (!renderSystem->GetScreenSpaceAO().PrepareDispatchParams(frameSettings, params)) {
        return false;
    }

    // MSAA 가 켜져있다면, AO 에서 사용할 resolved depth/normal 텍스쳐를 준비한다.
    if (!depthNormalResolved && currentFrameCamera->depthTexture->GetSampleCount() > 1) {
        if (!DispatchMSAAResolveDepthNormal(ao.depthTexture, ao.normalRoughnessTexture)) {
            return false;
        }
    }

    renderSystem->GetScreenSpaceAO().Dispatch(*this, params);
    return true;
}

void RenderBackend::DrawCamera3D(RHI::ClearFlag clearFlags, const BE1::Color4 &clearColor, bool useExplicitClearColor) {
    PROFILER_CPU_SCOPED_EVENT("RenderBackend::DrawCamera3D");

    currentOceanSurfaceDraw = {};
    if (PrepareAtmosphere()) {
        cameraShaderFlags |= ShaderCameraFlag::SkyBackground;
    }

    bool hiZCullingPrepared = false;
    if (currentFrameCamera->hiZOcclusionCulling) {
        hiZCullingPrepared = PrepareHiZCulling();
    }

    const bool needPrepass = currentFrameCamera->NeedsPrepass();

    const RHI::RenderPassImage::LoadAction depthLoadAction = BE1::HasFlag(clearFlags, RHI::ClearFlag::Depth) ? RHI::RenderPassImage::LoadAction::Clear : RHI::RenderPassImage::LoadAction::Load;

    bool ssrHiZReady = false;
    bool aoReady = false;

    if (needPrepass) {
        DrawPrepass(depthLoadAction);

        if (currentFrameCamera->generateSSRHiZ) {
            // MSAA 가 켜져있다면 SSR hi-Z generation 은 depth/normal/roughness/velocity 텍스쳐를 resolve 까지 한다.
            ssrHiZReady = DispatchGenSSRHiZ();
        }

        if (currentFrameCamera->applyAO) {
            // AO 는 resolved depth/normal 을 사용한다.
            aoReady = DispatchScreenSpaceAO(ssrHiZReady);
        }
    }

    // Screen Space AO 기록에 성공한 경우에만 셰이딩에 적용한다.
    if (aoReady) {
        cameraShaderFlags |= ShaderCameraFlag::UseScreenSpaceAO;
    }

    const uint32_t ssrDebugMode = frame->GetRenderFrameSettings().ssrDebugMode;
    const bool needsSSRUpsample = ssrDebugMode == SSRDebugMode::Off || ssrDebugMode == SSRDebugMode::UpsampledReflection;

    SSRHistoryRenderState *ssrHistoryState = currentFrameCamera->ssrHistoryRenderState.get();
    const uint64_t viewSerial = currentFrameCamera->viewSerial;
    const bool sceneColorHistoryReady = ssrHistoryState && viewSerial > 1 && ssrHistoryState->sceneColorHistorySerial == viewSerial - 1;
    bool ssrReady = false;

    if (ssrHiZReady && sceneColorHistoryReady && currentFrameCamera->traceSSR) {
        ssrReady = DispatchSSR(false, currentFrameCamera->accumulateSSR, needsSSRUpsample);

        if (ssrReady && currentFrameCamera->accumulateSSR) {
            // 불투명 서피스에 대한 SSR 기록이 성공하면 serial 을 갱신한다.
            ssrHistoryState->opaqueTemporalReflectionSerial = viewSerial;
        }
    }

    // Opaque surface 와 Skybox 를 렌더링한다.
    const RHI::RenderPassImage::LoadAction sceneDepthLoadAction = needPrepass ? RHI::RenderPassImage::LoadAction::Load : depthLoadAction;
    DrawScenePass(clearFlags, clearColor, useExplicitClearColor, sceneDepthLoadAction);

    // refraction 을 사용할 수 있도록 현재의 scene color/depth 를 보존한다.
    CaptureSceneSnapshot();

    PrepareGpuOcean();

    // Opaque SSRHiZ 를 hit geometry 로 유지하고, 별도 receiver prepass 의 출발점으로 transparent SSR 을 추적한다.
    bool transparentSSRReady = false;
    if (ssrHiZReady && sceneColorHistoryReady && currentFrameCamera->traceTransparentSSR) {
        if (DrawTransparentSSRPrepass()) {
            transparentSSRReady = DispatchSSR(true, currentFrameCamera->accumulateTransparentSSR, needsSSRUpsample);

            if (transparentSSRReady && currentFrameCamera->accumulateTransparentSSR) {
                // 투명 서피스에 대한 SSR 기록이 성공하면 serial 을 갱신한다.
                ssrHistoryState->transparentTemporalReflectionSerial = viewSerial;
            }
        }
    }

    // 디버그 출력이 꺼져 있고 각 resolve 기록에 성공한 경우에만 해당 SSR 버퍼를 셰이딩에 사용한다.
    if (ssrDebugMode == SSRDebugMode::Off) {
        if (ssrReady) {
            cameraShaderFlags |= ShaderCameraFlag::UseSSR;
        }
        if (transparentSSRReady) {
            cameraShaderFlags |= ShaderCameraFlag::UseTransparentSSR;
        }
    }

    if (ssrHiZReady && ssrHistoryState && currentFrameCamera->updateSSRSceneColorHistory) {
        if (DispatchUpdateSSRSceneColorHistory()) {
            ssrHistoryState->sceneColorHistorySerial = viewSerial;
        }
    }

    // Ocean/Transparent 만 있는 카메라는 전체 화면 합성 없이도 AP 를 사용한다.
    const bool aerialPerspectiveReady = aerialPerspective.textureIndex != 0 || apRayMarchingParamsTableOffset != AerialPerspectiveInvalidOffset;
    const uint32_t aerialPerspectiveFlag = aerialPerspectiveReady ? ShaderCameraFlag::UseAerialPerspective : 0u;
    cameraShaderFlags |= aerialPerspectiveFlag;

    bool debugVFog = false;
    const FrameFog &fog = currentFrameCamera->fog;
    
    if (fog.compositePSO) {
        uint32_t fogFlags = fog.heightFogEnabled ? ShaderCameraFlag::UseHeightFog : 0u;

        // 프록셀 볼륨에 누적 산란광/발광과 투과율을 계산해 저장한다.
        if (fog.volumetric.enabled && renderSystem->GetVolumetricFog().Dispatch(*this, frame->GetShaderLocalFogVolumeBoundsTableBindlessIndex())) {
            fogFlags |= ShaderCameraFlag::UseVFog;
            debugVFog = fog.volumetric.vfogParams.debugMode != 0;
        }

        // 전체 화면 합성에서는 불투명 표면에만 AP 를 적용한다. 하늘 픽셀은 FogComposite 셰이더에서 제외한다.
        const uint32_t compositeFlags = fogFlags | (fog.apCompositeEnabled ? aerialPerspectiveFlag : 0u);
        if (compositeFlags != 0) {
            CompositeFog(compositeFlags);
            RecordDrawStats(1, 1, 0, 0);
        }

        if (!debugVFog) {
            cameraShaderFlags |= fogFlags;
        }
    }

    // Ocean, Transparent, Debug primitive 를 렌더링한다.
    const bool depthOrVelocityWritten = DrawPostOpaquePass();

    const bool useMSAA = currentFrameCamera->colorTexture->GetSampleCount() > 1;

    // SSRHiZ 가 resolve 한 뒤 메인 depth/velocity 에 쓰기가 없으면 TAA 에서 같은 결과를 재사용한다.
    // SSRHiZ 를 생성하지 못했거나 후속 쓰기가 있으면 shading 이 끝난 뒤 TAA 전에 다시 resolve 한다.
    bool velocityReady = true;
    if (useMSAA && currentFrameCamera->taaResolve && (!ssrHiZReady || depthOrVelocityWritten)) {
        velocityReady = DispatchMSAAResolveVelocity();
    }

    if (hiZCullingPrepared) {
        FinishHiZCulling();
    }

    if (currentFrameCamera->generateHiZ && !frame->GetRenderFrameSettings().hiZOcclusionCullingFreeze) {
        DispatchGenHiZ();
    }

    if (currentFrameCamera->hiZDebugPreview) {
        DispatchHiZDebugPreview();
    }

    const RenderFrameSettings &frameSettings = frame->GetRenderFrameSettings();
    const RHI::Texture *outputOverrideTexture = nullptr;

    const bool debugGTAO = currentFrameCamera->ao.mode == RenderAOMode::GTAO && frameSettings.gtaoDebug != 0;

    if (debugGTAO && aoReady) {
        if (frameSettings.gtaoDebug > 1) {
            renderSystem->GetScreenSpaceAO().DispatchDebugPreview(*this);
        }
        outputOverrideTexture = currentFrameCamera->ao.textureSet.outputTexture;
    } else if (debugVFog) {
        outputOverrideTexture = useMSAA ? currentFrameCamera->resolvedColorTexture : currentFrameCamera->colorTexture;
    } else if (frameSettings.shadowDebugMode == ShaderShadowDebugMode::Visibility) {
        outputOverrideTexture = useMSAA ? currentFrameCamera->resolvedColorTexture : currentFrameCamera->colorTexture;
    } else if (currentFrameCamera->useSSR && frameSettings.ssrDebugMode != SSRDebugMode::Off) {
        const bool debugTransparentSSR = frameSettings.ssrTransparent && frameSettings.ssrDebugTransparent;
        const bool debugSSRReady = debugTransparentSSR ? transparentSSRReady : ssrReady;
        if (debugSSRReady) {
            if (frameSettings.ssrDebugMode != SSRDebugMode::UpsampledReflection) {
                outputOverrideTexture = currentFrameCamera->ssrResolveReflectionTexture;
            } else if (debugTransparentSSR) {
                outputOverrideTexture = currentFrameCamera->transparentSSRUpsampledReflectionTexture;
            } else {
                outputOverrideTexture = currentFrameCamera->ssrUpsampledReflectionTexture;
            }
        }
    }

    PostProcessAndBlitToOutput(velocityReady, outputOverrideTexture);
}

void RenderBackend::PrepareAerialPerspective() {
    const FrameAtmosphereSky &frameSky = currentFrameCamera->atmosphereSky;

    // AP 레이마칭 경로에서는 필요한 셰이더 파라미터를 준비한다.
    if (frameSky.apPath == AerialPerspectivePath::RayMarching) {
        apRayMarchingParamsTableOffset = frame->UploadAPRayMarchingParams(*currentFrameCamera);

        const float distanceToAtmosphere = BE1::KmToUnit(frameSky.viewRadius - frameSky.atmosphereParams.topRadius);
        aerialPerspective.startDistance = BE1::Max(frameSky.apStartDistance, distanceToAtmosphere);
        return;
    }

    AtmosphereAerialPerspectiveLUT *apLUT = frameSky.aerialPerspectiveLUT.get();
    if (!apLUT) {
        return;
    }

    const AtmosphereAerialPerspectiveLUT::LUTSettings &settings = frame->GetRenderFrameSettings().atmosphereLUTSettings.aerialPerspective;
    if (!apLUT->SetSettings(settings, BE1::UnitToKm(frameSky.apStartDistance))) {
        apLUT->Invalidate();
        return;
    }

    if (renderSystem->GetAtmosphereAerialPerspectiveLUTGenerator().Generate(*this, *currentFrameCamera, *apLUT)) {
        const AerialPerspectiveLUTParams &lut = apLUT->GetShaderParams()->lut;
        aerialPerspective.textureIndex = apLUT->GetTexture()->GetBindlessIndex(RHI::ViewType::SRV);
        aerialPerspective.sliceCount = lut.sliceCount;
        aerialPerspective.sliceDistanceScaleRcp = 1.0f / BE1::KmToUnit(lut.sliceDistanceScale);
        aerialPerspective.startDistance = frameSky.apStartDistance;
    }
}

bool RenderBackend::PrepareAtmosphere() {
    PROFILER_CPU_SCOPED_EVENT("RenderBackend::PrepareAtmosphere");

    currentAtmosphereSkyDraw = {};

    const FrameAtmosphereSky &frameSky = currentFrameCamera->atmosphereSky;
    AtmosphereTransmittanceLUT *transmittanceLUT = frameSky.transmittanceLUT.get();
    if (!transmittanceLUT) {
        return false;
    }

    // transmittance LUT 를 생성하기 위한 설정을 한다.
    const AtmosphereLUTSettings &lutSettings = frame->GetRenderFrameSettings().atmosphereLUTSettings;
    if (!transmittanceLUT->SetSettings(lutSettings.transmittance)) {
        return false;
    }

    // transmittance LUT 를 생성한다.
    if (!renderSystem->GetAtmosphereTransmittanceLUTGenerator().Generate(*this, frameSky, *transmittanceLUT)) {
        return false;
    }

    // 하늘을 그리지 않아도 directional light 에는 대기 투과율을 적용할 수 있다.
    if (frameSky.applyToDirectionalLight) {
        lightTransmittance.planetCenter = float3(frameSky.planetCenter);
        lightTransmittance.kmPerUnit = BE1::UnitToKm(1.0f);
        lightTransmittance.groundRadius = frameSky.atmosphereParams.groundRadius;
        lightTransmittance.topRadius = frameSky.atmosphereParams.topRadius;
        lightTransmittance.topHorizonDistance = frameSky.atmosphereParams.topHorizonDistance;
        lightTransmittance.transmittanceLutTextureIndex = transmittanceLUT->GetTexture()->GetBindlessIndex(RHI::ViewType::SRV);
        lightTransmittance.transmittanceLutSizeRcp = transmittanceLUT->GetLUTParams().sizeRcp;
    }

    AtmosphereMultipleScatteringLUT *msLUT = frameSky.multipleScatteringLUT.get();
    if (msLUT) {
        // multiple scattering LUT 를 생성하기 위한 설정을 한다.
        if (!msLUT->SetSettings(lutSettings.multipleScattering)) {
            return false;
        }

        // multiple scattering LUT 를 생성한다.
        if (!renderSystem->GetAtmosphereMultipleScatteringLUTGenerator().Generate(*this, frameSky, *msLUT)) {
            return false;
        }
    }

    if (frameSky.apPath != AerialPerspectivePath::None) {
        PrepareAerialPerspective();
    }

    // 하늘을 그리지 않아도 AP 가 필요할 수 있다. 반환값은 하늘 배경의 준비 여부만 나타낸다.
    if (!frameSky.pso) {
        return false;
    }

    for (uint32_t lightIndex = 0; lightIndex < AtmosphereMaxLights; ++lightIndex) {
        const FrameAtmosphereLight &light = frameSky.atmosphereLights[lightIndex];
        if (!light.skyViewLUT) {
            continue;
        }

        // sky view LUT 를 생성하기 위한 설정을 한다.
        if (!light.skyViewLUT->SetSettings(lutSettings.skyView) || !light.skyViewLUT->SetView(frameSky.viewRadius, light.zenithCosine)) {
            return false;
        }

        // sky view LUT 를 생성한다.
        if (!renderSystem->GetAtmosphereSkyViewLUTGenerator().Generate(*this, frameSky, lightIndex == AtmosphereLightIndex::Sun ? msLUT : nullptr, *light.skyViewLUT)) {
            return false;
        }
    }

    // transmittance LUT 와 sky view LUT 를 사용해 대기 스카이 렌더링을 준비한다.
    return renderSystem->GetAtmosphereSkyRenderer().Prepare(GetFrameThreadData(), frameSky, *transmittanceLUT, currentAtmosphereSkyDraw);
}

const ShaderCSMData *RenderBackend::DrawCSMPass() {
    PROFILER_CPU_SCOPED_EVENT("RenderBackend::DrawCSMPass");

    FrameCascadedShadow *cascadedShadow = currentFrameCamera->frameCascadedShadow;
    if (!cascadedShadow) {
        return nullptr;
    }
    assert(cascadedShadow->depthTexture);

    RHI::ConstantBuffer *shadowViewConstantBuffers[RenderFrameSettings::CSMCascadeMaxCount] = {};
    for (uint32_t cascadeIndex = 0; cascadeIndex < cascadedShadow->cascadeCount; cascadeIndex++) {
        const CSMCascade &cascade = cascadedShadow->cascades[cascadeIndex];
        assert(cascade.depthDSV.IsValid());

        if (cascade.renderPass.numDrawSurfs == 0) {
            continue;
        }

        RHI::ConstantBuffer *shadowViewConstantBuffer = frame->GetThreadData(0)->AllocConstant(sizeof(ShadowViewConstants));
        if (!shadowViewConstantBuffer) {
            BE_WARNLOG("RenderBackend::DrawCSMPass: failed to allocate cascade constants\n");
            return nullptr;
        }

        // 모든 상수를 resource transition 전에 준비하여 cascade 중간 실패를 방지한다.
        ShadowViewConstants *constants = reinterpret_cast<ShadowViewConstants *>(shadowViewConstantBuffer->mappedPtr);
        BE1::simdProcessor->Memcpy(&constants->viewProjMatrix, &cascade.viewProjMatrix, sizeof(constants->viewProjMatrix));

        shadowViewConstantBuffers[cascadeIndex] = shadowViewConstantBuffer;
    }

    const BE1::Rect shadowRect(0, 0, cascadedShadow->depthTexture->GetWidth(), cascadedShadow->depthTexture->GetHeight());
    RHI::renderer->SetViewport(mainCommandList, shadowRect);
    RHI::renderer->SetScissorRect(mainCommandList, shadowRect);

    // Texture2DArray 전체를 한 번만 DepthWrite 로 전환하여 cascade 사이의 SRV 왕복 barrier 를 없앤다.
    RHI::renderer->Barrier(mainCommandList, RHI::Renderer::MakeTextureBarrier(cascadedShadow->depthTexture, RHI::GPUResourceState::ShaderResource, RHI::GPUResourceState::DepthWrite));

    for (uint32_t cascadeIndex = 0; cascadeIndex < cascadedShadow->cascadeCount; cascadeIndex++) {
        const CSMCascade &cascade = cascadedShadow->cascades[cascadeIndex];

        // Caster 가 없어도 active slice 를 reverse-Z 의 far depth 0 으로 지워 이전 카메라/프레임의 그림자를 제거한다.
        RHI::RenderPassImage depthImage = RHI::RenderPassImage::DepthStencil(cascadedShadow->depthTexture, cascade.depthDSV,
            RHI::RenderPassImage::LoadAction::Clear, RHI::RenderPassImage::StoreAction::Store,
            RHI::GPUResourceState::DepthWrite, RHI::GPUResourceState::DepthWrite, RHI::GPUResourceState::DepthWrite)
        .WithClearValue(RHI::ClearValue::DepthStencil(0.0f, 0));
        RHI::renderer->BeginRenderPass(mainCommandList, &depthImage, 1);

        DrawGenericPass(&cascade.renderPass, shadowViewConstantBuffers[cascadeIndex]);

        RHI::renderer->EndRenderPass(mainCommandList);
    }

    RHI::renderer->Barrier(mainCommandList, RHI::Renderer::MakeTextureBarrier(cascadedShadow->depthTexture, RHI::GPUResourceState::DepthWrite, RHI::GPUResourceState::ShaderResource));

    // Depth 기록 후 CPU 측 데이터를 활성화하고, 카메라 CB 업로드에서 한 번만 복사한다.
    cascadedShadow->shaderData.cascadeCount = cascadedShadow->cascadeCount;
    return &cascadedShadow->shaderData;
}

void RenderBackend::DrawShadowAtlasPass(ShaderShadowAtlasData &outData) {
    PROFILER_CPU_SCOPED_EVENT("RenderBackend::DrawShadowAtlasPass");

    FrameShadowAtlas *shadowAtlas = currentFrameCamera->frameShadowAtlas;
    if (!shadowAtlas) {
        outData = {};
        return;
    }

    if (shadowAtlas->numShadowViews == 0) {
        outData = {};
        return;
    }

    assert(shadowAtlas->shadowTexture);
    assert(shadowAtlas->shadowDSV.IsValid());

    bool hasUpdates = false;
    bool allShadowsValid = true;

    // 갱신 대상은 depth 기록이 성공할 때까지 무효로 둔다. 유지 대상은 앞선 프레임의 최종 기록 결과를 다시 확인한다.
    for (uint32_t shadowIndex = 0; shadowIndex < shadowAtlas->numShadows; ++shadowIndex) {
        FrameLocalShadow &shadow = shadowAtlas->shadows[shadowIndex];

        if (shadow.updateDepth) {
            shadow.hasValidDepth = false;
            hasUpdates = true;
        } else {
            shadow.hasValidDepth = shadow.renderState->HasValidDepth();
            if (!shadow.hasValidDepth) {
                allShadowsValid = false;
            }
        }
    }

    RHI::FrameThreadData *frameThreadData = frame->GetThreadData(0);

    if (hasUpdates) {
        GpuTiming::ScopedTimer gpuScope(gpuTiming, mainCommandList, GpuTiming::Tag::ShadowAtlas);

        // atlas 영역 clear 는 render pass 밖에서 DepthWrite 상태로 수행한다.
        RHI::renderer->Barrier(mainCommandList, RHI::Renderer::MakeTextureBarrier(shadowAtlas->shadowTexture, RHI::GPUResourceState::ShaderResource, RHI::GPUResourceState::DepthWrite));

        ClearShadowAtlasTiles(*shadowAtlas);

        // 부분 clear 결과와 유지 영역을 보존하며, 갱신할 view 를 같은 pass 에서 그려 타일 사이의 SRV/DSV 전환을 생략한다.
        RHI::RenderPassImage depthImage = RHI::RenderPassImage::DepthStencil(shadowAtlas->shadowTexture, shadowAtlas->shadowDSV,
            RHI::RenderPassImage::LoadAction::Load, RHI::RenderPassImage::StoreAction::Store,
            RHI::GPUResourceState::DepthWrite, RHI::GPUResourceState::DepthWrite, RHI::GPUResourceState::ShaderResource);
        RHI::renderer->BeginRenderPass(mainCommandList, &depthImage, 1);

        // 갱신 대상만 렌더링하고, 하나라도 실패하면 이번 카메라의 atlas 샘플링을 비활성화한다.
        if (!DrawShadowAtlasViews(*shadowAtlas, frameThreadData)) {
            allShadowsValid = false;
        }

        RHI::renderer->EndRenderPass(mainCommandList);
    }

    if (allShadowsValid) {
        // depth 기록/재사용이 성공한 뒤 프레임 시작에 업로드한 이 카메라의 구간을 활성화한다.
        // 갱신이 없는 프레임도 유지 중인 모든 그림자를 조명에서 사용한다.
        outData = {};
        outData.textureIndex = shadowAtlas->shadowTexture->GetBindlessIndex(RHI::ViewType::SRV, shadowAtlas->shadowSRV);
        outData.shadowTableOffset = shadowAtlas->firstFrameLocalShadow;
        outData.shadowViewTableOffset = shadowAtlas->firstFrameLocalShadowView;
        outData.numShadows = shadowAtlas->numShadows;
        const float invAtlasSize = 1.0f / shadowAtlas->size;
        outData.texelSize = float2(invAtlasSize, invAtlasSize);
        outData.numShadowViews = shadowAtlas->numShadowViews;
    } else {
        outData = {};
    }

    // 이번에 갱신한 shadow 의 depth 기록 결과만 공유 저장소에 반영한다.
    for (uint32_t shadowIndex = 0; shadowIndex < shadowAtlas->numShadows; ++shadowIndex) {
        const FrameLocalShadow &shadow = shadowAtlas->shadows[shadowIndex];
        if (shadow.updateDepth) {
            shadow.renderState->SetDepthValid(shadow.hasValidDepth);
        }
    }
}

void RenderBackend::ClearShadowAtlasTiles(const FrameShadowAtlas &shadowAtlas) {
    // 갱신할 타일만 지운다. shadow caster 가 없어도 타일 전체를 reverse-Z 의 far depth 0 으로 지운다.
    constexpr uint32_t rectBatchSize = 1024;
    BE1::Rect clearRects[rectBatchSize];

    for (uint32_t firstView = 0; firstView < shadowAtlas.numShadowViews;) {
        const uint32_t viewCount = BE1::Min(shadowAtlas.numShadowViews - firstView, rectBatchSize);
        uint32_t numClearRects = 0;

        for (uint32_t i = 0; i < viewCount; ++i) {
            const FrameLocalShadowView &view = shadowAtlas.shadowViews[firstView + i];

            if (shadowAtlas.shadows[view.shadowIndex].updateDepth) {
                const BE1::Rect &tileRect = view.tileRect;
                assert(tileRect.x >= 0 && tileRect.y >= 0 && tileRect.w > 0 && tileRect.h > 0);
                assert(tileRect.X2() <= shadowAtlas.size && tileRect.Y2() <= shadowAtlas.size);
                clearRects[numClearRects++] = tileRect;
            }
        }

        if (numClearRects > 0) {
            numClearRects = BE1::Rect::MergeAdjacentRects(clearRects, numClearRects);
            RHI::renderer->ClearDepthStencilRects(mainCommandList, shadowAtlas.shadowTexture, shadowAtlas.shadowDSV, RHI::ClearFlag::Depth, 0.0f, 0, clearRects, numClearRects);
        }

        firstView += viewCount;
    }
}

bool RenderBackend::DrawShadowAtlasViews(FrameShadowAtlas &shadowAtlas, RHI::FrameThreadData *frameThreadData) {
    for (uint32_t shadowIndex = 0; shadowIndex < shadowAtlas.numShadows; ++shadowIndex) {
        FrameLocalShadow &shadow = shadowAtlas.shadows[shadowIndex];
        if (!shadow.updateDepth) {
            continue;
        }

        assert(shadow.firstShadowView < shadowAtlas.numShadowViews);
        assert(shadow.numShadowViews <= shadowAtlas.numShadowViews - shadow.firstShadowView);

        for (uint32_t viewIndex = 0; viewIndex < shadow.numShadowViews; ++viewIndex) {
            const FrameLocalShadowView &shadowView = shadowAtlas.shadowViews[shadow.firstShadowView + viewIndex];
            if (shadowView.renderPass.numDrawSurfs == 0) {
                continue;
            }

            RHI::ConstantBuffer *shadowViewConstantBuffer = frameThreadData->AllocConstant(sizeof(ShadowViewConstants));
            if (!shadowViewConstantBuffer) {
                BE_WARNLOG("RenderBackend::DrawShadowAtlasViews: failed to allocate view constants\n");
                return false;
            }

            ShadowViewConstants *constants = reinterpret_cast<ShadowViewConstants *>(shadowViewConstantBuffer->mappedPtr);
            BE1::simdProcessor->Memcpy(&constants->viewProjMatrix, &shadowView.viewProjMatrix, sizeof(constants->viewProjMatrix));

            const BE1::Rect &tileRect = shadowView.tileRect;
            RHI::renderer->SetViewport(mainCommandList, tileRect);
            RHI::renderer->SetScissorRect(mainCommandList, tileRect);

            if (!DrawLocalShadowPass(&shadowView.renderPass, shadowViewConstantBuffer)) {
                return false;
            }

            if (frame->IsStatEnabled()) {
                statShadowAtlasRenderedViewCount++;
            }
        }

        // 모든 view 의 depth 기록이 성공했으므로 이번 프레임의 depth 를 사용할 수 있다.
        // shadow caster 가 없는 타일도 far depth 로 clear 되었으므로 유효하다.
        shadow.hasValidDepth = true;
    }

    return true;
}

bool RenderBackend::DrawLocalShadowPass(const RenderPass *renderPass, const RHI::ConstantBuffer *viewConstantBuffer) {
    PROFILER_CPU_SCOPED_EVENT("RenderBackend::DrawLocalShadowPass");

    const uint32_t numDrawSurfs = renderPass->numDrawSurfs;
    if (numDrawSurfs == 0) {
        return true;
    }

    // 공용 draw 경로가 생략할 수 있는 PSO/instance 할당을 먼저 확인하여 불완전한 atlas 의 활성화를 방지한다.
    // 준비한 instance table 은 그대로 전달하므로 공용 draw 경로에서 다시 할당/업로드하지 않는다.
    localShadowDrawBatches.SetCount(0, false);
    RHI::Buffer *instanceToShaderSurfaceTable = nullptr;
    uint32_t instanceTableAllocCount = 0;
    uint32_t instanceTableUploadBytes = 0;
    bool drawsReady = true;

    for (uint32_t drawSurfIndex = 0; drawSurfIndex < numDrawSurfs;) {
        if (!renderPass->drawSurfs[drawSurfIndex]->pso) {
            drawsReady = false;
            break;
        }

        const uint32_t batchEnd = FindSurfaceInstanceBatchEnd(renderPass->drawSurfs, numDrawSurfs, drawSurfIndex);
        SurfaceInstanceBatch &batch = localShadowDrawBatches.Alloc();
        if (!PrepareSurfaceInstanceBatch(frame->GetThreadData(0), renderPass->drawSurfs, numDrawSurfs, drawSurfIndex, batchEnd - drawSurfIndex, instanceToShaderSurfaceTable, batch, instanceTableAllocCount, instanceTableUploadBytes)) {
            drawsReady = false;
            break;
        }
        drawSurfIndex = batchEnd;
    }

    RecordDrawStats(0, 0, instanceTableAllocCount, instanceTableUploadBytes);

    if (!drawsReady) {
        return false;
    }

    DrawGenericSurfaces(renderPass->drawSurfs, numDrawSurfs, viewConstantBuffer, localShadowDrawBatches.Ptr(), localShadowDrawBatches.Count());
    return true;
}

void RenderBackend::DrawPrepass(RHI::RenderPassImage::LoadAction depthLoadAction) {
    PROFILER_CPU_SCOPED_EVENT("RenderBackend::DrawPrepass");

    RHI::RenderPassImage renderPassImages[3];
    uint32_t renderPassImageCount = 0;

    renderPassImages[renderPassImageCount++] = RHI::RenderPassImage::DepthStencil(
        currentFrameCamera->depthTexture, RHI::ViewID::PrimaryID, depthLoadAction, RHI::RenderPassImage::StoreAction::Store,
        RHI::GPUResourceState::ShaderResource, RHI::GPUResourceState::DepthWrite, RHI::GPUResourceState::ShaderResource).WithClearValue(RHI::ClearValue::DepthStencil(currentFrameCamera->projectionPolicy.GetDepthClearValue(), 0));

    if (currentFrameCamera->needNormalOutput || currentFrameCamera->needRoughnessOutput) {
        renderPassImages[renderPassImageCount++] = RHI::RenderPassImage::Color(
            currentFrameCamera->normalRoughnessTexture, RHI::ViewID::PrimaryID, RHI::RenderPassImage::LoadAction::Clear, RHI::RenderPassImage::StoreAction::Store,
            RHI::GPUResourceState::ShaderResource, RHI::GPUResourceState::ShaderResource).WithClearValue(RHI::ClearValue::Color(0.5f, 0.5f, 1.0f, 0.0f));
    }

    if (currentFrameCamera->needVelocityOutput) {
        renderPassImages[renderPassImageCount++] = RHI::RenderPassImage::Color(
            currentFrameCamera->velocityTexture, RHI::ViewID::PrimaryID, RHI::RenderPassImage::LoadAction::Clear, RHI::RenderPassImage::StoreAction::Store,
            RHI::GPUResourceState::ShaderResource, RHI::GPUResourceState::ShaderResource).WithClearValue(RHI::ClearValue::Color(0.0f, 0.0f, 0.0f, 0.0f));
    }

    RHI::renderer->BeginRenderPass(mainCommandList, renderPassImages, renderPassImageCount);

    for (uint32_t passIndex = 0; passIndex < currentFrameCamera->numRenderPasses; ++passIndex) {
        const RenderPass *renderPass = &currentFrameCamera->renderPasses[passIndex];
        if (renderPass->type == RenderPassType::Prepass) {
            DrawGenericPass(renderPass, cameraConstantBuffer);
        }
    }

    RHI::renderer->EndRenderPass(mainCommandList);
}

struct RenderPassImagesDesc {
    RHI::RenderPassImage::LoadAction        colorLoadAction;
    RHI::RenderPassImage::LoadAction        depthLoadAction;
    RHI::GPUResourceState                   renderTargetBeforeState;
    RHI::GPUResourceState                   renderTargetAfterState;
    RHI::GPUResourceState                   depthBeforeState;
    RHI::GPUResourceState                   depthAfterState;
    const RHI::Texture *                    colorResolveTexture;
    const RHI::Texture *                    depthResolveTexture;
    RHI::RenderPassImage::DepthResolveMode  depthResolveMode;
    bool                                    outputVelocity;
};

// Camera3D render pass 에서 사용할 color, velocity, TAA reactive mask, depth attachment 를 구성한다.
// 각 attachment 의 종료 상태를 다음 pass 의 시작 상태와 연결해 불필요한 resource transition 을 피하고,
// 지정된 resolve texture 로 MSAA color/depth/mask 를 resolve 한다.
static uint32_t BuildCamera3DRenderPassImages(const FrameCamera *frameCamera, const RenderPassImagesDesc &desc, const RHI::ClearValue *clearColorValue, RHI::RenderPassImage renderPassImages[7]) {
    uint32_t renderPassImageCount = 0;

    const bool useMSAA = frameCamera->colorTexture->GetSampleCount() > 1;

    // color
    RHI::RenderPassImage colorImage = RHI::RenderPassImage::Color(
        frameCamera->colorTexture, RHI::ViewID::PrimaryID, desc.colorLoadAction, RHI::RenderPassImage::StoreAction::Store,
        desc.renderTargetBeforeState, desc.renderTargetAfterState);
    if (clearColorValue && desc.colorLoadAction == RHI::RenderPassImage::LoadAction::Clear) {
        colorImage = colorImage.WithClearValue(*clearColorValue);
    }
    renderPassImages[renderPassImageCount++] = colorImage;

    // velocity
    if (desc.outputVelocity) {
        // Prepass 의 velocity 를 보존하고 Ocean 등 후속 패스의 출력만 덧쓴다.
        renderPassImages[renderPassImageCount++] = RHI::RenderPassImage::Color(
            frameCamera->velocityTexture, RHI::ViewID::PrimaryID, RHI::RenderPassImage::LoadAction::Load, RHI::RenderPassImage::StoreAction::Store,
            RHI::GPUResourceState::ShaderResource, desc.renderTargetAfterState);

        // Ocean 이 없는 프레임에도 0 으로 초기화하여 이전 굴절 mask 가 남지 않게 한다.
        renderPassImages[renderPassImageCount++] = RHI::RenderPassImage::Color(
            frameCamera->taaReactiveMaskTexture, RHI::ViewID::PrimaryID, RHI::RenderPassImage::LoadAction::Clear, RHI::RenderPassImage::StoreAction::Store,
            RHI::GPUResourceState::ShaderResource, desc.renderTargetAfterState).WithClearValue(RHI::ClearValue::Color(0.0f, 0.0f, 0.0f, 0.0f));
    }

    // depth
    // A reused texture can retain the optimized clear value of a different projection policy.
    renderPassImages[renderPassImageCount++] = RHI::RenderPassImage::DepthStencil(
        frameCamera->depthTexture, RHI::ViewID::PrimaryID, desc.depthLoadAction, RHI::RenderPassImage::StoreAction::Store,
        desc.depthBeforeState, RHI::GPUResourceState::DepthWrite, desc.depthAfterState).WithClearValue(RHI::ClearValue::DepthStencil(frameCamera->projectionPolicy.GetDepthClearValue(), 0));

    // MSAA resolve
    if (useMSAA) {
        if (desc.colorResolveTexture) {
            renderPassImages[renderPassImageCount++] = RHI::RenderPassImage::ResolveColor(desc.colorResolveTexture, RHI::ViewID::PrimaryID, 0);
        }

        if (desc.depthResolveTexture) {
            renderPassImages[renderPassImageCount++] = RHI::RenderPassImage::ResolveDepth(desc.depthResolveTexture, RHI::ViewID::PrimaryID, desc.depthResolveMode);
        }

        if (desc.outputVelocity) {
            renderPassImages[renderPassImageCount++] = RHI::RenderPassImage::ResolveColor(frameCamera->resolvedTAAReactiveMaskTexture, RHI::ViewID::PrimaryID, 2);
        }
    }

    return renderPassImageCount;
}

void RenderBackend::DrawScenePass(RHI::ClearFlag clearFlags, const BE1::Color4 &clearColor, bool useExplicitClearColor, RHI::RenderPassImage::LoadAction depthLoadAction) {
    PROFILER_CPU_SCOPED_EVENT("RenderBackend::DrawScenePass");

    RHI::RenderPassImage::LoadAction colorLoadAction = BE1::HasFlag(clearFlags, RHI::ClearFlag::Color) ? RHI::RenderPassImage::LoadAction::Clear : RHI::RenderPassImage::LoadAction::Load;
    const RenderPass *skyboxPass = FindRenderPass(currentFrameCamera, RenderPassType::Skybox);

    if (currentFrameCamera->clearMethod == RenderCamera::ClearMethod::Sky) {
        // 하늘을 그릴 수 없는 프레임에는 새 타깃이나 이전 프레임의 색을 읽지 않도록 기본색으로 지운다.
        const bool drawsSky = currentAtmosphereSkyDraw.pso || (skyboxPass && skyboxPass->numDrawSurfs > 0);
        colorLoadAction = drawsSky ? RHI::RenderPassImage::LoadAction::DontCare : RHI::RenderPassImage::LoadAction::Clear;
    }

    const bool captureSceneSnapshot = currentFrameCamera->oceanSurfacePSO && currentFrameCamera->snapshotColorTexture && currentFrameCamera->snapshotDepthTexture;
    const RHI::Texture *opaqueColorResolveTexture = captureSceneSnapshot ? currentFrameCamera->snapshotColorTexture : (currentFrameCamera->updateSSRSceneColorHistory ? currentFrameCamera->resolvedColorTexture : nullptr);
    const RHI::ClearValue clearColorValue = RHI::ClearValue::Color(clearColor);
    const RenderPassImagesDesc passDesc = {
        colorLoadAction,
        depthLoadAction,
        RHI::GPUResourceState::ShaderResource,
        RHI::GPUResourceState::RenderTarget,
        RHI::GPUResourceState::ShaderResource,
        RHI::GPUResourceState::DepthWrite,
        opaqueColorResolveTexture,
        captureSceneSnapshot ? currentFrameCamera->snapshotDepthTexture : nullptr,
        currentFrameCamera->projectionPolicy.reverseZ ? RHI::RenderPassImage::DepthResolveMode::Max : RHI::RenderPassImage::DepthResolveMode::Min,
        false
    };
    RHI::RenderPassImage renderPassImages[7];
    const uint32_t renderPassImageCount = BuildCamera3DRenderPassImages(currentFrameCamera, passDesc, useExplicitClearColor ? &clearColorValue : nullptr, renderPassImages);

    RHI::renderer->BeginRenderPass(mainCommandList, renderPassImages, renderPassImageCount);

    if (const RenderPass *opaquePass = FindRenderPass(currentFrameCamera, RenderPassType::Opaque)) {
        DrawGenericPass(opaquePass, cameraConstantBuffer);
    }

    if (skyboxPass) {
        DrawSkyPass(skyboxPass);
    }

    if (currentAtmosphereSkyDraw.pso) {
        GpuTiming::ScopedTimer gpuScope(gpuTiming, mainCommandList, GpuTiming::Tag::SkyPass);

        renderSystem->GetAtmosphereSkyRenderer().Draw(mainCommandList, cameraConstantBuffer, currentAtmosphereSkyDraw);

        RecordDrawStats(1, 1, 0, 0);
    }

    RHI::renderer->EndRenderPass(mainCommandList);
}

void RenderBackend::CaptureSceneSnapshot() {
    RHI::Texture *snapshotColorTexture = currentFrameCamera->snapshotColorTexture;
    RHI::Texture *snapshotDepthTexture = currentFrameCamera->snapshotDepthTexture;

    if (!currentFrameCamera->oceanSurfacePSO || !snapshotColorTexture || !snapshotDepthTexture || currentFrameCamera->colorTexture->GetSampleCount() > 1) {
        return;
    }

    RHI::Texture *sourceColorTexture = currentFrameCamera->colorTexture;
    RHI::Texture *sourceDepthTexture = currentFrameCamera->depthTexture;
    assert(sourceColorTexture->GetSampleCount() == 1 && sourceDepthTexture->GetSampleCount() == 1);
    assert(sourceColorTexture->GetWidth() == sourceDepthTexture->GetWidth() && sourceColorTexture->GetHeight() == sourceDepthTexture->GetHeight());

    const bool downsampleSnapshot = snapshotColorTexture->GetWidth() != sourceColorTexture->GetWidth() || snapshotColorTexture->GetHeight() != sourceColorTexture->GetHeight();
    if (downsampleSnapshot) {
        assert(snapshotColorTexture->GetWidth() <= sourceColorTexture->GetWidth() && snapshotColorTexture->GetHeight() <= sourceColorTexture->GetHeight());
        assert(snapshotDepthTexture->GetWidth() == snapshotColorTexture->GetWidth() && snapshotDepthTexture->GetHeight() == snapshotColorTexture->GetHeight());
    } else {
        assert(snapshotDepthTexture->GetWidth() == sourceDepthTexture->GetWidth() && snapshotDepthTexture->GetHeight() == sourceDepthTexture->GetHeight());
    }

    if (downsampleSnapshot) {
        if (!currentFrameCamera->sceneSnapshotDownsamplePSO ||
            !snapshotColorTexture->HasValidView(RHI::ViewType::RTV) ||
            !snapshotDepthTexture->HasValidView(RHI::ViewType::RTV)) {
            return;
        }
    }

    GpuTiming::ScopedTimer gpuScope(gpuTiming, mainCommandList, GpuTiming::Tag::SceneSnapshot);

    RHI::GPUBarrier captureBarriers[4];
    uint32_t captureBarrierCount = 0;
    captureBarriers[captureBarrierCount++] = RHI::Renderer::MakeTextureBarrier(sourceColorTexture, RHI::GPUResourceState::RenderTarget, downsampleSnapshot ? RHI::GPUResourceState::ShaderResource : RHI::GPUResourceState::CopySrc);
    captureBarriers[captureBarrierCount++] = RHI::Renderer::MakeTextureBarrier(sourceDepthTexture, RHI::GPUResourceState::DepthWrite, downsampleSnapshot ? RHI::GPUResourceState::ShaderResource : RHI::GPUResourceState::CopySrc);
    if (!downsampleSnapshot) {
        captureBarriers[captureBarrierCount++] = RHI::Renderer::MakeTextureBarrier(snapshotColorTexture, RHI::GPUResourceState::ShaderResource, RHI::GPUResourceState::CopyDst);
        captureBarriers[captureBarrierCount++] = RHI::Renderer::MakeTextureBarrier(snapshotDepthTexture, RHI::GPUResourceState::ShaderResource, RHI::GPUResourceState::CopyDst);
    }
    RHI::renderer->Barrier(mainCommandList, captureBarriers, captureBarrierCount);

    if (downsampleSnapshot) {
        const BE1::Rect snapshotRect(0, 0, snapshotColorTexture->GetWidth(), snapshotColorTexture->GetHeight());
        RHI::RenderPassImage snapshotImages[] = {
            RHI::RenderPassImage::Color(snapshotColorTexture, RHI::ViewID::PrimaryID,
                RHI::RenderPassImage::LoadAction::DontCare, RHI::RenderPassImage::StoreAction::Store, RHI::GPUResourceState::ShaderResource, RHI::GPUResourceState::ShaderResource),
            RHI::RenderPassImage::Color(snapshotDepthTexture, RHI::ViewID::PrimaryID,
                RHI::RenderPassImage::LoadAction::DontCare, RHI::RenderPassImage::StoreAction::Store, RHI::GPUResourceState::ShaderResource, RHI::GPUResourceState::ShaderResource)
        };
        RHI::renderer->BeginRenderPass(mainCommandList, snapshotImages, COUNT_OF(snapshotImages));
        RHI::renderer->SetViewport(mainCommandList, snapshotRect);
        RHI::renderer->SetScissorRect(mainCommandList, snapshotRect);
        RHI::renderer->SetPSO(mainCommandList, currentFrameCamera->sceneSnapshotDownsamplePSO);
        RHI::renderer->SetTexture(mainCommandList, 0, false, sourceColorTexture);
        RHI::renderer->SetTexture(mainCommandList, 1, false, sourceDepthTexture);
        RHI::renderer->Draw(mainCommandList, 3, 0);

        RecordDrawStats(1, 1, 0, 0);

        RHI::renderer->EndRenderPass(mainCommandList);

        const BE1::Rect sourceRect(0, 0, sourceColorTexture->GetWidth(), sourceColorTexture->GetHeight());
        RHI::renderer->SetViewport(mainCommandList, sourceRect);
        RHI::renderer->SetScissorRect(mainCommandList, sourceRect);
    } else {
        RHI::renderer->CopyTexture(mainCommandList, snapshotColorTexture, 0, 0, 0, 0, 0, sourceColorTexture, 0, 0, 0, 0, 0, sourceColorTexture->GetWidth(), sourceColorTexture->GetHeight(), 1);
        RHI::renderer->CopyTexture(mainCommandList, snapshotDepthTexture, 0, 0, 0, 0, 0, sourceDepthTexture, 0, 0, 0, 0, 0, sourceDepthTexture->GetWidth(), sourceDepthTexture->GetHeight(), 1);
    }

    RHI::GPUBarrier finishBarriers[4];
    uint32_t finishBarrierCount = 0;
    finishBarriers[finishBarrierCount++] = RHI::Renderer::MakeTextureBarrier(sourceColorTexture, downsampleSnapshot ? RHI::GPUResourceState::ShaderResource : RHI::GPUResourceState::CopySrc, RHI::GPUResourceState::RenderTarget);
    finishBarriers[finishBarrierCount++] = RHI::Renderer::MakeTextureBarrier(sourceDepthTexture, downsampleSnapshot ? RHI::GPUResourceState::ShaderResource : RHI::GPUResourceState::CopySrc, RHI::GPUResourceState::DepthWrite);
    if (!downsampleSnapshot) {
        finishBarriers[finishBarrierCount++] = RHI::Renderer::MakeTextureBarrier(snapshotColorTexture, RHI::GPUResourceState::CopyDst, RHI::GPUResourceState::ShaderResource);
        finishBarriers[finishBarrierCount++] = RHI::Renderer::MakeTextureBarrier(snapshotDepthTexture, RHI::GPUResourceState::CopyDst, RHI::GPUResourceState::ShaderResource);
    }
    RHI::renderer->Barrier(mainCommandList, finishBarriers, finishBarrierCount);
}

bool RenderBackend::DrawTransparentSSRPrepass() {
    PROFILER_CPU_SCOPED_EVENT("RenderBackend::DrawTransparentSSRPrepass");

    const RenderPass *transparentSSRPrepass = FindRenderPass(currentFrameCamera, RenderPassType::TransparentSSRPrepass);
    const bool hasSurfaceReceivers = transparentSSRPrepass && transparentSSRPrepass->numDrawSurfs > 0;
    const bool hasOceanReceiver = currentFrameCamera->oceanSurfaceSSRPrepassPSO && currentOceanSurfaceDraw.valid &&
        currentOceanSurfaceDraw.patchBatch.instanceCount > 0;
    if (!hasSurfaceReceivers && !hasOceanReceiver) {
        return false;
    }

    RHI::Texture *depthTexture = currentFrameCamera->transparentSSRDepthTexture;
    RHI::Texture *normalRoughnessTexture = currentFrameCamera->transparentSSRNormalRoughnessTexture;
    RHI::Texture *velocityTexture = currentFrameCamera->transparentSSRVelocityTexture;
    if (!depthTexture || !normalRoughnessTexture || !velocityTexture) {
        return false;
    }

    assert(depthTexture->GetSampleCount() == 1 && normalRoughnessTexture->GetSampleCount() == 1 && velocityTexture->GetSampleCount() == 1);
    assert(depthTexture->GetWidth() == normalRoughnessTexture->GetWidth() && depthTexture->GetHeight() == normalRoughnessTexture->GetHeight());
    assert(depthTexture->GetWidth() == velocityTexture->GetWidth() && depthTexture->GetHeight() == velocityTexture->GetHeight());

    RHI::RenderPassImage renderPassImages[] = {
        RHI::RenderPassImage::Color(normalRoughnessTexture, RHI::ViewID::PrimaryID,
            RHI::RenderPassImage::LoadAction::Clear, RHI::RenderPassImage::StoreAction::Store,
            RHI::GPUResourceState::ShaderResource, RHI::GPUResourceState::ShaderResource).WithClearValue(RHI::ClearValue::Color(0.5f, 0.5f, 1.0f, 0.0f)),
        RHI::RenderPassImage::Color(velocityTexture, RHI::ViewID::PrimaryID,
            RHI::RenderPassImage::LoadAction::Clear, RHI::RenderPassImage::StoreAction::Store,
            RHI::GPUResourceState::ShaderResource, RHI::GPUResourceState::ShaderResource).WithClearValue(RHI::ClearValue::Color(0.0f, 0.0f, 0.0f, 0.0f)),
        RHI::RenderPassImage::DepthStencil(depthTexture, RHI::ViewID::PrimaryID,
            RHI::RenderPassImage::LoadAction::Clear, RHI::RenderPassImage::StoreAction::Store,
            RHI::GPUResourceState::ShaderResource, RHI::GPUResourceState::DepthWrite, RHI::GPUResourceState::ShaderResource).WithClearValue(RHI::ClearValue::DepthStencil(currentFrameCamera->projectionPolicy.GetDepthClearValue(), 0))
    };
    RHI::renderer->BeginRenderPass(mainCommandList, renderPassImages, COUNT_OF(renderPassImages));

    if (transparentSSRPrepass) {
        DrawGenericPass(transparentSSRPrepass, cameraConstantBuffer);
    }
    DrawGpuOcean(currentFrameCamera->oceanSurfaceSSRPrepassPSO, false);

    RHI::renderer->EndRenderPass(mainCommandList);
    return true;
}

void RenderBackend::CompositeFog(uint32_t fogFlags) {
    const FrameCamera &camera = *currentFrameCamera;
    const FrameFog &fog = camera.fog;
    const FrameVolumetricFog &data = fog.volumetric;
    const BE1::Rect viewport(0, 0, camera.renderWidth, camera.renderHeight);

    GpuTiming::ScopedTimer timer(gpuTiming, mainCommandList, GpuTiming::Tag::FogComposite);

    FogCompositeParams compositeParams = {};
    compositeParams.flags = fogFlags;

    if (fogFlags & ShaderCameraFlag::UseVFog) {
        compositeParams.sourceTextureIndex = data.sourceTexture->GetBindlessIndex(RHI::ViewType::SRV);
        compositeParams.integratedTextureIndex = data.integratedTexture->GetBindlessIndex(RHI::ViewType::SRV);
    }

    RHI::renderer->Barrier(mainCommandList, RHI::Renderer::MakeTextureBarrier(camera.depthTexture, RHI::GPUResourceState::DepthWrite, RHI::GPUResourceState::ShaderResource));

    const RHI::RenderPassImage outputImage = RHI::RenderPassImage::Color(
        camera.colorTexture, RHI::ViewID::PrimaryID, RHI::RenderPassImage::LoadAction::Load, RHI::RenderPassImage::StoreAction::Store,
        RHI::GPUResourceState::RenderTarget, RHI::GPUResourceState::RenderTarget);
    RHI::renderer->BeginRenderPass(mainCommandList, &outputImage, 1);

    RHI::renderer->SetViewport(mainCommandList, viewport);
    RHI::renderer->SetScissorRect(mainCommandList, viewport);
    RHI::renderer->SetPSO(mainCommandList, fog.compositePSO);
    RHI::renderer->SetTexture(mainCommandList, 0, false, camera.depthTexture);
    RHI::renderer->SetConstantBuffer(mainCommandList, 0, frameConstantBuffer);
    RHI::renderer->SetConstantBuffer(mainCommandList, 1, cameraConstantBuffer);
    RHI::renderer->SetConstants(mainCommandList, 2, &compositeParams, sizeof(compositeParams), 0);
    RHI::renderer->Draw(mainCommandList, 3, 0);

    RHI::renderer->EndRenderPass(mainCommandList);
    RHI::renderer->Barrier(mainCommandList, RHI::Renderer::MakeTextureBarrier(camera.depthTexture, RHI::GPUResourceState::ShaderResource, RHI::GPUResourceState::DepthWrite));
}

bool RenderBackend::DrawPostOpaquePass() {
    PROFILER_CPU_SCOPED_EVENT("RenderBackend::DrawPostOpaquePass");

    const RenderPassImagesDesc passDesc = {
        RHI::RenderPassImage::LoadAction::Load,
        RHI::RenderPassImage::LoadAction::Load,
        RHI::GPUResourceState::RenderTarget,
        RHI::GPUResourceState::ShaderResource,
        RHI::GPUResourceState::DepthWrite,
        RHI::GPUResourceState::ShaderResource,
        currentFrameCamera->resolvedColorTexture,
        nullptr,
        RHI::RenderPassImage::DepthResolveMode::None,
        currentFrameCamera->taaResolve
    };
    RHI::RenderPassImage renderPassImages[7];
    const uint32_t renderPassImageCount = BuildCamera3DRenderPassImages(currentFrameCamera, passDesc, nullptr, renderPassImages);

    RHI::renderer->BeginRenderPass(mainCommandList, renderPassImages, renderPassImageCount);

    // GpuOcean surface 는 Transparent surface 보다 먼저 렌더링한다.
    const bool depthOrVelocityWritten = DrawGpuOcean(currentFrameCamera->oceanSurfacePSO, true);

    // 현재 Transparent/Debug 패스는 메인 depth/velocity 를 쓰지 않는다. 쓰기 경로를 추가하면 반환값에도 반영한다.
    if (const RenderPass *transparentPass = FindRenderPass(currentFrameCamera, RenderPassType::Transparent)) {
        DrawGenericPass(transparentPass, cameraConstantBuffer);
    }

    DrawDebugPrimitives();

    RHI::renderer->EndRenderPass(mainCommandList);
    return depthOrVelocityWritten;
}

void RenderBackend::PostProcessAndBlitToOutput(bool velocityReady, const RHI::Texture *outputOverrideTexture) {
    currentPostProcessInputTexture = currentFrameCamera->resolvedColorTexture ? currentFrameCamera->resolvedColorTexture : currentFrameCamera->colorTexture;
    const RHI::Texture *finalColorTexture = currentPostProcessInputTexture;

    const RenderFrameSettings &frameSettings = frame->GetRenderFrameSettings();
    if (outputOverrideTexture) {
        finalColorTexture = outputOverrideTexture;
    } else if (!frameSettings.skipPostProcess && !BE1::HasFlag(currentFrameCamera->flags, RenderCamera::Flag::SkipPostProcess)) {
        bool depthHistoryReady = true;
        if (currentFrameCamera->taaResolve && currentFrameCamera->depthTexture->GetSampleCount() > 1) {
            depthHistoryReady = DispatchMSAAResolveDepthHistory();
        }

        if (velocityReady && depthHistoryReady && DispatchTAAResolve()) {
            cameraShaderFlags |= ShaderCameraFlag::UseTAA;
            currentPostProcessInputTexture = currentFrameCamera->colorHistoryTextures[currentFrameCamera->currentHistoryTextureIndex];
            finalColorTexture = currentPostProcessInputTexture;
        }

        const bool useToneMapping = DispatchLuminance();
        const bool useBloom = DispatchBloom();

        if (DispatchFinalPostProcess(useToneMapping, useBloom)) {
            finalColorTexture = currentFrameCamera->postProcessColorTexture;
        }
    }

    if (currentFrameCamera->outputTexture) {
        if (finalColorTexture != currentFrameCamera->outputTexture) {
            BlitTextureToRenderTarget(finalColorTexture, currentFrameCamera->outputTexture, currentFrameCamera->outputViewID, currentFrameCamera->outputBeforeState, currentFrameCamera->outputAfterState, currentFrameCamera->outputRect, currentFrameCamera->outputBlitPSO);
        }
    } else if (useSwapChainOutput) {
        // 백버퍼에 바로 blit 하지 않고, frameCompositionTexture 에 먼저 blit 한다.
        RHI::Texture *frameCompositionTexture = currentContext->GetFrameCompositionTexture();
        BlitTextureToRenderTarget(finalColorTexture, frameCompositionTexture, RHI::ViewID::PrimaryID, RHI::GPUResourceState::ShaderResource, RHI::GPUResourceState::ShaderResource, currentFrameCamera->outputRect, frameImagePSO);
    } else {
        BE_WARNLOG("RenderBackend::PostProcessAndBlitToOutput: no output render target was specified\n");
    }
    currentPostProcessInputTexture = nullptr;
}

void RenderBackend::BlitTextureToRenderTarget(const RHI::Texture *srcTexture, const RHI::Texture *renderTargetTexture, RHI::ViewID renderTargetViewID,
    RHI::GPUResourceState renderTargetBeforeState, RHI::GPUResourceState renderTargetAfterState, const BE1::Rect &destRect, RHI::PipelineState *imagePSO) {
    if (!srcTexture || !renderTargetTexture || !imagePSO) {
        return;
    }

    RHI::TextureViewInfo renderTargetViewInfo;
    if (!renderTargetTexture->GetViewInfo(RHI::ViewType::RTV, renderTargetViewID, renderTargetViewInfo)) {
        return;
    }

    const uint32_t w = renderTargetViewInfo.width;
    const uint32_t h = renderTargetViewInfo.height;
    if (w == 0 || h == 0 || destRect.w <= 0 || destRect.h <= 0) {
        return;
    }

    const int outputX0 = BE1::Max(destRect.x, 0);
    const int outputY0 = BE1::Max(destRect.y, 0);
    const int outputX1 = BE1::Min(destRect.x + destRect.w, static_cast<int>(w));
    const int outputY1 = BE1::Min(destRect.y + destRect.h, static_cast<int>(h));
    if (outputX1 <= outputX0 || outputY1 <= outputY0) {
        return;
    }

    const uint32_t outputW = static_cast<uint32_t>(outputX1 - outputX0);
    const uint32_t outputH = static_cast<uint32_t>(outputY1 - outputY0);

    FullscreenImageParams imageParams = {};
    imageParams.texCoordScale = float2(static_cast<float>(outputW) / destRect.w, static_cast<float>(outputH) / destRect.h);
    imageParams.texCoordOffset = float2(static_cast<float>(outputX0 - destRect.x) / destRect.w, static_cast<float>(outputY0 - destRect.y) / destRect.h);

    if (BE1::HasFlag(currentFrameCamera->flags, RenderCamera::Flag::FlipOutputTextureY)) {
        imageParams.texCoordScale.y = -imageParams.texCoordScale.y;
        imageParams.texCoordOffset.y = 1.0f - imageParams.texCoordOffset.y;
    }

    BE1::Rect outputRect(outputX0, outputY0, outputW, outputH);

    GpuTiming::ScopedTimer gpuScope(gpuTiming, mainCommandList, GpuTiming::Tag::BlitToOutput);

    // RTV 전체를 덮어쓰는 경우 이전 내용을 보존하지 않아 초기화되지 않은 렌더 타겟도 안전하게 사용할 수 있다.
    const bool overwriteWholeTarget = outputX0 == 0 && outputY0 == 0 && outputW == w && outputH == h;
    const RHI::RenderPassImage::LoadAction loadAction = overwriteWholeTarget ? RHI::RenderPassImage::LoadAction::DontCare : RHI::RenderPassImage::LoadAction::Load;
    RHI::RenderPassImage outputImage = RHI::RenderPassImage::Color(
        renderTargetTexture, renderTargetViewID, loadAction, RHI::RenderPassImage::StoreAction::Store, renderTargetBeforeState, renderTargetAfterState);
    RHI::renderer->BeginRenderPass(mainCommandList, &outputImage, 1);
    RHI::renderer->SetViewport(mainCommandList, outputRect);
    RHI::renderer->SetScissorRect(mainCommandList, outputRect);
    RHI::renderer->SetPSO(mainCommandList, imagePSO);
    RHI::renderer->SetTexture(mainCommandList, 0, false, srcTexture);
    RHI::renderer->SetConstants(mainCommandList, 0, &imageParams, sizeof(imageParams), 0);
    RHI::renderer->Draw(mainCommandList, 3, 0);
    RecordDrawStats(1, 1, 0, 0);
    RHI::renderer->EndRenderPass(mainCommandList);
}

void RenderBackend::BlitTextureToSwapChain(const RHI::Texture *srcTexture, const BE1::Rect &destRect) {
    if (!srcTexture) {
        return;
    }

    const RHI::SwapChain::ColorSpace outputColorSpace = currentContext->GetSwapChain()->GetColorSpace();
    RHI::PipelineState *outputPSO = RHI::SwapChain::IsHDRColorSpace(outputColorSpace) ? frameHDROutputPSO : frameImagePSO;
    if (!outputPSO) {
        return;
    }

    const uint32_t w = currentContext->GetWidth();
    const uint32_t h = currentContext->GetHeight();
    if (w == 0 || h == 0) {
        return;
    }

    if (destRect.w <= 0 || destRect.h <= 0) {
        return;
    }

    const int outputX0 = BE1::Max(destRect.x, 0);
    const int outputY0 = BE1::Max(destRect.y, 0);
    const int outputX1 = BE1::Min(destRect.x + destRect.w, static_cast<int>(w));
    const int outputY1 = BE1::Min(destRect.y + destRect.h, static_cast<int>(h));
    if (outputX1 <= outputX0 || outputY1 <= outputY0) {
        return;
    }

    const uint32_t outputW = static_cast<uint32_t>(outputX1 - outputX0);
    const uint32_t outputH = static_cast<uint32_t>(outputY1 - outputY0);

    FullscreenImageParams imageParams = {};
    imageParams.texCoordScale = float2(static_cast<float>(outputW) / destRect.w, static_cast<float>(outputH) / destRect.h);
    imageParams.texCoordOffset = float2(static_cast<float>(outputX0 - destRect.x) / destRect.w, static_cast<float>(outputY0 - destRect.y) / destRect.h);

    BE1::Rect outputRect(outputX0, outputY0, outputW, outputH);

    GpuTiming::ScopedTimer gpuScope(gpuTiming, mainCommandList, GpuTiming::Tag::BlitToOutput);

    RHI::renderer->BeginRenderPass(mainCommandList, currentContext->swapChain, nullptr);
    RHI::renderer->SetViewport(mainCommandList, outputRect);
    RHI::renderer->SetScissorRect(mainCommandList, outputRect);
    RHI::renderer->SetPSO(mainCommandList, outputPSO);
    RHI::renderer->SetTexture(mainCommandList, 0, false, srcTexture);

    const DisplayOutputSettings &displayOutputSettings = frame->GetDisplayOutputSettings();

    if (outputColorSpace == RHI::SwapChain::ColorSpace::BT2020PQ) {
        HDR10OutputParams hdr10OutputParams = {};
        hdr10OutputParams.texCoordScale = imageParams.texCoordScale;
        hdr10OutputParams.texCoordOffset = imageParams.texCoordOffset;
        hdr10OutputParams.paperWhiteNits = displayOutputSettings.paperWhiteNits;
        hdr10OutputParams.maxDisplayLinearValue = displayOutputSettings.maxDisplayLinearValue;
        RHI::renderer->SetConstants(mainCommandList, 0, &hdr10OutputParams, sizeof(hdr10OutputParams), 0);
    } else if (outputColorSpace == RHI::SwapChain::ColorSpace::DisplayP3LinearEDR) {
        DisplayP3EDROutputParams displayP3EDROutputParams = {};
        displayP3EDROutputParams.texCoordScale = imageParams.texCoordScale;
        displayP3EDROutputParams.texCoordOffset = imageParams.texCoordOffset;
        displayP3EDROutputParams.maxDisplayLinearValue = displayOutputSettings.maxDisplayLinearValue;
        RHI::renderer->SetConstants(mainCommandList, 0, &displayP3EDROutputParams, sizeof(displayP3EDROutputParams), 0);
    } else {
        RHI::renderer->SetConstants(mainCommandList, 0, &imageParams, sizeof(imageParams), 0);
    }

    RHI::renderer->Draw(mainCommandList, 3, 0);
    RecordDrawStats(1, 1, 0, 0);
    RHI::renderer->EndRenderPass(mainCommandList);
}

static void CopySDRScreenshotRegion(const BE1::Image &srcImage, const BE1::Rect &srcRect, BE1::Image &dstImage) {
    static constexpr int bpp = 3;
    const int srcPitch = srcImage.GetWidth() * bpp;
    const int dstPitch = dstImage.GetWidth() * bpp;
    const byte *src = srcImage.GetPixels() + srcRect.y * srcPitch + srcRect.x * bpp;
    byte *dst = dstImage.GetPixels();

    for (int y = 0; y < srcRect.h; ++y) {
        BE1::simdProcessor->Memcpy(dst, src, dstPitch);
        src += srcPitch;
        dst += dstPitch;
    }
}

static void ConvertHDRScreenshotRegionToSDR(const BE1::Image &srcImage, const BE1::Rect &srcRect, float maxDisplayLinearValue, BE1::Image &dstImage) {
    const float whiteLevel = BE1::Max(maxDisplayLinearValue, 1.0f);
    const float whiteLevelSquared = whiteLevel * whiteLevel;

    const BE1::half *src = reinterpret_cast<const BE1::half *>(srcImage.GetPixels());
    const int sourceWidth = srcImage.GetWidth();
    byte *dst = dstImage.GetPixels();

    for (int y = 0; y < srcRect.h; ++y) {
        const int srcY = srcRect.y + y;
        const BE1::half *srcPtr = src + (srcY * sourceWidth + srcRect.x) * 4;

        for (int x = 0; x < srcRect.w; ++x, srcPtr += 4, dst += 3) {
            BE1::Color3 linearColor;
            linearColor.r = BE1::Max(static_cast<float>(srcPtr[0]), 0.0f);
            linearColor.g = BE1::Max(static_cast<float>(srcPtr[1]), 0.0f);
            linearColor.b = BE1::Max(static_cast<float>(srcPtr[2]), 0.0f);

            // HDR color 의 luminance 를 extended Reinhard 커브로 SDR 범위에 톤 매핑하기 위해 luminanceScale 을 계산한다.
            const float luminance = linearColor.GetLuminance();
            const float mappedLuminance = luminance * (1.0f + luminance / whiteLevelSquared) / (1.0f + luminance);
            const float luminanceScale = luminance > 0.0f ? mappedLuminance / luminance : 0.0f;

            // 원본 화면 좌표로 4x4 Bayer 패턴을 반복하여 8 비트 양자화 간격에 맞춘 dither 를 구한다.
            const float dither = BE1::BayerMatrix<4>::GetDitherOffset(srcRect.x + x, srcY, 1.0f / 255.0f);

            // sRGB 변환 후 dither 를 더해 8 비트 저장 시 나타나는 밴딩을 완화한다.
            const float sRGBR = BE1::Clamp01(BE1::Image::LinearToGamma(BE1::Clamp01(linearColor.r * luminanceScale)) + dither);
            const float sRGBG = BE1::Clamp01(BE1::Image::LinearToGamma(BE1::Clamp01(linearColor.g * luminanceScale)) + dither);
            const float sRGBB = BE1::Clamp01(BE1::Image::LinearToGamma(BE1::Clamp01(linearColor.b * luminanceScale)) + dither);

            dst[0] = BE1::Math::Ftob(sRGBB * 255.0f + 0.5f);
            dst[1] = BE1::Math::Ftob(sRGBG * 255.0f + 0.5f);
            dst[2] = BE1::Math::Ftob(sRGBR * 255.0f + 0.5f);
        }
    }
}

const void *RenderBackend::ExecuteScreenshot(const void *data) {
    PROFILER_CPU_SCOPED_EVENT("RenderBackend::ExecuteScreenshot");

    const ScreenShotRenderCommand *cmd = reinterpret_cast<const ScreenShotRenderCommand *>(data);

    // 캡쳐 영역 Rect
    BE1::Rect captureRect(cmd->x, cmd->y, cmd->width, cmd->height);

    // 최종 합성 결과를 저장할 8-bit sRGB 이미지를 생성한다.
    BE1::Image screenImage;
    screenImage.Create2D(captureRect.w, captureRect.h, 1, BE1::Image::Format::B8G8R8, BE1::Image::GammaSpace::sRGB, nullptr);

    RHI::Texture *frameCompositionTexture = currentContext->GetFrameCompositionTexture();
    const int frameWidth = static_cast<int>(frameCompositionTexture->GetWidth());
    const int frameHeight = static_cast<int>(frameCompositionTexture->GetHeight());
    const DisplayOutputSettings &displayOutputSettings = frame->GetDisplayOutputSettings();

    if (displayOutputSettings.hdrOutputActive) {
        // HDR 합성 텍스처는 paper-white-relative 선형 Rec.709 이다.
        // 디스플레이 피크를 white point 로 사용하는 extended Reinhard 커브로 SDR 범위에 압축한 뒤 sRGB 로 인코딩한다.
        BE1::Image compositionImage;
        compositionImage.Create2D(frameWidth, frameHeight, 1, BE1::Image::Format::R16G16B16A16_FLOAT, BE1::Image::GammaSpace::Linear, nullptr);
        RHI::renderer->GetTextureImage2D(frameCompositionTexture, 0, compositionImage.GetFormat(), compositionImage.GetPixels());

        ConvertHDRScreenshotRegionToSDR(compositionImage, captureRect, displayOutputSettings.maxDisplayLinearValue, screenImage);
    } else {
        // SDR 합성 텍스처에는 최종 sRGB 값이 저장되어 있으므로 색 변환 없이 캡쳐 영역만 복사한다.
        BE1::Image compositionImage;
        compositionImage.Create2D(frameWidth, frameHeight, 1, BE1::Image::Format::B8G8R8, BE1::Image::GammaSpace::sRGB, nullptr);
        RHI::renderer->GetTextureImage2D(frameCompositionTexture, 0, compositionImage.GetFormat(), compositionImage.GetPixels());

        CopySDRScreenshotRegion(compositionImage, captureRect, screenImage);
    }

    // 이제 이미지 파일로 저장한다.
    BE1::Str filename = cmd->filename;
    filename.DefaultFileExtension(".png");
    screenImage.Write(filename);

    return (const void *)(cmd + 1);
}

const void *RenderBackend::ExecuteFinalizeFrame(const void *data) {
    PROFILER_CPU_SCOPED_EVENT("RenderBackend::ExecuteFinalizeFrame");

    const FinalizeFrameRenderCommand *cmd = reinterpret_cast<const FinalizeFrameRenderCommand *>(data);
    const bool renderImGuiOverlay = cmd->renderImGuiOverlay && frame->HasPendingImGuiOverlay();
    const bool finishGpuTiming = useGpuTiming && gpuTiming.IsFrameActive();
    RHI::Texture *frameCompositionTexture = useSwapChainOutput ? currentContext->GetFrameCompositionTexture() : nullptr;

    bool needsCommandList = renderImGuiOverlay || finishGpuTiming || frameCompositionTexture;
#ifdef USE_MIPMAP_STREAMING
    needsCommandList |= useTextureStreamingFeedback;
    TextureStreamingFeedback::ReadbackFrame *textureStreamingReadbackFrame = nullptr;
#endif

    if (needsCommandList) {
        mainCommandList = frame->GetThreadData(0)->BeginCommandList(RHI::CommandQueueType::Graphics);

#ifdef USE_MIPMAP_STREAMING
        if (useTextureStreamingFeedback) {
            textureStreamingReadbackFrame = currentContext->textureStreamingFeedback.Resolve(mainCommandList);
        }
#endif

        if (renderImGuiOverlay) {
            GpuTiming::ScopedTimer gpuScope(gpuTiming, mainCommandList, GpuTiming::Tag::ImGuiOverlay);

            BE1::Rect viewportRect(0, 0, currentContext->GetWidth(), currentContext->GetHeight());

            // 뷰포트 & ScissorRect 의 초기값 설정
            RHI::renderer->SetViewport(mainCommandList, viewportRect);
            RHI::renderer->SetScissorRect(mainCommandList, viewportRect);

            RHI::RenderPassImage outputImage = RHI::RenderPassImage::Color(
                frameCompositionTexture, RHI::ViewID::PrimaryID, RHI::RenderPassImage::LoadAction::Load,
                RHI::RenderPassImage::StoreAction::Store, RHI::GPUResourceState::ShaderResource, RHI::GPUResourceState::ShaderResource);
            RHI::renderer->BeginRenderPass(mainCommandList, &outputImage, 1);

            frame->RenderPendingImGuiOverlay(mainCommandList);

            RHI::renderer->EndRenderPass(mainCommandList);
        }

        if (useSwapChainOutput) {
            BE1::Rect outputRect(0, 0, currentContext->GetWidth(), currentContext->GetHeight());
            BlitTextureToSwapChain(frameCompositionTexture, outputRect);
        }

        if (finishGpuTiming) {
            gpuTiming.EndFrame(mainCommandList);
        }

        mainCommandList->CloseAndExecute();
    }

    // 이번 백엔드 프레임에서 수행하는 렌더링 커맨드들에 대한 펜스를 친다.
    uint64_t fenceValue = RHI::renderer->SignalFence(RHI::CommandQueueType::Graphics);
    frame->SetFrameFenceValue(fenceValue);

    if (useGpuTiming) {
        gpuTiming.SetFrameFence(fenceValue);
    }

    if (frame->IsStatEnabled()) {
        UpdateFrameStats();
    }

#ifdef USE_MIPMAP_STREAMING
    if (textureStreamingReadbackFrame) {
        textureStreamingReadbackFrame->SetReadbackFenceValue(fenceValue);
    }
#endif

    if (oceanSurfaceQueryReadbackFrame) {
        oceanSurfaceQueryReadbackFrame->SetReadbackFenceValue(fenceValue);
        oceanSurfaceQueryReadbackFrame = nullptr;
    }

    return (const void *)(cmd + 1);
}

const void *RenderBackend::ExecuteSwapBuffers(const void *data) {
    PROFILER_CPU_SCOPED_EVENT("RenderBackend::ExecuteSwapBuffers");

    const SwapBuffersRenderCommand *cmd = reinterpret_cast<const SwapBuffersRenderCommand *>(data);

    // 백버퍼를 전면버퍼와 교환한다.
    currentContext->GetSwapChain()->SwapBuffers(frame->GetRenderFrameSettings().vsync);

    PROFILER_FRAME_MARK();

    return (const void *)(cmd + 1);
}

void RenderBackend::SetPassVertexBuffers(RHI::CommandList *commandList, const DrawSurf2 *drawSurf) const {
    const SubMesh *subMesh = drawSurf->frameSurf->subMesh;
    RHI::renderer->SetVertexBuffer(commandList, 0, subMesh->vertexBuffer);

    if (VertexInputLayoutFactory::IsSkinning(drawSurf->inputLayoutId)) {
        RHI::renderer->SetVertexBuffer(commandList, 1, subMesh->vertexWeightBuffer);
    }
}

static bool IsHiZCullRenderPass(RenderPassType passType) {
    return passType == RenderPassType::Prepass || passType == RenderPassType::Opaque;
}

static GpuTiming::Tag GpuTagForRenderPass(RenderPassType passType) {
    switch (passType) {
    case RenderPassType::Shadow:
        return GpuTiming::Tag::ShadowPass;
    case RenderPassType::Prepass:
        return GpuTiming::Tag::Prepass;
    case RenderPassType::Opaque:
        return GpuTiming::Tag::OpaquePass;
    case RenderPassType::Skybox:
        return GpuTiming::Tag::SkyPass;
    case RenderPassType::TransparentSSRPrepass:
        return GpuTiming::Tag::TransparentPass;
    case RenderPassType::Transparent:
        return GpuTiming::Tag::TransparentPass;
    case RenderPassType::Gui:
        return GpuTiming::Tag::GuiPass;
    default:
        return GpuTiming::Tag::OpaquePass;
    }
}

void RenderBackend::DrawGenericPass(const RenderPass *renderPass, const RHI::ConstantBuffer *viewConstantBuffer) {
    PROFILER_CPU_SCOPED_EVENT("RenderBackend::DrawGenericPass");

    const uint32_t numDrawSurfs = renderPass->numDrawSurfs;
    if (numDrawSurfs == 0) {
        return;
    }

    GpuTiming::ScopedTimer gpuScope(gpuTiming, mainCommandList, GpuTagForRenderPass(renderPass->type));

    const SurfaceInstanceBatch *hiZCullBatches = nullptr;
    uint32_t hiZCullBatchCount = 0;

    if (currentFrameCamera->hiZOcclusionCulling && IsHiZCullRenderPass(renderPass->type)) {
        const uint32_t passIndex = static_cast<uint32_t>(renderPass - currentFrameCamera->renderPasses);

        if (passIndex < static_cast<uint32_t>(hiZCullPassRanges.Count())) {
            const HiZCullPassRange &passRange = hiZCullPassRanges[passIndex];

            if (passRange.numBatches > 0) {
                hiZCullBatches = hiZCullDrawBatches.Ptr() + passRange.firstBatchIndex;
                hiZCullBatchCount = passRange.numBatches;
            }
        }
    }

    DrawGenericSurfaces(renderPass->drawSurfs, numDrawSurfs, viewConstantBuffer, hiZCullBatches, hiZCullBatchCount);
}

void RenderBackend::DrawSkyPass(const RenderPass *renderPass) {
    PROFILER_CPU_SCOPED_EVENT("RenderBackend::DrawSkyPass");

    const uint32_t numDrawSurfs = renderPass->numDrawSurfs;
    if (numDrawSurfs == 0) {
        return;
    }

    GpuTiming::ScopedTimer gpuScope(gpuTiming, mainCommandList, GpuTiming::Tag::SkyPass);

    DrawSkySurfaces(renderPass->drawSurfs, numDrawSurfs);
}

bool RenderBackend::PrepareGpuOcean() {
    PROFILER_CPU_SCOPED_EVENT("RenderBackend::PrepareGpuOcean");

    const FrameOceanSurface *frameOceanSurface = frame->GetFrameOceanSurface();
    if (!frameOceanSurface) {
        return false;
    }

    if (BE1::HasFlag(currentFrameCamera->flags, RenderCamera::Flag::StaticOnly) || (!currentFrameCamera->oceanSurfacePSO && !currentFrameCamera->oceanSurfaceSSRPrepassPSO)) {
        return false;
    }

    GpuOcean &gpuOcean = renderSystem->GetGpuOcean();
    GpuOceanSurface &gpuOceanSurface = renderSystem->GetGpuOceanSurface();
    if (!gpuOcean.AreCascadeOutputsReady() || !gpuOceanSurface.IsGridReady()) {
        return false;
    }

    GpuOceanSurface::View surfaceView;
    surfaceView.origin = currentFrameCamera->origin;
    surfaceView.renderWidth = currentFrameCamera->renderWidth;
    surfaceView.renderHeight = currentFrameCamera->renderHeight;
    surfaceView.infiniteZFar = currentFrameCamera->projectionInfiniteZFar;
    surfaceView.mainView = useSwapChainOutput && currentContext == renderSystem->mainRenderContext && currentFrameCamera->index == 0;

    if (currentFrameCamera->projectionOrthogonal) {
        surfaceView.box = &currentFrameCamera->viewBox;
    } else {
        surfaceView.frustum = &currentFrameCamera->viewFrustum;
    }

    return gpuOceanSurface.PrepareDraw(frame->GetThreadData(0), frameOceanSurface->surfaceSettings, surfaceView, currentFrameCamera->snapshotColorTexture, currentFrameCamera->snapshotDepthTexture, currentOceanSurfaceDraw, frameOceanSurface->settingsRevision);
}

bool RenderBackend::DrawGpuOcean(const RHI::PipelineState *pipelineState, bool countInstanceUpload) {
    PROFILER_CPU_SCOPED_EVENT("RenderBackend::DrawGpuOcean");

    if (!pipelineState || !currentOceanSurfaceDraw.valid) {
        return false;
    }

    GpuOceanSurface &gpuOceanSurface = renderSystem->GetGpuOceanSurface();
    GpuTiming::ScopedTimer gpuScope(gpuTiming, mainCommandList, GpuTiming::Tag::OceanPass);

    GpuOceanSurface::DrawStats drawStats;
    if (gpuOceanSurface.DrawPrepared(mainCommandList, pipelineState, frameConstantBuffer, cameraConstantBuffer,
        currentOceanSurfaceDraw, countInstanceUpload, &drawStats)) {
        RecordDrawStats(drawStats.drawCount, drawStats.triangleCount, drawStats.instanceBufferAllocCount, drawStats.instanceBufferUploadBytes);
    }
    return drawStats.drawCount > 0;
}

void RenderBackend::DrawGuiPass(const RenderPass *renderPass) {
    PROFILER_CPU_SCOPED_EVENT("RenderBackend::DrawGuiPass");

    const uint32_t numDrawSurfs = renderPass->numDrawSurfs;
    if (numDrawSurfs == 0) {
        return;
    }

    GpuTiming::ScopedTimer gpuScope(gpuTiming, mainCommandList, GpuTiming::Tag::GuiPass);

    DrawGenericSurfacesWithoutTask(renderPass->drawSurfs, numDrawSurfs, cameraConstantBuffer);
}

bool RenderBackend::DispatchLightCulling() {
    GpuTiming::ScopedTimer gpuScope(gpuTiming, mainCommandList, GpuTiming::Tag::LightCulling);

    return frame->DispatchLightCulling(mainCommandList, frameLightCullingPSO);
}

static bool CanBatchSurfaceInstances(const DrawSurf2 *baseDrawSurf, const DrawSurf2 *drawSurf) {
    return drawSurf->pso &&
        drawSurf->pso == baseDrawSurf->pso &&
        drawSurf->frameSurf->subMesh == baseDrawSurf->frameSurf->subMesh &&
        drawSurf->frameSurf->lodLevel == baseDrawSurf->frameSurf->lodLevel &&
        drawSurf->inputLayoutId == baseDrawSurf->inputLayoutId;
}

// startIndex 부터 batch 렌더링할 수 있는 최대 endIndex 를 구한다 (MaxInstancesPerDraw 제한은 있음)
uint32_t RenderBackend::FindSurfaceInstanceBatchEnd(const DrawSurf2 **drawSurfs, uint32_t numDrawSurfs, uint32_t startIndex) const {
    assert(startIndex < numDrawSurfs);

    const DrawSurf2 *baseDrawSurf = drawSurfs[startIndex];
    uint32_t endIndex = startIndex + 1;

    while (endIndex < numDrawSurfs && endIndex - startIndex < MaxInstancesPerDraw && CanBatchSurfaceInstances(baseDrawSurf, drawSurfs[endIndex])) {
        endIndex++;
    }
    return endIndex;
}

void RenderBackend::WriteInstanceToShaderSurfaceTable(RHI::Buffer *buffer, uint32_t instanceBaseOffset, const DrawSurf2 **drawSurfs, uint32_t instanceCount) const {
    assert(buffer && buffer->mappedPtr);

    uint32_t *shaderSurfaceIndices = reinterpret_cast<uint32_t *>(buffer->mappedPtr) + instanceBaseOffset;
    // 일반 draw, shadow, Hi-Z 입력 모두 프레임 공용 surface 테이블의 절대 인덱스를 사용한다.
    const uint32_t firstFrameSurface = currentFrameCamera->firstFrameSurface;
    for (uint32_t instanceIndex = 0; instanceIndex < instanceCount; ++instanceIndex) {
        shaderSurfaceIndices[instanceIndex] = firstFrameSurface + drawSurfs[instanceIndex]->frameSurf->index;
    }
}

bool RenderBackend::PrepareSurfaceInstanceBatch(RHI::FrameThreadData *frameThreadData, const DrawSurf2 **drawSurfs, uint32_t numDrawSurfs, uint32_t drawSurfIndex, uint32_t instanceCount, RHI::Buffer *&instanceToShaderSurfaceTable, SurfaceInstanceBatch &batch, uint32_t &instanceTableAllocCount, uint32_t &instanceTableUploadBytes) const {
    assert(instanceCount > 0);
    assert(drawSurfIndex < numDrawSurfs && instanceCount <= numDrawSurfs - drawSurfIndex);

    // 패스 또는 태스크의 첫 일반 draw 에서만 할당한다. 준비된 배치만 사용하면 할당하지 않는다.
    if (!instanceToShaderSurfaceTable) {
        instanceToShaderSurfaceTable = frameThreadData->AllocStructuredBuffer(sizeof(uint32_t), numDrawSurfs, nullptr);
        if (!instanceToShaderSurfaceTable) {
            batch = {};
            return false;
        }
        instanceTableAllocCount++;
    }

    // 생략되거나 이미 준비된 배치의 인덱스는 다시 기록하지 않는다.
    WriteInstanceToShaderSurfaceTable(instanceToShaderSurfaceTable, drawSurfIndex, &drawSurfs[drawSurfIndex], instanceCount);

    batch.drawSurfIndex = drawSurfIndex;
    batch.instanceCount = instanceCount;
    batch.instanceToShaderSurfaceTable = instanceToShaderSurfaceTable;
    batch.instanceBaseOffset = drawSurfIndex;
    batch.indirectArgsBuffer = nullptr;
    batch.indirectArgsOffset = 0;
    batch.valid = true;

    instanceTableUploadBytes += sizeof(uint32_t) * instanceCount;

    return true;
}

void RenderBackend::DrawSurfaceInstanceBatch(RHI::CommandList *commandList, const DrawSurf2 **drawSurfs, const SurfaceInstanceBatch &batch, uint32_t &drawCount, uint64_t &drawTriangleCount) {
    assert(batch.valid);
    assert(batch.instanceCount > 0);
    assert(batch.instanceToShaderSurfaceTable);

    SurfaceDrawParams surfaceDrawParams = {};
    surfaceDrawParams.instanceBaseOffset = batch.instanceBaseOffset;

    const FrameSurf *firstFrameSurf = drawSurfs[0]->frameSurf;

    RHI::renderer->SetConstants(commandList, 2, &surfaceDrawParams, sizeof(surfaceDrawParams), 0);
    RHI::renderer->SetBuffer(commandList, 0, false, batch.instanceToShaderSurfaceTable, RHI::ViewID::InvalidID);

    if (batch.indirectArgsBuffer) {
        RHI::renderer->DrawIndexedInstancedIndirect(commandList, batch.indirectArgsBuffer, batch.indirectArgsOffset);
    } else {
        RHI::renderer->DrawIndexedInstanced(commandList, firstFrameSurf->numIndexes, batch.instanceCount, 0, 0, 0);

        drawTriangleCount += firstFrameSurf->numIndexes / 3 * batch.instanceCount;
    }

    drawCount++;
}
