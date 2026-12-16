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
#include "GpuOceanSurface.h"
#include "Render/ShaderPipeline/ShaderPipelineBootstrap.h"
#include "Render/ShaderPipeline/ShaderPipeline.h"
#include "Render/ShaderPipeline/ShaderPipelineCache.h"
#include "Render/ShaderPipeline/ShaderTemplateManager.h"
#include "Render/Texture/Texture.h"
#include "Render/Texture/TextureManager.h"
#include "Shaders/Ocean/OceanInterop.h"

static constexpr float MinOceanSurfaceShaderDivisor = 1.0e-4f;

bool GpuOceanSurface::Settings::IsValid() const {
    return clipmap.IsValid() && std::isfinite(height) && std::isfinite(maxDisplacement) && maxDisplacement >= 0.0f;
}

void GpuOceanSurface::Init(GpuOcean *gpuOcean) {
    assert(gpuOcean);

    this->gpuOcean = gpuOcean;
    cachedSurfaceRevision = 0;
    queryResultCache.Clear();
    queryResultCache.Init(MaxQueryCount, MaxQueryCount, MaxQueryCount);

    const char *baseDir = "Source/TestD3D12/Shaders";
    const RHI::ShaderModel shaderModel = RHI::Renderer::MinimumShaderModel();
    constexpr bool asyncBuild = true;

    queryShaderTemplate = shaderTemplateManager.CreateComputeShaderTemplate("_sampleOceanSurfaceShader", shaderModel, "Ocean/SampleOceanSurface.hlsl", baseDir, "CSMain");
    queryPipeline = shaderPipelineCache.GetComputePipeline(queryShaderTemplate, {}, asyncBuild);

    shaderTemplate = shaderTemplateManager.GetShaderTemplate("Source/TestD3D12/Shaders/Ocean/OceanSurface");
    if (!shaderTemplate) {
        BE_WARNLOG("GpuOceanSurface::Init: failed to load ocean surface shader template\n");
    }

    foamDetailTexture = textureManager.GetTexture("Data/EngineTextures/water_foam.png", Texture::Flag::LinearColorSpace);
    if (foamDetailTexture == textureManager.missingTexture) {
        BE_WARNLOG("GpuOceanSurface::Init: failed to load ocean foam detail texture\n");
        foamDetailTexture.reset();
    }

    clipmap.Init();
}

void GpuOceanSurface::Shutdown() {
    DestroyQueryResources();
    queryResultCache.Clear();
    clipmap.Shutdown();

    foamDetailTexture.reset();
    queryPipeline.reset();
    queryShaderTemplate.reset();
    shaderTemplate.reset();
    gpuOcean = nullptr;
}

void GpuOceanSurface::TrackBootstrapPipelines(ShaderPipelineBootstrap &bootstrap) const {
    static constexpr char groupName[] = "GpuOceanSurface";

    bootstrap.TrackPipeline(groupName, queryPipeline);
}

