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

class AtmosphereSkyViewLUTGenerator;

/*
---------------------------------------------------------------------------------------------------

    Atmosphere Sky View LUT

    구형 행성의 관측 위치 반지름과 광원 천정각에 대한 scattering response (L_sky / E_light) LUT 를 저장한다.
    LUT texture RGB 는 680/550/440 nm 의 spectral response (단위: 1/sr) 이다.
    최종 조회에서 광원의 RGB illuminance 를 한 번 곱하여 하늘의 luminance (단위: cd/m^2) 를 얻는다.
    설정 변경과 리소스 해제는 Generator 의 생성 명령 기록과 동시에 수행하지 않아야 한다.

---------------------------------------------------------------------------------------------------
*/

class AtmosphereSkyViewLUT {
    friend class AtmosphereSkyViewLUTGenerator;

public:
    struct LUTSettings {
        uint32_t                    width;                      // >= 2
        uint32_t                    height;                     // 하늘/지표면 영역을 나누므로 4 이상의 짝수여야 한다.
        uint32_t                    sampleCountMin;
        uint32_t                    sampleCountMax;
        float                       distanceToSampleCountMax;   // 최대 샘플 수에 도달하는 대기 내 광선 길이 (km).

        bool                        IsValid() const;

        bool                        operator==(const LUTSettings &rhs) const;
        bool                        operator!=(const LUTSettings &rhs) const { return !(*this == rhs); }
    };

    AtmosphereSkyViewLUT() = default;
    ~AtmosphereSkyViewLUT() { Destroy(); }
    AtmosphereSkyViewLUT(const AtmosphereSkyViewLUT &) = delete;
    AtmosphereSkyViewLUT &operator=(const AtmosphereSkyViewLUT &) = delete;

    void                            Destroy();

    bool                            SetSettings(const LUTSettings &newSettings);
    bool                            SetView(float viewRadius, float lightZenithCosine);
    void                            Invalidate() { dirty = true; }

    bool                            IsReady() const { return !dirty && texture; }

    RHI::Texture *                  GetTexture() const { return IsReady() ? texture : nullptr; }
    const SkyViewParams *           GetShaderParams() const { return IsReady() ? &shaderParams : nullptr; }

private:
                                    // View 관련 shaderParams 를 업데이트 한다.
    void                            UpdateViewParams(const AtmosphereCommonParams &atmosphere);
    bool                            EnsureResources();

    LUTSettings                     lutSettings;
    float                           viewRadius = 0.0f;          // 대기 밖을 포함한 관측 반지름 (r >= R_g, 단위: km).

    SkyViewParams                   shaderParams = {};
    RHI::Texture *                  texture = nullptr;          // LUT texture

    uint64_t                        transmittanceGeneration = 0;
    uint64_t                        msGeneration = 0;
    bool                            hasSettings = false;
    bool                            hasView = false;
    bool                            dirty = true;
};
