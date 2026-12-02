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

#include "Math/Vector3.h"

// 구대칭 대기의 물리 설정.
struct AtmosphereSettings {
    float                       groundRadius;                   // 행성 중심에서 기준 지표면까지의 반지름 (단위: m)
    float                       topRadius;                      // 행성 중심에서 대기권 바깥 경계까지의 반지름 (단위: m)
    float                       rayleighScaleHeight;            // Rayleigh 산란 높이 스케일 (단위: m)
    BE1::Vec3                   rayleighBaseScatteringCoeff;    // 대표 파장 (680/550/440 nm) 에서의 기준 Rayleigh 산란 계수 == 소멸계수 (단위: 1/m)
    float                       mieScaleHeight;                 // Mie 산란 높이 스케일 (단위: m)
    BE1::Vec3                   mieBaseScatteringCoeff;         // 대표 파장 (680/550/440 nm) 에서의 기준 Mie 산란 계수 (단위: 1/m)
    float                       mieSingleScatteringAlbedo;      // Mie 단일 산란 알베도, 소멸 중 산란 비율
    float                       miePhaseG;                      // Cornette-Shanks 위상함수의 비등방성 매개변수 (-1 < g < 1)

    AtmosphereSettings();

    bool                        IsValid() const;

                                // 전체 세팅값이 같은지 검사
    bool                        operator==(const AtmosphereSettings &rhs) const;

                                // 투과율 계산 관련 세팅값만 검사
    bool                        HasSameTransmittanceSettings(const AtmosphereSettings &rhs) const;
};