GpuOceanSurface::QueryReadbackFrame *GpuOceanSurface::DispatchQueries(RHI::CommandList *commandList, RHI::FrameThreadData *frameThreadData, const OceanSurfaceQueryInput *queries, uint32_t queryCount, float surfaceHeight) {
    PROFILER_CPU_SCOPED_EVENT("GpuOceanSurface::DispatchQueries");

    if (!gpuOcean || !queries || queryCount == 0 || queryCount > MaxQueryCount) {
        return nullptr;
    }

    const RHI::Texture *fieldTextureArray = gpuOcean->GetFieldTextureArray();
    if (!gpuOcean->AreCascadeOutputsReady() || !fieldTextureArray || fieldTextureArray->GetStatus() != RHI::GPUResourceStatus::Ready) {
        return nullptr;
    }

    RHI::PipelineState *pso = ShaderPipeline::GetReadyPSO(queryPipeline);
    if (!pso || !EnsureQueryResources()) {
        return nullptr;
    }

    // 이번 query dispatch 결과를 받을 유휴 readback frame 을 찾는다.
    QueryReadbackFrame *readbackFrame = nullptr;
    uint32_t readbackFrameIndex = queryReadbackFrameIndex;
    for (uint32_t attempt = 0; attempt < COUNT_OF(queryReadbackFrames); ++attempt) {
        QueryReadbackFrame &candidate = queryReadbackFrames[readbackFrameIndex];
        if (candidate.buffer && candidate.state.load() == QueryReadbackFrame::State::Idle) {
            readbackFrame = &candidate;
            break;
        }
        readbackFrameIndex = (readbackFrameIndex + 1u) % COUNT_OF(queryReadbackFrames);
    }

    if (!readbackFrame) {
        return nullptr;
    }

    RHI::Buffer *queryInputBuffer = frameThreadData->AllocStructuredBuffer(sizeof(OceanSurfaceQueryInput), queryCount, queries);
    if (!queryInputBuffer) {
        return nullptr;
    }

    float cascadePatchSizes[4] = {};
    static_assert(GpuOcean::MaxCascadeCount <= COUNT_OF(cascadePatchSizes));
    for (uint32_t cascadeIndex = 0; cascadeIndex < gpuOcean->GetCascadeCount(); ++cascadeIndex) {
        cascadePatchSizes[cascadeIndex] = gpuOcean->GetCascadePatchSize(cascadeIndex);
    }

    OceanSurfaceQueryParams params = {};
    params.cascadePatchSizes = float4(cascadePatchSizes);
    params.surfaceHeight = surfaceHeight;
    params.displacementScale = gpuOcean->GetDisplacementScale();
    params.sampleTime = gpuOcean->GetSimulationTime();
    params.queryCount = queryCount;
    params.cascadeCount = gpuOcean->GetCascadeCount();

    readbackFrame->queryCount = queryCount;

    // fence 값이 등록되기 전까지 다른 dispatch 가 이 readback frame 을 재사용하지 못하게 한다.
    readbackFrame->state.store(QueryReadbackFrame::State::Resolving);

    RHI::renderer->Barrier(commandList, RHI::Renderer::MakeBufferBarrier(queryOutputBuffer, RHI::GPUResourceState::Undefined, RHI::GPUResourceState::UnorderedAccess));

    RHI::renderer->SetPSO(commandList, pso);
    RHI::renderer->SetTexture(commandList, 0, false, fieldTextureArray);
    RHI::renderer->SetBuffer(commandList, 1, false, queryInputBuffer, RHI::ViewID::InvalidID);
    RHI::renderer->SetBuffer(commandList, 0, true, queryOutputBuffer, queryOutputUAV);
    RHI::renderer->SetConstants(commandList, 0, &params, sizeof(params), 0);
    RHI::renderer->Dispatch(commandList, BE1::DivCeil(queryCount, OceanSurfaceQueryBlockSize), 1, 1);

    // compute shader 가 생성한 결과를 CPU readback buffer 로 복사한다.
    const uint32_t resultSize = queryCount * sizeof(OceanSurfaceQueryResult);
    RHI::renderer->Barrier(commandList, RHI::Renderer::MakeBufferBarrier(queryOutputBuffer, RHI::GPUResourceState::UnorderedAccess, RHI::GPUResourceState::CopySrc));
    RHI::renderer->CopyBuffer(commandList, readbackFrame->buffer, 0, queryOutputBuffer, 0, resultSize);
    RHI::renderer->Barrier(commandList, RHI::Renderer::MakeBufferBarrier(queryOutputBuffer, RHI::GPUResourceState::CopySrc, RHI::GPUResourceState::Undefined));

    queryReadbackFrameIndex = (readbackFrameIndex + 1u) % COUNT_OF(queryReadbackFrames);
    return readbackFrame;
}

void GpuOceanSurface::ConsumeCompletedQueries() {
    assert(BE1::Engine::IsInMainThread());

    for (QueryReadbackFrame &readbackFrame : queryReadbackFrames) {
        if (readbackFrame.state.load() != QueryReadbackFrame::State::Submitted) {
            continue;
        }

        const uint64_t fenceValue = readbackFrame.fenceValue.load();
        if (!RHI::renderer->IsFenceComplete(RHI::CommandQueueType::Graphics, fenceValue)) {
            continue;
        }

        const OceanSurfaceQueryResult *results = static_cast<const OceanSurfaceQueryResult *>(readbackFrame.buffer->mappedPtr);
        for (uint32_t resultIndex = 0; resultIndex < readbackFrame.queryCount; ++resultIndex) {
            const OceanSurfaceQueryResult &result = results[resultIndex];
            queryResultCache.Set(result.queryId, result);
        }

        // readback frame 을 재사용할 수 있도록 상태를 초기화한다.
        readbackFrame.queryCount = 0;
        readbackFrame.fenceValue.store(0);
        readbackFrame.state.store(QueryReadbackFrame::State::Idle);
    }
}

