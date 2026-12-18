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

class RenderBackend;
class ShaderTemplate;
class ShaderPipeline;
class ShaderPipelineBootstrap;
class AtmosphereAerialPerspectiveLUT;
struct FrameCamera;

/*
---------------------------------------------------------------------------------------------------

    Atmosphere Aerial Perspective LUT Generator

    Transmittance LUT (+ optinal 태양 다중 산란 LUT) 를 입력으로 aerial perspective LUT 를 생성한다.
    GPU 명령 기록은 렌더 스레드에서 직렬로 수행하며, LUT 리소스와 갱신 상태는 각 LUT 가 소유한다.

---------------------------------------------------------------------------------------------------
*/

class AtmosphereAerialPerspectiveLUTGenerator {
public:
    void                            Init();
    void                            Shutdown();

    void                            TrackBootstrapPipelines(ShaderPipelineBootstrap &bootstrap) const;
    bool                            IsPipelineReady() const;

    bool                            Generate(RenderBackend &backend, const FrameCamera &frameCamera, AtmosphereAerialPerspectiveLUT &apLUT) const;

private:
    SharedPtr<ShaderTemplate>       shaderTemplate;
    SharedPtr<ShaderPipeline>       pipeline;
};
