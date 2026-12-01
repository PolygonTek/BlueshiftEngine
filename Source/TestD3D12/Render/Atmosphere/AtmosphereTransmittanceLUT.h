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

class AtmosphereTransmittanceLUT {
public:
    struct AtmosphereSettings {
        float                       groundRadius;                   // 행성 중심에서 기준 지표면까지의 반지름 (단위: m)
        float                       topRadius;                      // 행성 중심에서 대기권 바깥 경계까지의 반지름 (단위: m)
        float                       rayleighScaleHeight;            // Rayleigh 산란 높이 스케일 (단위: m)
        BE1::Vec3                   rayleighBaseScatteringCoeff;    // 대표 파장 (680/550/440 nm) 에서의 기준 Rayleigh 산란 계수 == 소멸계수 (단위: 1/m)
        float                       mieScaleHeight;                 // Mie 산란 높이 스케일 (단위: m)
        BE1::Vec3                   mieBaseScatteringCoeff;         // 대표 파장 (680/550/440 nm) 에서의 기준 Mie 산란 계수 (단위: 1/m)
        float                       mieSingleScatteringAlbedo;      // Mie 단일 산란 알베도, 소멸 중 산란 비율

        AtmosphereSettings();

        bool                        operator==(const AtmosphereSettings &rhs) const;
    };

    struct LUTSettings {
        uint32_t                    width = 256;
        uint32_t                    height = 64;
        uint32_t                    sampleCount = 64;

        bool                        operator==(const LUTSettings &rhs) const;
    };

    AtmosphereTransmittanceLUT() = default;
    AtmosphereTransmittanceLUT(const AtmosphereTransmittanceLUT &) = delete;
    AtmosphereTransmittanceLUT &operator=(const AtmosphereTransmittanceLUT &) = delete;

    void                            Init();
    void                            Shutdown();

    void                            TrackBootstrapPipelines(ShaderPipelineBootstrap &bootstrap) const;

    static bool                     ValidateSettings(const AtmosphereSettings &atmosphere, const LUTSettings &lut);

    bool                            SetSettings(const AtmosphereSettings &atmosphere, const LUTSettings &lut);
    void                            Invalidate() { dirty = true; }

    bool                            IsPipelineReady() const;
    bool                            IsReady() const;

    bool                            Generate(RHI::CommandList *commandList);

    RHI::Texture *                  GetTexture() const;
    const AtmosphereTransmittanceParams *GetShaderParams() const;

private:
    bool                            EnsureResources();
    void                            DestroyResources();

    AtmosphereSettings              atmosphereSettings;
    LUTSettings                     lutSettings;
    AtmosphereTransmittanceParams   shaderParams = {};
    RHI::Texture *                  texture = nullptr;

    SharedPtr<ShaderTemplate>       shaderTemplate;
    SharedPtr<ShaderPipeline>       pipeline;

    bool                            hasSettings = false;
    bool                            dirty = true;
};