bool GpuOceanSurface::GetQueryResult(uint32_t queryId, OceanSurfaceQueryResult &outResult) const {
    assert(BE1::Engine::IsInMainThread());

    const BE1::HashMap<uint32_t, OceanSurfaceQueryResult>::KV *cachedResult = queryResultCache.Get(queryId);
    if (!cachedResult) {
        return false;
    }

    outResult = cachedResult->second;
    return true;
}

bool GpuOceanSurface::EnsureQueryResources() {
    if (queryOutputBuffer) {
        return true;
    }

    DestroyQueryResources();

    const uint32_t bufferSize = MaxQueryCount * sizeof(OceanSurfaceQueryResult);
    queryOutputBuffer = RHI::renderer->CreateBuffer(RHI::BufferUsage::Default, RHI::BufferFlag::UnorderedAccess, bufferSize, nullptr);
    if (!queryOutputBuffer) {
        BE_WARNLOG("GpuOceanSurface::EnsureQueryResources: failed to create output buffer\n");
        return false;
    }
    RHI::renderer->SetName(queryOutputBuffer, "GpuOceanSurface::queryOutputBuffer");

    queryOutputUAV = RHI::renderer->CreateView(queryOutputBuffer, RHI::ViewType::UAV, RHI::Format::Unknown, sizeof(OceanSurfaceQueryResult), 0, bufferSize);
    if (!queryOutputUAV.IsValid()) {
        BE_WARNLOG("GpuOceanSurface::EnsureQueryResources: failed to create output UAV\n");
        DestroyQueryResources();
        return false;
    }

    for (int i = 0; i < COUNT_OF(queryReadbackFrames); ++i) {
        QueryReadbackFrame &readbackFrame = queryReadbackFrames[i];
        readbackFrame.buffer = RHI::renderer->CreateBuffer(RHI::BufferUsage::Readback, RHI::BufferFlag::None, bufferSize, nullptr);
        if (!readbackFrame.buffer) {
            BE_WARNLOG("GpuOceanSurface::EnsureQueryResources: failed to create readback buffer %i\n", i);
            DestroyQueryResources();
            return false;
        }

        RHI::renderer->SetName(readbackFrame.buffer, BE1::va("GpuOceanSurface::queryReadbackFrames[%i].buffer", i));
        readbackFrame.queryCount = 0;
        readbackFrame.fenceValue.store(0);
        readbackFrame.state.store(QueryReadbackFrame::State::Idle);
    }

    queryReadbackFrameIndex = 0;
    return true;
}

void GpuOceanSurface::DestroyQueryResources() {
    for (QueryReadbackFrame &readbackFrame : queryReadbackFrames) {
        if (readbackFrame.buffer) {
            RHI::renderer->DestroyBuffer(readbackFrame.buffer);
            readbackFrame.buffer = nullptr;
        }
        readbackFrame.queryCount = 0;
        readbackFrame.fenceValue.store(0);
        readbackFrame.state.store(QueryReadbackFrame::State::Idle);
    }

    if (queryOutputBuffer) {
        RHI::renderer->DestroyBuffer(queryOutputBuffer);
        queryOutputBuffer = nullptr;
    }
    queryOutputUAV = RHI::ViewID::InvalidID;
    queryReadbackFrameIndex = 0;
}

