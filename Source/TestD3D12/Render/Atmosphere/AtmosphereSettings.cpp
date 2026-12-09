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
#include <cmath>

AtmosphereSettings::AtmosphereSettings() :
    // 지구 반지름 약 6,360 km
    groundRadius(6360.0f),
    // 지구 대기권 높이 약 100 km
    topRadius(6460.0f),
    // 대표 파장별 Lambertian 지표면 반사율 30 %
    groundAlbedo(0.3f, 0.3f, 0.3f),
    // Rayleigh 산란 높이 스케일: 고도가 8 km 높아질 때마다 밀도가 이전의 약 37 % 로 감소
    rayleighScaleHeight(8.0f),
    // 대표 파장별 Rayleigh 산란 계수 (단위 1/km)
    rayleighBaseScatteringCoeff(4.847e-3f, 1.149e-2f, 2.870e-2f),
    // Mie 산란 높이 스케일: 고도가 1.2 km 높아질 때마다 밀도가 이전의 약 37 % 로 감소
    mieScaleHeight(1.2f),
    // 대표 파장별 Mie 산란 계수 (단위 1/km)
    mieBaseScatteringCoeff(3.996e-3f),
    // Mie 산란 비율 90%
    mieSingleScatteringAlbedo(0.9f),
    // Mie phase G
    miePhaseG(0.8f),
    // 오존의 최대 밀도 높이 25 km
    ozoneLayerCenterHeight(25.0f),
    // 오존의 최대 밀도 높이에서의 폭 15 km
    ozoneLayerHalfWidth(15.0f),
    // 오존층 중심의 최대 상대 밀도 (1) 에서의 대표 파장별 기준 흡수 계수 (단위 1/km)
    ozoneBaseAbsorptionCoeff(6.497166e-4f, 1.8809e-3f, 8.501668e-5f) {
}

bool AtmosphereSettings::IsValid() const {
    if (groundRadius <= 0.0f || topRadius <= groundRadius) {
        return false;
    }

    if (rayleighScaleHeight <= 0.0f || mieScaleHeight <= 0.0f) {
        return false;
    }

    if (mieSingleScatteringAlbedo <= 0.0f || mieSingleScatteringAlbedo > 1.0f || miePhaseG <= -1.0f || miePhaseG >= 1.0f) {
        return false;
    }

    if (ozoneLayerCenterHeight < 0.0f || ozoneLayerHalfWidth <= 0.0f) {
        return false;
    }

    for (int i = 0; i < 3; ++i) {
        if (groundAlbedo[i] < 0.0f || groundAlbedo[i] > 1.0f ||
            rayleighBaseScatteringCoeff[i] < 0.0f ||
            mieBaseScatteringCoeff[i] < 0.0f ||
            ozoneBaseAbsorptionCoeff[i] < 0.0f) {
            return false;
        }
    }
    return true;
}

bool AtmosphereSettings::operator==(const AtmosphereSettings &rhs) const {
    return HasSameMultipleScatteringSettings(rhs) && miePhaseG == rhs.miePhaseG;
}

bool AtmosphereSettings::HasSameTransmittanceSettings(const AtmosphereSettings &rhs) const {
    return groundRadius == rhs.groundRadius && topRadius == rhs.topRadius &&
        rayleighScaleHeight == rhs.rayleighScaleHeight && rayleighBaseScatteringCoeff == rhs.rayleighBaseScatteringCoeff &&
        mieScaleHeight == rhs.mieScaleHeight && mieBaseScatteringCoeff == rhs.mieBaseScatteringCoeff && mieSingleScatteringAlbedo == rhs.mieSingleScatteringAlbedo &&
        ozoneLayerCenterHeight == rhs.ozoneLayerCenterHeight && ozoneLayerHalfWidth == rhs.ozoneLayerHalfWidth && ozoneBaseAbsorptionCoeff == rhs.ozoneBaseAbsorptionCoeff;
}

bool AtmosphereSettings::HasSameMultipleScatteringSettings(const AtmosphereSettings &rhs) const {
    return HasSameTransmittanceSettings(rhs) && groundAlbedo == rhs.groundAlbedo;
}
