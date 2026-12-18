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
        uint32_t                    width;
        uint32_t                    height;
        uint32_t                    sampleCount;

        bool                        IsValid() const;

        bool                        operator==(const LUTSettings &rhs) const;
        bool                        operator!=(const LUTSettings &rhs) const { return !(*this == rhs); }
    };

    AtmosphereTransmittanceLUT() = default;
    ~AtmosphereTransmittanceLUT() { Destroy(); }
    AtmosphereTransmittanceLUT(const AtmosphereTransmittanceLUT &) = delete;
    AtmosphereTransmittanceLUT &operator=(const AtmosphereTransmittanceLUT &) = delete;

    void                            Destroy();

    bool                            SetSettings(const LUTSettings &newSettings);
    void                            Invalidate() { dirty = true; }

    bool                            IsReady() const { return !dirty && texture; }
    bool                            CanReuse(uint64_t expectedRevision) const { return IsReady() && transmittanceRevision == expectedRevision; }

    RHI::Texture *                  GetTexture() const { return IsReady() ? texture : nullptr; }
    const TransmittanceParams *     GetShaderParams() const { return IsReady() ? &shaderParams : nullptr; }
    uint64_t                        GetGeneration() const { return generation; }

private:
    bool                            EnsureResources();

    LUTSettings                     lutSettings;
    TransmittanceParams             shaderParams = {};
    RHI::Texture *                  texture = nullptr;

    uint64_t                        transmittanceRevision = 0;  // LUT 생성 시점의 투과율 관련 대기 설정 버전.
    uint64_t                        generation = 0;
    bool                            hasSettings = false;
    bool                            dirty = true;
};
