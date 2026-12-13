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

#include "RHI/RHI.h"
#include "Shaders/Atmosphere/AtmosphereInterop.h"

class ShaderTemplate;
class ShaderPipeline;
class ShaderPipelineBootstrap;
class AtmosphereTransmittanceLUT;
struct FrameAtmosphereSky;

/*
---------------------------------------------------------------------------------------------------

    Atmosphere Sky Renderer

    RenderSystem 이 소유하는 하늘 출력기. LUT 생성은 백엔드에서 먼저 수행한다.

---------------------------------------------------------------------------------------------------
*/

class AtmosphereSkyRenderer {
public:
    struct PreparedDraw {
        RHI::PipelineState *        pso = nullptr;
        RHI::ConstantBuffer *       skyConstantBuffer = nullptr;
        RHI::Texture *              transmittanceLutTexture = nullptr;
        RHI::Texture *              skyViewLutTextures[AtmosphereMaxLights] = {};
        RHI::Texture *              nightSkyTexture = nullptr;
    };

    void                            Init();
    void                            Shutdown();

    void                            TrackBootstrapPipelines(ShaderPipelineBootstrap &bootstrap) const;

                                    // 프론트엔드에서 실제 렌더 타겟의 포맷과 MSAA 샘플 수에 맞는 PSO 를 준비한다.
    RHI::PipelineState *            GetPipeline(const RHI::RenderDest &renderDest, bool async = true) const;

                                    // 렌더 스레드에서 생성 완료된 LUT 와 프레임 입력을 상수 버퍼에 기록한다.
    bool                            Prepare(RHI::FrameThreadData *frameThreadData, const FrameAtmosphereSky &frameSky, const AtmosphereTransmittanceLUT &transmittanceLUT, PreparedDraw &draw) const;

                                    // HDR color/depth render pass 안에서 배경만 그린다.
    void                            Draw(RHI::CommandList *commandList, const RHI::ConstantBuffer *cameraConstants, const PreparedDraw &draw) const;

private:
    SharedPtr<ShaderTemplate>       shaderTemplate;
    SharedPtr<ShaderPipeline>       pipeline;
};