bool GpuOceanSurface::Draw(RHI::CommandList *commandList, RHI::FrameThreadData *frameThreadData, const RHI::PipelineState *pipelineState,
    const RHI::ConstantBuffer *frameConstantBuffer, const RHI::ConstantBuffer *cameraConstantBuffer, const Settings &settings, const View &view,
    const RHI::Texture *sceneColorTexture, const RHI::Texture *sceneDepthTexture, DrawStats *drawStats) {
    PROFILER_CPU_SCOPED_EVENT("GpuOceanSurface::Draw");

    PreparedDraw preparedDraw;
    if (!PrepareDraw(frameThreadData, settings, view, sceneColorTexture, sceneDepthTexture, preparedDraw)) {
        return false;
    }
    return DrawPrepared(commandList, pipelineState, frameConstantBuffer, cameraConstantBuffer, preparedDraw, true, drawStats);
}

void GpuOceanSurface::UpdateShaderParams(const Settings &settings, uint64_t settingsRevision, uint32_t fieldResolution) {
    // offscreen 프레임은 메인 컨텍스트에서 마지막으로 갱신한 ocean field 를 사용한다.
    const uint64_t simulationRevision = gpuOcean->GetAppliedSimulationSettingsRevision();
    if (settingsRevision != 0 && settingsRevision == cachedSurfaceRevision &&
        simulationRevision == cachedSimulationRevision && fieldResolution == cachedFieldResolution) {
        return;
    }

    // 캐스케이드 별 patch size 와 기본 간격의 mip LOD. level offset 을 더한 후 sampler 가 clamp 한다.
    // 비활성 성분도 vectorized fade 계산에서 0 으로 나누지 않도록 양수로 채운다.
    float cascadePatchSizes[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
    float cascadeVertexMipLevels[4] = {};
    const float scaledBaseSpacing = settings.clipmap.baseSpacing * static_cast<float>(fieldResolution);
    const uint32_t cascadeCount = gpuOcean->GetCascadeCount();

    for (uint32_t cascadeIndex = 0; cascadeIndex < cascadeCount; ++cascadeIndex) {
        const float patchSize = gpuOcean->GetCascadePatchSize(cascadeIndex);
        cascadePatchSizes[cascadeIndex] = patchSize;
        cascadeVertexMipLevels[cascadeIndex] = BE1::Math::Log2(scaledBaseSpacing / patchSize);
    }

    shaderParams.cascadePatchSizes = float4(cascadePatchSizes);
    shaderParams.cascadeVertexMipLevels = float4(cascadeVertexMipLevels);
    shaderParams.surfaceHeight = settings.height;
    shaderParams.roughness = settings.roughness;
    shaderParams.displacementScale = gpuOcean->GetDisplacementScale();
    shaderParams.waterColor = float3(settings.waterColor.SRGBToLinear());
    shaderParams.fresnelF0 = settings.fresnelF0;
    shaderParams.scatterColor = float3(settings.scatterColor.SRGBToLinear());
    shaderParams.scatterHeight = BE1::Max(settings.scatterHeight, MinOceanSurfaceShaderDivisor);
    shaderParams.foamColor = float3(settings.foamColor.SRGBToLinear());
    shaderParams.cascadeFadeScale = BE1::Max(settings.cascadeFadeScale, MinOceanSurfaceShaderDivisor);
    shaderParams.foamDetailMapSize = BE1::Max(settings.foamDetailMapSize, MinOceanSurfaceShaderDivisor);
    shaderParams.foamDetailStrength = settings.foamDetailStrength;
    shaderParams.refractionDistance = BE1::Max(settings.refractionDistance, 0.0f);
    shaderParams.absorptionDistance = BE1::Max(settings.absorptionDistance, MinOceanSurfaceShaderDivisor);
    const float sqrtF0 = BE1::Math::Sqrt(BE1::Clamp(settings.fresnelF0, 0.0f, 0.99f));
    shaderParams.airToWaterEta = (1.0f - sqrtF0) / (1.0f + sqrtF0);
    shaderParams.waterToAirEta = (1.0f + sqrtF0) / (1.0f - sqrtF0);
    shaderParams.cascadeCount = cascadeCount;

    cachedSurfaceRevision = settingsRevision;
    cachedSimulationRevision = simulationRevision;
    cachedFieldResolution = fieldResolution;
}

bool GpuOceanSurface::PrepareDraw(RHI::FrameThreadData *frameThreadData, const Settings &settings, const View &view,
    const RHI::Texture *sceneColorTexture, const RHI::Texture *sceneDepthTexture, PreparedDraw &preparedDraw, uint64_t settingsRevision) {
    PROFILER_CPU_SCOPED_EVENT("GpuOceanSurface::PrepareDraw");

    preparedDraw = {};
    assert(settings.IsValid());
    if (!settings.IsValid() || !frameThreadData) {
        return false;
    }
    assert(view.renderWidth > 0u && view.renderHeight > 0u);

    if (!gpuOcean || !clipmap.IsReady() || !gpuOcean->AreCascadeOutputsReady()) {
        return false;
    }

    const RHI::Texture *fieldTextureArray = gpuOcean->GetFieldTextureArray();
    const RHI::Texture *foamHistoryTextureArray = gpuOcean->GetFoamHistoryTextureArray();
    if (!fieldTextureArray || fieldTextureArray->GetStatus() != RHI::GPUResourceStatus::Ready ||
        !foamHistoryTextureArray || foamHistoryTextureArray->GetStatus() != RHI::GPUResourceStatus::Ready) {
        return false;
    }

    RHI::Texture *fallbackTexture = textureManager.whiteTexture->GetRHITexture();

    RHI::Texture *foamDetailMap = foamDetailTexture ? foamDetailTexture->GetReadyRHITexture() : nullptr;
    if (!foamDetailMap) {
        foamDetailMap = fallbackTexture;
    }

    assert((sceneColorTexture != nullptr) == (sceneDepthTexture != nullptr));
    const bool refractionEnabled = settings.refractionEnabled && sceneColorTexture && sceneDepthTexture;
    assert(!refractionEnabled || (sceneColorTexture->GetWidth() == sceneDepthTexture->GetWidth() && sceneColorTexture->GetHeight() == sceneDepthTexture->GetHeight()));
    const RHI::Texture *boundSceneColorTexture = refractionEnabled ? sceneColorTexture : fallbackTexture;
    const RHI::Texture *boundSceneDepthTexture = refractionEnabled ? sceneDepthTexture : fallbackTexture;

    GeometryClipmap::View clipmapView;
    clipmapView.origin = view.origin;
    clipmapView.frustum = view.frustum;
    clipmapView.box = view.box;
    clipmapView.infiniteZFar = view.infiniteZFar;
    clipmapView.frustumCulling = settings.frustumCulling;
    // FFT field 의 최대 변위를 CPU 에서 알 수 없으므로 설정된 보수적 최대값으로 모든 축을 확장한다.
    clipmapView.minHeight = settings.height - settings.maxDisplacement;
    clipmapView.maxHeight = settings.height + settings.maxDisplacement;
    clipmapView.maxHorizontalDisplacement = settings.maxDisplacement;
    if (!clipmap.BuildBatch(settings.clipmap, clipmapView, preparedDraw.patchBatch)) {
        return false;
    }
    if (preparedDraw.patchBatch.instanceCount == 0u) {
        preparedDraw.valid = true;
        return true;
    }

    preparedDraw.patchInstanceBuffer = frameThreadData->AllocStructuredBuffer(
        sizeof(GeometryClipmapPatch), preparedDraw.patchBatch.instanceCount, preparedDraw.patchBatch.instances);
    if (!preparedDraw.patchInstanceBuffer) {
        return false;
    }

    UpdateShaderParams(settings, settingsRevision, fieldTextureArray->GetWidth());

    // 카메라별로 달라지는 값은 업로드 전에 모두 덮어쓴다.
    shaderParams.surfaceOptions = gpuOcean->IsFoamEnabled() ? OceanSurfaceOptionBitFoamEnabled : 0u;
    if (refractionEnabled) {
        shaderParams.surfaceOptions |= OceanSurfaceOptionBitRefractionEnabled;
    }

    // Raster pixel 좌표를 normalized UV 로 바꾸는 render 크기와 snapshot texel 크기를 분리한다.
    shaderParams.sceneSizeRcp = float2(1.0f / view.renderWidth, 1.0f / view.renderHeight);
    shaderParams.sceneSnapshotSize = float2(static_cast<float>(boundSceneDepthTexture->GetWidth()), static_cast<float>(boundSceneDepthTexture->GetHeight()));
    shaderParams.sceneSnapshotSizeRcp = float2(1.0f / shaderParams.sceneSnapshotSize.x, 1.0f / shaderParams.sceneSnapshotSize.y);

    preparedDraw.surfaceConstantBuffer = frameThreadData->AllocConstant(sizeof(shaderParams), &shaderParams);
    if (!preparedDraw.surfaceConstantBuffer) {
        return false;
    }

    preparedDraw.fieldTextureArray = fieldTextureArray;
    preparedDraw.foamHistoryTextureArray = foamHistoryTextureArray;
    preparedDraw.foamDetailMap = foamDetailMap;
    preparedDraw.sceneColorTexture = boundSceneColorTexture;
    preparedDraw.sceneDepthTexture = boundSceneDepthTexture;
    preparedDraw.instanceBufferUploadBytes = sizeof(GeometryClipmapPatch) * preparedDraw.patchBatch.instanceCount;
    preparedDraw.valid = true;
    return true;
}

bool GpuOceanSurface::DrawPrepared(RHI::CommandList *commandList, const RHI::PipelineState *pipelineState,
    const RHI::ConstantBuffer *frameConstantBuffer, const RHI::ConstantBuffer *cameraConstantBuffer,
    const PreparedDraw &preparedDraw, bool countInstanceUpload, DrawStats *drawStats) const {
    PROFILER_CPU_SCOPED_EVENT("GpuOceanSurface::DrawPrepared");

    if (drawStats) {
        *drawStats = {};
    }

    if (!preparedDraw.valid || !pipelineState || !frameConstantBuffer || !cameraConstantBuffer) {
        return false;
    }

    if (preparedDraw.patchBatch.instanceCount == 0u) {
        return true;
    }

    if (!preparedDraw.patchInstanceBuffer || !preparedDraw.surfaceConstantBuffer || !preparedDraw.fieldTextureArray ||
        !preparedDraw.foamHistoryTextureArray || !preparedDraw.foamDetailMap || !preparedDraw.sceneColorTexture || !preparedDraw.sceneDepthTexture) {
        return false;
    }

    RHI::renderer->SetPSO(commandList, pipelineState);
    RHI::renderer->SetIndexBuffer(commandList, clipmap.GetIndexBuffer());
    RHI::renderer->SetConstantBuffer(commandList, 0, frameConstantBuffer);
    RHI::renderer->SetConstantBuffer(commandList, 1, cameraConstantBuffer);
    RHI::renderer->SetConstantBuffer(commandList, 2, preparedDraw.surfaceConstantBuffer);

    RHI::renderer->SetBuffer(commandList, 0, false, preparedDraw.patchInstanceBuffer, RHI::ViewID::InvalidID);
    RHI::renderer->SetTexture(commandList, 1, false, preparedDraw.fieldTextureArray);
    RHI::renderer->SetTexture(commandList, 2, false, preparedDraw.foamHistoryTextureArray);
    RHI::renderer->SetTexture(commandList, 3, false, preparedDraw.foamDetailMap);

    RHI::renderer->SetTexture(commandList, 4, false, preparedDraw.sceneColorTexture);
    RHI::renderer->SetTexture(commandList, 5, false, preparedDraw.sceneDepthTexture);

    if (drawStats && countInstanceUpload) {
        drawStats->instanceBufferAllocCount = 1;
        drawStats->instanceBufferUploadBytes = preparedDraw.instanceBufferUploadBytes;
    }

    for (const GeometryClipmap::DrawRange &draw : preparedDraw.patchBatch.draws) {
        if (draw.instanceCount == 0) {
            continue;
        }
        RHI::renderer->SetConstants(commandList, 3, &draw.instanceOffset, sizeof(draw.instanceOffset), 0);
        RHI::renderer->DrawIndexedInstanced(commandList, draw.indexCount, draw.instanceCount, draw.firstIndex, 0, 0);
        if (drawStats) {
            drawStats->drawCount++;
        }
    }
    if (drawStats) {
        drawStats->triangleCount = preparedDraw.patchBatch.triangleCount;
    }
    return true;
}
