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
#include "AtmosphereSettings.h"
#include "Shaders/Atmosphere/AtmosphereInterop.h"

class AtmosphereTransmittanceLUTGenerator;

/*
---------------------------------------------------------------------------------------------------

    Atmosphere Transmittance LUT

    대기 안의 한 지점에서 지표면에 차폐되지 않는 방향으로 대기 바깥 경계까지 통과하는 투과율을 LUT 로 저장한다.
    LUT texture RGB 는 680/550/440 nm 의 파장별 투과율이다.

---------------------------------------------------------------------------------------------------
*/

class AtmosphereTransmittanceLUT {
    friend class AtmosphereTransmittanceLUTGenerator;

public:
    struct LUTSettings {
        uint32_t                    width = 256;
        uint32_t                    height = 64;
        uint32_t                    sampleCount = 64;

        bool                        operator==(const LUTSettings &rhs) const;
        bool                        operator!=(const LUTSettings &rhs) const { return !(*this == rhs); }
    };

    AtmosphereTransmittanceLUT() = default;
    ~AtmosphereTransmittanceLUT() { Destroy(); }
    AtmosphereTransmittanceLUT(const AtmosphereTransmittanceLUT &) = delete;
    AtmosphereTransmittanceLUT &operator=(const AtmosphereTransmittanceLUT &) = delete;

    void                            Destroy();

    static bool                     ValidateSettings(const AtmosphereSettings &atmosphere, const LUTSettings &lut);

    const AtmosphereSettings &      GetAtmosphereSettings() const { return atmosphereSettings; }
    bool                            SetSettings(const AtmosphereSettings &atmosphere, const LUTSettings &lut);
    void                            Invalidate() { dirty = true; }

    bool                            IsReady() const;

    RHI::Texture *                  GetTexture() const;
    const AtmosphereTransmittanceParams *GetShaderParams() const;
    uint64_t                        GetGeneration() const { return generation; }

private:
    bool                            EnsureResources();

    AtmosphereSettings              atmosphereSettings;
    LUTSettings                     lutSettings;
    AtmosphereTransmittanceParams   shaderParams = {};
    RHI::Texture *                  texture = nullptr;

    uint64_t                        generation = 0;
    bool                            hasSettings = false;
    bool                            dirty = true;
};
