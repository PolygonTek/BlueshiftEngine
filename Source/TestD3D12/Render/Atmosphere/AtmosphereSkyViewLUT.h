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

class AtmosphereSkyViewLUTGenerator;

/*
---------------------------------------------------------------------------------------------------

    Atmosphere Sky View LUT

    구형 행성의 관측 위치 반지름과 태양 천정각에 대한 single scattering response (L / E_sun) LUT 를 저장한다.
    LUT texture RGB 는 680/550/440 nm 의 분광 응답 (단위: 1/sr) 이다.
    이 클래스는 스레드 간 동기화를 제공하지 않는다.
    설정 변경과 리소스 해제는 Generator 의 생성 명령 기록과 동시에 수행하지 않아야 한다.

---------------------------------------------------------------------------------------------------
*/

class AtmosphereSkyViewLUT {
    friend class AtmosphereSkyViewLUTGenerator;

public:
    struct LUTSettings {
        uint32_t                    width = 192;                // >= 2
        uint32_t                    height = 108;               // 하늘/지표면 영역을 나누므로 4 이상의 짝수여야 한다.
        uint32_t                    sampleCount = 64;

        bool                        operator==(const LUTSettings &rhs) const;
    };

    struct ViewSettings {
        float                       viewRadius = 0.0f;          // R_g <= r < R_a, 단위: m.
        float                       sunZenithCosine = 1.0f;     // 관측 위치의 바깥쪽 수직 방향과 태양 방향의 내적.

        bool                        operator==(const ViewSettings &rhs) const;
    };

    AtmosphereSkyViewLUT() = default;
    ~AtmosphereSkyViewLUT();
    AtmosphereSkyViewLUT(const AtmosphereSkyViewLUT &) = delete;
    AtmosphereSkyViewLUT &operator=(const AtmosphereSkyViewLUT &) = delete;

    void                            Destroy();

    static bool                     ValidateSettings(const AtmosphereSettings &atmosphere, const LUTSettings &lut);
    static bool                     ValidateView(const AtmosphereSettings &atmosphere, const ViewSettings &view);

    bool                            SetSettings(const AtmosphereSettings &atmosphere, const LUTSettings &lut);
    bool                            SetView(const ViewSettings &view);
    void                            Invalidate() { dirty = true; }

    bool                            IsReady() const;

    RHI::Texture *                  GetTexture() const;
    const AtmosphereSkyViewParams * GetShaderParams() const;

private:
    void                            UpdateViewParams();
    bool                            EnsureResources();

    AtmosphereSettings              atmosphereSettings;
    LUTSettings                     lutSettings;
    ViewSettings                    viewSettings;
    AtmosphereSkyViewParams         shaderParams = {};
    RHI::Texture *                  texture = nullptr;

    uint64_t                        transmittanceGeneration = 0;
    bool                            hasSettings = false;
    bool                            hasView = false;
    bool                            dirty = true;
};
