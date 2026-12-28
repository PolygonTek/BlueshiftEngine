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

#include "DrawSurfSorter.h"
#include "RenderPassPSOResolver.h"
#include "Render/ShaderPipeline/VertexInputLayoutFactory.h"

class RenderFrame;
struct FrameShadowAtlas;
struct RenderPass;
struct FrameCamera;
struct FrameSurf;
enum class RenderPassType : uint8_t;

class RenderPassBuilder {
public:
                                    // AddMeshes 에서 집계한 크기로 각 cascade 의 목록을 할당하고 surface 를 한 번 순회해 채운다.
    void                            BuildShadowCascadePasses(RenderFrame *frame, const FrameCamera *frameCamera, bool allowAsyncPSOBuild);

                                    // 해당 local shadow view 의 surface 목록과 광원 bias 로 local shadow pass 를 구성한다.
    void                            BuildLocalShadowPass(RenderFrame *frame, FrameShadowAtlas *shadowAtlas, uint32_t shadowViewIndex, bool allowAsyncPSOBuild);
    void                            BuildScenePasses(RenderFrame *frame, FrameCamera *frameCamera);
    void                            BuildGuiPass(RenderFrame *frame, FrameCamera *frameCamera);

private:
    struct ScenePassDrawSurfCounts;
    struct ScenePasses;
    struct OpaquePSOs;

    bool                            ResolveShadowPSO(const RenderPass *shadowPass, const FrameSurf *frameSurf, bool allowAsyncPSOBuild, RenderPassPSOResolver::ResolveResult &result);

    static ScenePassDrawSurfCounts  CountSceneDrawSurfs(const FrameCamera *frameCamera);
    ScenePasses                     CreateScenePasses(FrameCamera *frameCamera, const ScenePassDrawSurfCounts &counts);
    void                            AddSceneDrawSurfs(const FrameCamera *frameCamera, const ScenePasses &passes);
    void                            AddSkyboxDrawSurfs(const FrameSurf *frameSurf, const ScenePasses &passes, bool allowAsyncPSOBuild);
    void                            AddTransparentDrawSurfs(const FrameSurf *frameSurf, const ScenePasses &passes, bool directLighting, bool indirectLighting, bool allowAsyncPSOBuild);
    void                            AddOpaqueDrawSurfs(const FrameSurf *frameSurf, const ScenePasses &passes, OpaquePSOs &cached, bool directLighting, bool indirectLighting, bool allowAsyncPSOBuild);

    void                            AllocDrawSurfs(RenderFrame *frame, FrameCamera *frameCamera, uint32_t maxDrawSurfs);
    RenderPass *                    AllocRenderPass(FrameCamera *frameCamera, RenderPassType type, ShaderFeatureSet passFeatureSet, VertexInputLayoutId passBaseInputLayoutId, uint32_t maxDrawSurfs);

    DrawSurfSorter                  drawSurfSorter;
    RenderPassPSOResolver           shadowPSOResolver;
    RenderPassPSOResolver           prepassPSOResolver;
    RenderPassPSOResolver           transparentSSRPrepassPSOResolver;
    RenderPassPSOResolver           opaquePSOResolver;
    RenderPassPSOResolver           blendPSOResolver;
    RenderPassPSOResolver           skyboxPSOResolver;
    RenderPassPSOResolver           guiPSOResolver;
};
