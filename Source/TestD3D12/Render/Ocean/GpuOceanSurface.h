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

#pragma once

#include <atomic>

#include "Containers/HashMap.h"
#include "GpuOcean.h"
#include "Render/Mesh/GeometryClipmap.h"
#include "Math/Color3.h"
#include "Math/Vector3.h"
#include "Shaders/Ocean/OceanInterop.h"

namespace BE1 {
    class Frustum;
    class OBB;
}

class ShaderPipeline;
class ShaderPipelineBootstrap;
class ShaderTemplate;
class Texture;

/*
---------------------------------------------------------------------------------------------------

    GPU Ocean Surface

---------------------------------------------------------------------------------------------------
*/

class GpuOceanSurface {
    friend class RenderSystem;

public:
    static constexpr uint32_t       MaxQueryCount = 4096;

    struct QueryReadbackFrame {
        enum class State : uint8_t {
            Idle,                   ///< query dispatch 가 이 frame 을 사용할 수 있는 상태
            Resolving,              ///< GPU 결과를 readback buffer 로 복사하는 command 를 기록한 상태
            Submitted               ///< command list 가 제출되어 fence 완료를 기다리는 상태
        };

        RHI::Buffer *               buffer = nullptr;
        uint32_t                    queryCount = 0;
        std::atomic<uint64_t>       fenceValue = 0;
        std::atomic<State>          state = State::Idle;

        void                        SetReadbackFenceValue(uint64_t fenceValue) { this->fenceValue.store(fenceValue); state.store(State::Submitted); }
    };

    struct Settings {
        GeometryClipmap::Settings   clipmap;
        float                       height = 0.0f;
        float                       maxDisplacement = 32.0f;        ///< CPU patch culling bounds 를 모든 축으로 확장하는 최대 수면 변위 (m)
        float                       horizonPixelError = 1.0f;       ///< 평면 수평선과 메시 외곽 사이에 허용할 화면 거리 (pixels)
        bool                        autoClipmapLevels = true;       ///< 끄면 clipmap.levelCount 를 사용한다.
        bool                        frustumCulling = true;

        bool                        wireframe = false;
        float                       roughness = 0.08f;
        float                       fresnelF0 = 0.02f;
        BE1::Color3                 waterColor = BE1::Color3(0.12f, 0.23f, 0.31f); ///< sRGB water body color
        bool                        refractionEnabled = true;
        float                       refractionDistance = 2.0f;      ///< 화면 공간 굴절 방향을 추적할 최대 거리 (m)
        float                       absorptionDistance = 20.0f;     ///< 투과율이 waterColor 에 도달하는 물 속 거리 (m)
        BE1::Color3                 scatterColor = BE1::Color3(0.0f, 0.29f, 0.37f); ///< 파도 마루에서 waterColor 를 기준으로 밝힐 sRGB 산란색
        float                       scatterHeight = 12.0f;          ///< 산란색이 최대 강도에 도달하는 기준 수면 위 높이 (m)
        BE1::Color3                 foamColor = BE1::Color3(0.955f, 0.978f, 1.0f); ///< sRGB foam color
        float                       foamDetailMapSize = 16.0f;      ///< foam detail map 이 world-space 에서 한 번 반복되는 크기 (m)
        float                       foamDetailStrength = 1.0f;      ///< 합성한 foam mask 에 foam detail map 을 적용하는 강도 [0, 1]
        bool                        showFoamHistory = true;         ///< 누적 거품의 표시만 제어하며 history 갱신은 유지한다.
        bool                        whitecapsEnabled = true;        ///< 현재 파면의 압축으로 생기는 흰 파봉을 표시한다.
        float                       whitecapThreshold = 0.5f;       ///< 합성한 수평 변위의 Jacobian 이 이 값보다 작을 때 흰 파봉이 나타난다.
        float                       whitecapTransition = 0.2f;      ///< 발생 임계값부터 최대 강도까지의 Jacobian 감소 폭
        float                       whitecapStrength = 1.0f;        ///< 흰 파봉의 최대 불투명도 [0, 1]
        float                       cascadeFadeScale = 20.0f;       ///< cascade patch size 에 곱해 거리 기반 fade 구간을 정하는 배율

        bool                        IsValid() const;
    };

    struct View {
        BE1::Vec3                   origin = BE1::Vec3::origin;
        uint32_t                    renderWidth = 0;
        uint32_t                    renderHeight = 0;
        const BE1::Frustum *        frustum = nullptr;
        const BE1::OBB *            box = nullptr;
        bool                        infiniteZFar = false;
        bool                        mainView = false;              ///< 메인 뷰만 이전 레벨 수를 유지하고 ImGui 에 공개한다.
    };

    struct DrawStats {
        uint32_t                    drawCount = 0;
        uint64_t                    triangleCount = 0;
        uint32_t                    instanceBufferAllocCount = 0;
        uint32_t                    instanceBufferUploadBytes = 0;
    };

