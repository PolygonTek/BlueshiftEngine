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
#include "Math/Frustum.h"
#include "Math/OBB.h"
#include "Render/ShaderPipeline/ShaderPipelineBootstrap.h"
#include "Render/ShaderPipeline/ShaderPipeline.h"
#include "Render/ShaderPipeline/ShaderPipelineCache.h"
#include "Render/ShaderPipeline/ShaderTemplateManager.h"
#include "Render/Texture/Texture.h"
#include "Render/Texture/TextureManager.h"
#include "Shaders/Ocean/OceanInterop.h"

static constexpr float MinOceanSurfaceShaderDivisor = 1.0e-4f;

bool GpuOceanSurface::Settings::IsValid() const {
    return clipmap.IsValid() && maxDisplacement >= 0.0f && horizonPixelError > 0.0f &&
        whitecapThreshold >= -1.0f && whitecapThreshold <= 1.0f && whitecapTransition > 0.0f && whitecapTransition <= 1.0f && whitecapStrength >= 0.0f && whitecapStrength <= 1.0f;
}

void GpuOceanSurface::Init(GpuOcean *gpuOcean) {
    assert(gpuOcean);

    this->gpuOcean = gpuOcean;
    cachedSurfaceRevision = 0;
    mainViewClipmapLevelCount.store(0, std::memory_order_relaxed);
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
    float largestPatchSize = 0.0f;

    for (uint32_t cascadeIndex = 0; cascadeIndex < cascadeCount; ++cascadeIndex) {
        const float patchSize = gpuOcean->GetCascadePatchSize(cascadeIndex);
        largestPatchSize = BE1::Max(largestPatchSize, patchSize);
        cascadePatchSizes[cascadeIndex] = patchSize;
        cascadeVertexMipLevels[cascadeIndex] = BE1::Math::Log2(scaledBaseSpacing / patchSize);
    }

    const float cascadeFadeScale = BE1::Max(settings.cascadeFadeScale, MinOceanSurfaceShaderDivisor);
    const float sqrtF0 = BE1::Math::Sqrt(BE1::Clamp(settings.fresnelF0, 0.0f, 0.99f));

    // GetOceanCascadeLodWeights 에서 모든 cascade 의 변위가 사라지는 거리.
    cascadeFadeEnd = 2.0f * largestPatchSize * cascadeFadeScale;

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
    shaderParams.cascadeFadeScale = cascadeFadeScale;
    shaderParams.foamDetailMapSize = BE1::Max(settings.foamDetailMapSize, MinOceanSurfaceShaderDivisor);
    shaderParams.foamDetailStrength = settings.foamDetailStrength;
    shaderParams.whitecapThreshold = settings.whitecapThreshold;
    shaderParams.whitecapInvTransition = 1.0f / BE1::Max(settings.whitecapTransition, MinOceanSurfaceShaderDivisor);
    shaderParams.whitecapStrength = settings.whitecapStrength;
    shaderParams.refractionDistance = BE1::Max(settings.refractionDistance, 0.0f);
    shaderParams.absorptionDistance = BE1::Max(settings.absorptionDistance, MinOceanSurfaceShaderDivisor);
    shaderParams.airToWaterEta = (1.0f - sqrtF0) / (1.0f + sqrtF0);
    shaderParams.waterToAirEta = (1.0f + sqrtF0) / (1.0f - sqrtF0);
    shaderParams.cascadeCount = cascadeCount;

    cachedSurfaceRevision = settingsRevision;
    cachedSimulationRevision = simulationRevision;
    cachedFieldResolution = fieldResolution;
}

static float GetOceanHorizonExtent(const GpuOceanSurface::View &view, float height, float pixelError) {
    const BE1::Frustum &frustum = *view.frustum;
    const BE1::Mat3 &axis = frustum.GetAxis();
    const float farDistance = frustum.GetFarDistance();
    const float halfWidth = frustum.GetLeft();
    const float halfHeight = frustum.GetUp();

    // 카메라를 지나는 수평면과 far plane 의 교선이 화면의 수평선이다.
    // far plane 에서 한 픽셀당 월드 Z 변화량을 구하면 pitch 와 roll 이 있어도 수평선까지의 픽셀 거리를 계산할 수 있다.
    const float leftZ = std::abs(axis[1].z) * halfWidth;
    const float upZ = std::abs(axis[2].z) * halfHeight;
    const float dzdx = 2.0f * leftZ / view.renderWidth;
    const float dzdy = 2.0f * upZ / view.renderHeight;
    const float zPerPixel = std::sqrt(dzdx * dzdx + dzdy * dzdy);

    // 수평선이 화면 밖이면 가장 수평에 가까운 광선이 수면과 만나는 지점까지만 필요하다.
    const float minZ = BE1::Max(std::abs(axis[0].z) * farDistance - leftZ - upZ, 0.0f);
    const float scale = height / BE1::Max(pixelError * zPerPixel, minZ);

    // 화면 모서리까지 덮고, 유한 투영일 때만 실제 far plane 으로 제한한다.
    const float maxXY = std::sqrt(farDistance * farDistance + halfWidth * halfWidth + halfHeight * halfHeight - minZ * minZ);
    return maxXY * (view.infiniteZFar ? scale : BE1::Min(scale, 1.0f));
}

