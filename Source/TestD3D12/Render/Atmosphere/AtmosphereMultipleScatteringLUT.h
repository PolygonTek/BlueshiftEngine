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

class AtmosphereMultipleScatteringLUTGenerator;

/*
---------------------------------------------------------------------------------------------------

    Atmosphere Multiple Scattering LUT

    태양 천정각과 고도에 대한 등방성 다중 산란 응답 Psi_ms = L_2nd / (1 - f_ms) 를 저장한다.
    RGB 는 680/550/440 nm 의 응답 (1/sr) 이며 태양 조도와 조회 지점의 산란 계수는 포함하지 않는다.
    같은 대기의 모든 카메라가 공유한다. 설정 변경과 생성 명령 기록은 렌더 스레드에서 직렬로 수행한다.

---------------------------------------------------------------------------------------------------
*/

class AtmosphereMultipleScatteringLUT {
    friend class AtmosphereMultipleScatteringLUTGenerator;

public:
    struct LUTSettings {
        uint32_t                    width = 32;
        uint32_t                    height = 32;
        uint32_t                    sampleCount = 32;   // 64개 조사 방향 각각의 경로 적분 구간 수.

        bool                        operator==(const LUTSettings &rhs) const;
        bool                        operator!=(const LUTSettings &rhs) const { return !(*this == rhs); }
    };

    AtmosphereMultipleScatteringLUT() = default;
    ~AtmosphereMultipleScatteringLUT() { Destroy(); }
    AtmosphereMultipleScatteringLUT(const AtmosphereMultipleScatteringLUT &) = delete;
    AtmosphereMultipleScatteringLUT &operator=(const AtmosphereMultipleScatteringLUT &) = delete;

    void                            Destroy();

    static bool                     ValidateSettings(const AtmosphereSettings &atmosphere, const LUTSettings &lut);

    const AtmosphereSettings &      GetAtmosphereSettings() const { return atmosphereSettings; }
    bool                            SetSettings(const AtmosphereSettings &atmosphere, const LUTSettings &lut);
    void                            Invalidate() { dirty = true; }

    bool                            IsReady() const;

    RHI::Texture *                  GetTexture() const;
    const AtmosphereMultipleScatteringParams *GetShaderParams() const;
    uint64_t                        GetGeneration() const { return generation; }
    uint64_t                        GetTransmittanceGeneration() const { return transmittanceGeneration; }

private:
    bool                            EnsureResources();

    AtmosphereSettings              atmosphereSettings;
    LUTSettings                     lutSettings;
    AtmosphereMultipleScatteringParams shaderParams = {};
    RHI::Texture *                  texture = nullptr;

    uint64_t                        generation = 0;
    uint64_t                        transmittanceGeneration = 0;
    bool                            hasSettings = false;
    bool                            dirty = true;
};
