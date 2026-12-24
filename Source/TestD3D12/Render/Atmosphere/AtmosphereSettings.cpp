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

#include "Precompiled.h"
#include "AtmosphereSettings.h"

AtmosphereSettings::AtmosphereSettings() {
    // 지구 반지름 약 6,360 km
    groundRadius = 6360.0f;

    // 지구 대기권 높이 약 100 km
    topRadius = 6460.0f;

    // 대표 파장별 Lambertian 지표면 반사율 30 %
    groundAlbedo = BE1::Vec3(0.3f);

    // Rayleigh 산란 높이 스케일: 고도가 8 km 높아질 때마다 밀도가 이전의 약 37 % 로 감소
    rayleighScaleHeight = 8.0f;

    // 각 기준 계수의 가장 큰 성분을 Scale 로 두어 지구 대기의 파장별 계수를 그대로 복원한다.
    // Vec3 / float 의 역수 곱셈에서 생기는 반올림 오차를 피하기 위해 성분별로 나눈다.

    // 지표면에서의 대표 파장별 Rayleigh 산란 계수 (단위 1/km)
    static constexpr BE1::Vec3 rayleighRaw(4.847e-3f, 1.149e-2f, 2.870e-2f);
    static constexpr BE1::Vec3 rayleighColor(rayleighRaw.x / rayleighRaw.z, rayleighRaw.y / rayleighRaw.z, 1.0f);
    rayleighScatteringColor = rayleighColor;
    rayleighScatteringScale = rayleighRaw.z;

    // Mie 산란 높이 스케일: 고도가 1.2 km 높아질 때마다 밀도가 이전의 약 37 % 로 감소
    mieScaleHeight = 1.2f;

    // 기존 Mie 단일 산란 알베도 0.9 에 해당하는 산란 및 흡수 계수 (단위 1/km)
    mieScatteringColor = BE1::Vec3::one;
    mieScatteringScale = 3.996e-3f;
    mieAbsorptionColor = BE1::Vec3::one;
    mieAbsorptionScale = 4.44e-4f;

    // OPAC 일반 대륙 에어로졸의 평균 산란 코사인 0.703 에 맞춘 Cornette-Shanks 매개변수
    miePhaseG = 0.64f;

    // 오존의 최대 밀도 높이 25 km
    ozoneLayerCenterHeight = 25.0f;

    // 오존의 최대 밀도 높이에서의 폭 15 km
    ozoneLayerHalfWidth = 15.0f;

    // 오존층 중심의 최대 상대 밀도 (1) 에서의 대표 파장별 기준 흡수 계수 (단위 1/km)
    static constexpr BE1::Vec3 ozoneRaw(6.497166e-4f, 1.8809e-3f, 8.501668e-5f);
    static constexpr BE1::Vec3 ozoneColor(ozoneRaw.x / ozoneRaw.y, 1.0f, ozoneRaw.z / ozoneRaw.y);
    ozoneAbsorptionColor = ozoneColor;
    ozoneAbsorptionScale = ozoneRaw.y;
}

bool AtmosphereSettings::IsValid() const {
    if (groundRadius <= 0.0f || topRadius <= groundRadius) {
        return false;
    }

    if (rayleighScaleHeight <= 0.0f || mieScaleHeight <= 0.0f) {
        return false;
    }

    if (miePhaseG <= -1.0f || miePhaseG >= 1.0f) {
        return false;
    }

    if (ozoneLayerCenterHeight < 0.0f || ozoneLayerHalfWidth <= 0.0f) {
        return false;
    }

    return true;
}

bool AtmosphereSettings::operator==(const AtmosphereSettings &rhs) const {
    return HasSameMultipleScatteringSettings(rhs) && miePhaseG == rhs.miePhaseG;
}

bool AtmosphereSettings::HasSameTransmittanceSettings(const AtmosphereSettings &rhs) const {
    return groundRadius == rhs.groundRadius && topRadius == rhs.topRadius &&
        rayleighScaleHeight == rhs.rayleighScaleHeight &&
        rayleighScatteringColor == rhs.rayleighScatteringColor && rayleighScatteringScale == rhs.rayleighScatteringScale &&
        mieScaleHeight == rhs.mieScaleHeight &&
        mieScatteringColor == rhs.mieScatteringColor && mieScatteringScale == rhs.mieScatteringScale &&
        mieAbsorptionColor == rhs.mieAbsorptionColor && mieAbsorptionScale == rhs.mieAbsorptionScale &&
        ozoneLayerCenterHeight == rhs.ozoneLayerCenterHeight && ozoneLayerHalfWidth == rhs.ozoneLayerHalfWidth &&
        ozoneAbsorptionColor == rhs.ozoneAbsorptionColor && ozoneAbsorptionScale == rhs.ozoneAbsorptionScale;
}

bool AtmosphereSettings::HasSameMultipleScatteringSettings(const AtmosphereSettings &rhs) const {
    return HasSameTransmittanceSettings(rhs) && groundAlbedo == rhs.groundAlbedo;
}