static uint32_t CalculateClipmapLevelCount(const GpuOceanSurface::Settings &settings, const GpuOceanSurface::View &view,
    float cascadeFadeEnd, uint32_t previousLevelCount) {
    const GeometryClipmap::Settings &clipmap = settings.clipmap;
    const float height = std::abs(view.origin.z - settings.height);
    float extent;

    if (view.frustum) {
        extent = GetOceanHorizonExtent(view, height, settings.horizonPixelError);
    } else if (view.box) {
        // 직교 투영에서는 수평선 대신 카메라 기준 view box 의 XY 범위를 덮는다.
        const BE1::Vec3 offset = view.box->Center() - view.origin;
        extent = BE1::Max(std::abs(offset.x) + view.box->ProjectionRadius(BE1::Vec3::unitX),
                          std::abs(offset.y) + view.box->ProjectionRadius(BE1::Vec3::unitY));
    } else {
        return clipmap.levelCount;
    }

    // 레벨 추가/제거로 기존 외곽의 morph 가 켜지고 꺼져도 변위가 남은 정점은 바뀌지 않아야 한다.
    // parent 좌표에서 morph 를 평가하므로 fine 정점이 한 cell 더 안쪽에 있을 수 있다.
    const float radiusCells = clipmap.GetMinRadiusInCells();
    const float unmorphedCells = radiusCells - clipmap.GetMorphWidthInCells() - 1.0f;
    const float fadeRadius = std::sqrt(BE1::Max(cascadeFadeEnd * cascadeFadeEnd - height * height, 0.0f));
    const float requiredSpacing = BE1::Max(extent / radiusCells, fadeRadius / unmorphedCells);

    // 확대는 즉시 반영하고 축소는 한 단계 작은 레벨에 10% 여유가 생길 때까지 기다린다.
    float spacing = clipmap.baseSpacing;
    uint32_t levelCount = 1;
    while (levelCount < GeometryClipmap::MaxLevelCount && spacing < requiredSpacing) {
        spacing *= 2.0f;
        ++levelCount;
    }
    if (levelCount < previousLevelCount && requiredSpacing > 0.9f * spacing) {
        ++levelCount;
    }
    return levelCount;
}

bool GpuOceanSurface::PrepareDraw(RHI::FrameThreadData *frameThreadData, const Settings &settings, const View &view, const RHI::Texture *sceneColorTexture, const RHI::Texture *sceneDepthTexture, PreparedDraw &preparedDraw, uint64_t settingsRevision) {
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

    const bool keepLevelHistory = view.mainView && settingsRevision == cachedSurfaceRevision;
    UpdateShaderParams(settings, settingsRevision, fieldTextureArray->GetWidth());

    GeometryClipmap::Settings clipmapSettings = settings.clipmap;
    if (settings.autoClipmapLevels) {
        clipmapSettings.levelCount = CalculateClipmapLevelCount(settings, view, cascadeFadeEnd, keepLevelHistory ? GetMainViewClipmapLevelCount() : 0);
    }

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

    if (!clipmap.BuildBatch(clipmapSettings, clipmapView, preparedDraw.patchBatch)) {
        return false;
    }

    if (view.mainView) {
        mainViewClipmapLevelCount.store(clipmapSettings.levelCount, std::memory_order_relaxed);
    }

    if (preparedDraw.patchBatch.instanceCount == 0u) {
        preparedDraw.valid = true;
        return true;
    }

    preparedDraw.patchInstanceBuffer = frameThreadData->AllocStructuredBuffer(sizeof(GeometryClipmapPatch), preparedDraw.patchBatch.instanceCount, preparedDraw.patchBatch.instances);
    if (!preparedDraw.patchInstanceBuffer) {
        return false;
    }

    // 카메라별로 달라지는 값은 업로드 전에 모두 덮어쓴다.
    shaderParams.surfaceOptions = 0u;

    if (gpuOcean->IsFoamEnabled()) {
        if (settings.showFoamHistory) {
            shaderParams.surfaceOptions |= OceanSurfaceFlag::FoamHistoryVisible;
        }
        if (settings.whitecapsEnabled && settings.whitecapStrength > 0.0f) {
            shaderParams.surfaceOptions |= OceanSurfaceFlag::WhitecapsEnabled;
        }
    }

    if (refractionEnabled) {
        shaderParams.surfaceOptions |= OceanSurfaceFlag::RefractionEnabled;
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