    // 한 카메라에서 transparent SSR prepass 와 본 패스가 공유하는 clipmap draw 데이터다.
    // frame thread allocator 에서 받은 buffer/constant 는 해당 프레임 동안 유효하다.
    struct PreparedDraw {
        GeometryClipmap::Batch      patchBatch {};
        RHI::Buffer *               patchInstanceBuffer = nullptr;
        RHI::ConstantBuffer *       surfaceConstantBuffer = nullptr;
        const RHI::Texture *        fieldTextureArray = nullptr;
        const RHI::Texture *        foamHistoryTextureArray = nullptr;
        const RHI::Texture *        foamDetailMap = nullptr;
        const RHI::Texture *        sceneColorTexture = nullptr;
        const RHI::Texture *        sceneDepthTexture = nullptr;
        uint32_t                    instanceBufferUploadBytes = 0;
        bool                        valid = false;
    };

    void                            Init(GpuOcean *gpuOcean);
    void                            Shutdown();

    void                            TrackBootstrapPipelines(ShaderPipelineBootstrap &bootstrap) const;

    const SharedPtr<ShaderTemplate> &GetShaderTemplate() const { return shaderTemplate; }
    bool                            IsGridReady() const { return clipmap.IsReady(); }
    uint32_t                        GetMainViewClipmapLevelCount() const { return mainViewClipmapLevelCount.load(std::memory_order_relaxed); }

                                    /// 최대 MaxQueryCount 개의 query 를 GPU 에 기록하고 readback frame 을 반환한다.
    [[nodiscard]]                   /// 반환된 frame 의 fence 값은 command list 제출 시 backend 가 설정한다.
    QueryReadbackFrame *            DispatchQueries(RHI::CommandList *commandList, RHI::FrameThreadData *frameThreadData, const OceanSurfaceQueryInput *queries, uint32_t queryCount, float surfaceHeight);

                                    /// 완료된 query 결과 cache 에서 queryId 에 해당하는 최신 값을 반환한다.
    bool                            GetQueryResult(uint32_t queryId, OceanSurfaceQueryResult &outResult) const;

                                    /// 현재 ocean field 로 카메라를 따라가는 geometry clipmap 의 보이는 patch 를 렌더링한다.
    bool                            Draw(RHI::CommandList *commandList, RHI::FrameThreadData *frameThreadData, const RHI::PipelineState *pipelineState,
                                        const RHI::ConstantBuffer *frameConstantBuffer, const RHI::ConstantBuffer *cameraConstantBuffer, const Settings &settings, const View &view,
                                        const RHI::Texture *sceneColorTexture, const RHI::Texture *sceneDepthTexture, DrawStats *drawStats = nullptr);
                                    /// settingsRevision 이 0 이면 설정 변경 여부를 알 수 없으므로 매번 파라미터를 계산한다.
    bool                            PrepareDraw(RHI::FrameThreadData *frameThreadData, const Settings &settings, const View &view,
                                        const RHI::Texture *sceneColorTexture, const RHI::Texture *sceneDepthTexture, PreparedDraw &preparedDraw, uint64_t settingsRevision = 0);
    bool                            DrawPrepared(RHI::CommandList *commandList, const RHI::PipelineState *pipelineState,
                                        const RHI::ConstantBuffer *frameConstantBuffer, const RHI::ConstantBuffer *cameraConstantBuffer,
                                        const PreparedDraw &preparedDraw, bool countInstanceUpload, DrawStats *drawStats = nullptr) const;

private:
    void                            UpdateShaderParams(const Settings &settings, uint64_t settingsRevision, uint32_t fieldResolution);
    bool                            EnsureQueryResources();
    void                            DestroyQueryResources();
    void                            ConsumeCompletedQueries();

    GpuOcean *                      gpuOcean = nullptr;
    OceanSurfaceParams              shaderParams = {};
    uint64_t                        cachedSurfaceRevision = 0;
    uint64_t                        cachedSimulationRevision = 0;
    uint32_t                        cachedFieldResolution = 0;
    float                           cascadeFadeEnd = 0.0f;
    std::atomic<uint32_t>           mainViewClipmapLevelCount{0};

    SharedPtr<ShaderTemplate>       shaderTemplate;
    SharedPtr<ShaderTemplate>       queryShaderTemplate;
    SharedPtr<ShaderPipeline>       queryPipeline;
    SharedPtr<Texture>              foamDetailTexture;
    GeometryClipmap                 clipmap;

    RHI::Buffer *                   queryOutputBuffer = nullptr;
    RHI::ViewID                     queryOutputUAV = RHI::ViewID::InvalidID;
    QueryReadbackFrame              queryReadbackFrames[2] = {};
    uint32_t                        queryReadbackFrameIndex = 0;
    BE1::HashMap<uint32_t, OceanSurfaceQueryResult> queryResultCache;
};
