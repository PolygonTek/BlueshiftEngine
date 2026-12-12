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
class AtmosphereTransmittanceLUT;
class AtmosphereMultipleScatteringLUT;
class AtmosphereSkyViewLUT;

/*
---------------------------------------------------------------------------------------------------

    Atmosphere Sky View LUT Generator

    카메라별 SkyView LUT 를 같은 셰이더와 파이프라인으로 생성한다.
    GPU 명령 기록은 렌더 스레드에서 수행하며, LUT 텍스처와 갱신 상태는 각 AtmosphereSkyViewLUT 가 소유한다.

---------------------------------------------------------------------------------------------------
*/

class AtmosphereSkyViewLUTGenerator {
public:
    void                            Init();
    void                            Shutdown();

    void                            TrackBootstrapPipelines(ShaderPipelineBootstrap &bootstrap) const;
    bool                            IsPipelineReady() const;

    bool                            Generate(RenderBackend &backend, const AtmosphereTransmittanceLUT &transmittanceLUT, const AtmosphereMultipleScatteringLUT *multipleScatteringLUT, AtmosphereSkyViewLUT &skyViewLUT) const;

private:
    SharedPtr<ShaderTemplate>       shaderTemplate;
    SharedPtr<ShaderPipeline>       pipeline;
};
