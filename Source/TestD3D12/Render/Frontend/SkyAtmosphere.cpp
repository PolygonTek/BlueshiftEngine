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
#include "SkyAtmosphere.h"

// 메인 스레드에서 등록/갱신한다. 제거 후 재등록에도 버전을 재사용하지 않는다.
static uint64_t skyAtmosphereRevision = 0;

SkyAtmosphere::Desc::Desc() :
    planetCenter(0.0f, 0.0f, -BE1::KmToUnit(atmosphere.groundRadius)) {
}

bool SkyAtmosphere::Desc::IsValid() const {
    return AtmosphereTransmittanceLUT::ValidateSettings(atmosphere, transmittanceLUT) &&
        AtmosphereMultipleScatteringLUT::ValidateSettings(atmosphere, multipleScatteringLUT) &&
        AtmosphereSkyViewLUT::ValidateSettings(atmosphere, skyViewLUT) &&
        (!drawSunDisk || (sunDiskAngularRadius > 0.0f && sunDiskAngularRadius < BE1::Math::HalfPi && std::isfinite(sunDiskExposureEV))) &&
        (!drawMoonDisk || (moonDiskAngularRadius > 0.0f && moonDiskAngularRadius < BE1::Math::HalfPi && std::isfinite(moonDiskExposureEV)));
}

bool SkyAtmosphere::Desc::operator==(const Desc &rhs) const {
    return HasSameScatteringSettings(rhs) &&
        drawSunDisk == rhs.drawSunDisk && drawMoonDisk == rhs.drawMoonDisk &&
        sunDiskAngularRadius == rhs.sunDiskAngularRadius &&
        sunDiskExposureEV == rhs.sunDiskExposureEV &&
        moonDiskAngularRadius == rhs.moonDiskAngularRadius &&
        moonDiskExposureEV == rhs.moonDiskExposureEV &&
        applyToDirectionalLight == rhs.applyToDirectionalLight;
}

bool SkyAtmosphere::Desc::HasSameScatteringSettings(const Desc &rhs) const {
    return enabled == rhs.enabled &&
        atmosphere == rhs.atmosphere &&
        transmittanceLUT == rhs.transmittanceLUT &&
        multipleScatteringLUT == rhs.multipleScatteringLUT &&
        skyViewLUT == rhs.skyViewLUT &&
        planetCenter == rhs.planetCenter;
}

bool SkyAtmosphere::GetView(const BE1::Vec3 &cameraPos, float &outViewRadius, float3 &outPlanetUp) const {
    // 큰 행성 중심 좌표와 카메라 좌표를 먼저 float 로 빼면 낮은 고도의 정밀도가 손실되므로 double 을 사용한다.
    constexpr double kmPerUnit = BE1::UnitToKm(1.0);
    const double x = (double(cameraPos.x) - desc.planetCenter.x) * kmPerUnit;
    const double y = (double(cameraPos.y) - desc.planetCenter.y) * kmPerUnit;
    const double z = (double(cameraPos.z) - desc.planetCenter.z) * kmPerUnit;
    const double r = std::sqrt(x * x + y * y + z * z);
    if (r <= 0.0 || r >= desc.atmosphere.topRadius) {
        return false;
    }

    const double invR = 1.0 / r;

    // groundRadius 아래에서도 하늘이 유지되도록 대기 계산용 반지름을 최소 고도 0.01 km 로 보정한다.
    // 행성 중심에서의 방향을 보존하고 LUT 와 하늘 셰이더에 같은 보정 반지름을 전달한다.
    const double viewR = BE1::Max(r, double(desc.atmosphere.groundRadius) + 0.01);

    outViewRadius = float(viewR);
    outPlanetUp = float3(float(x * invR), float(y * invR), float(z * invR));
    return outViewRadius >= desc.atmosphere.groundRadius && outViewRadius < desc.atmosphere.topRadius;
}

void SkyAtmosphere::ComputeDiskParams(float angularRadius, float exposureEV, DiskParams &out) {
    // 단위 구에서 원반 중심과 가장자리 사이의 현 길이.
    out.chordRadius = 2.0f * BE1::Math::Sin(angularRadius * 0.5f);

    // 원반의 luminance L 이 균일할 때, L * cos(theta) 를 원반의 입체각에 대해 적분하면,
    // 원반을 정면으로 향한 면의 illuminance E = \int_{disk} L cos(theta) dOmega = L * pi * sin(angularRadius)^2
    // L = E / (pi * sin(angularRadius)^2) = E * sunLuminanceScale
    const double sinRadius = BE1::Math::Sin(static_cast<double>(angularRadius));
    const double luminanceScale = BE1::Math::Exp2(static_cast<double>(exposureEV)) / (BE1::Math::DoublePi * sinRadius * sinRadius);

    out.luminanceScale = static_cast<float>(BE1::Min(luminanceScale, static_cast<double>(FLT_MAX)));
}

bool SkyAtmosphere::Update(const Desc &src) {
    assert(BE1::Engine::IsInMainThread());

    if (revision != 0 && desc == src) {
        return true;
    }

    if (!src.IsValid()) {
        return false;
    }

    DiskParams sun{}, moon{};
    if (src.drawSunDisk) {
        ComputeDiskParams(src.sunDiskAngularRadius, src.sunDiskExposureEV, sun);
    }
    if (src.drawMoonDisk) {
        ComputeDiskParams(src.moonDiskAngularRadius, src.moonDiskExposureEV, moon);
    }

    desc = src;
    diskParams[AtmosphereSunIndex] = sun;
    diskParams[AtmosphereMoonIndex] = moon;
    revision = ++skyAtmosphereRevision;

    if (!transmittanceLUT) {
        transmittanceLUT = MakeShared<AtmosphereTransmittanceLUT>();
    }

    if (!multipleScatteringLUT) {
        multipleScatteringLUT = MakeShared<AtmosphereMultipleScatteringLUT>();
    }
    return true;
}
