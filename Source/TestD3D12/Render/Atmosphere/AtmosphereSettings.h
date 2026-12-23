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

/*
---------------------------------------------------------------------------------------------------

    Atmosphere Settings

    구대칭 대기의 물리 설정. 거리와 높이는 km, 계수는 1/km 단위이다.
    대기 중 빛의 산란과 흡수, 지표면에서의 반사는 대표 파장 (680/550/440 nm) 에서의 계수를 사용한다.

---------------------------------------------------------------------------------------------------
*/

struct AtmosphereSettings {
    float                       groundRadius;                   // 행성 중심에서 기준 지표면까지의 반지름 (단위: km)
    float                       topRadius;                      // 행성 중심에서 대기권 바깥 경계까지의 반지름 (단위: km)
    BE1::Vec3                   groundAlbedo;                   // 대표 파장에서의 Lambertian 지표 반사율, 각 성분 [0, 1]

    float                       rayleighScaleHeight;            // Rayleigh 산란 높이 스케일 (단위: km)
    BE1::Vec3                   rayleighScatteringColor;        // Rayleigh 산란의 대표 파장별 상대 강도 [0, 1]
    float                       rayleighScatteringScale;        // Color * Scale = 지표면에서의 기준 Rayleigh 산란 계수 (단위: 1/km)

    float                       mieScaleHeight;                 // Mie 산란 높이 스케일 (단위: km)
    BE1::Vec3                   mieScatteringColor;             // Mie 산란의 대표 파장별 상대 강도 [0, 1]
    float                       mieScatteringScale;             // Color * Scale = 지표면에서의 기준 Mie 산란 계수 (단위: 1/km)
    BE1::Vec3                   mieAbsorptionColor;             // Mie 흡수의 파장별 상대 강도
    float                       mieAbsorptionScale;             // Color * Scale = 지표면에서의 기준 Mie 흡수 계수 (단위: 1/km)
    float                       miePhaseG;                      // Cornette-Shanks 위상함수의 비등방성 매개변수 (-1 < g < 1)

    float                       ozoneLayerCenterHeight;         // 오존 밀도 분포의 중심 고도 (단위: km)
    float                       ozoneLayerHalfWidth;            // 중심 고도에서 밀도가 0 이 되는 거리 (단위: km)
    BE1::Vec3                   ozoneAbsorptionColor;           // 오존 흡수의 파장별 상대 강도 [0, 1]
    float                       ozoneAbsorptionScale;           // Color * Scale = 오존층 중심의 최대 밀도에서의 기준 흡수 계수 (단위: 1/km)

    AtmosphereSettings();

    bool                        IsValid() const;

                                // 전체 세팅값이 같은지 검사.
    bool                        operator==(const AtmosphereSettings &rhs) const;

                                // 투과율 계산 관련 세팅값만 검사.
    bool                        HasSameTransmittanceSettings(const AtmosphereSettings &rhs) const;

                                // 등방성 다중 산란 관련 세팅값만 검사.
    bool                        HasSameMultipleScatteringSettings(const AtmosphereSettings &rhs) const;
};
