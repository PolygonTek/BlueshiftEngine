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
static uint64_t transmittanceRevisionCounter = 0;

SkyAtmosphere::Desc::Desc() :
    planetCenter(0.0f, 0.0f, -BE1::KmToUnit(atmosphere.groundRadius)) {
}

bool SkyAtmosphere::Desc::IsValid() const {
    return atmosphere.IsValid() &&
        apStartDistance >= 0.0f && apOpticalDepthScale >= 0.0f &&
        sunDiskAngularRadius > 0.0f && sunDiskAngularRadius < BE1::Math::HalfPi &&
        moonDiskAngularRadius > 0.0f && moonDiskAngularRadius < BE1::Math::HalfPi;
}

bool SkyAtmosphere::Desc::operator==(const Desc &rhs) const {
    return HasSameScatteringSettings(rhs) &&
        HasSameHorizonSettings(rhs) &&
        HasSameSunDiskSettings(rhs) &&
        HasSameMoonDiskSettings(rhs) &&
        applyToDirectionalLight == rhs.applyToDirectionalLight &&
        HasSameAerialPerspectiveSettings(rhs) &&
        HasSameNightSkySettings(rhs);
}

bool SkyAtmosphere::Desc::HasSameScatteringSettings(const Desc &rhs) const {
    // 하늘과 Sky Light 에 영향을 주지 않는 직사광 보정과 표면의 AP 설정은 제외한다.
    return enabled == rhs.enabled && atmosphere == rhs.atmosphere && sunMSEnabled == rhs.sunMSEnabled && planetCenter == rhs.planetCenter;
}

bool SkyAtmosphere::Desc::HasSameHorizonSettings(const Desc &rhs) const {
    return extendSkyBelowHorizon == rhs.extendSkyBelowHorizon && horizonExtensionAngle == rhs.horizonExtensionAngle && horizonFadeEndAngle == rhs.horizonFadeEndAngle;
}

bool SkyAtmosphere::Desc::HasSameAerialPerspectiveSettings(const Desc &rhs) const {
    return apEnabled == rhs.apEnabled && apStartDistance == rhs.apStartDistance && apOpticalDepthScale == rhs.apOpticalDepthScale;
}

bool SkyAtmosphere::Desc::HasSameSunDiskSettings(const Desc &rhs) const {
    return drawSunDisk == rhs.drawSunDisk && sunDiskAngularRadius == rhs.sunDiskAngularRadius && sunDiskExposureEV == rhs.sunDiskExposureEV;
}

bool SkyAtmosphere::Desc::HasSameMoonDiskSettings(const Desc &rhs) const {
    return drawMoonDisk == rhs.drawMoonDisk && moonDiskAngularRadius == rhs.moonDiskAngularRadius && moonDiskExposureEV == rhs.moonDiskExposureEV;
}

bool SkyAtmosphere::Desc::HasSameNightSkySettings(const Desc &rhs) const {
    return nightSkyEnabled == rhs.nightSkyEnabled && nightSkyTexture == rhs.nightSkyTexture && nightSkyAxis == rhs.nightSkyAxis && nightSkyExposureEV == rhs.nightSkyExposureEV;
}

bool SkyAtmosphere::GetView(const BE1::Vec3 &cameraPos, float &outViewRadius, float3 &outPlanetUp) const {
    // 큰 행성 중심 좌표와 카메라 좌표를 먼저 float 로 빼면 낮은 고도의 정밀도가 손실되므로 double 을 사용한다.
    const double x = double(cameraPos.x) - desc.planetCenter.x;
    const double y = double(cameraPos.y) - desc.planetCenter.y;
    const double z = double(cameraPos.z) - desc.planetCenter.z;
    const double r = BE1::Math::Sqrt(x * x + y * y + z * z);
    if (r <= 0.0) {
        return false;
    }

    const double invR = 1.0 / r;

    // 카메라 위치가 groundRadius 아래라도 하늘이 유지되도록 대기 계산용 반지름을 최소 고도 0.01 km 로 보정한다.
    const double viewR = BE1::Max(BE1::UnitToKm(r), double(desc.atmosphere.groundRadius) + 0.01);

    outViewRadius = float(viewR);
    outPlanetUp = float3(float(x * invR), float(y * invR), float(z * invR));
    return true;
}

void SkyAtmosphere::ComputeAtmosphereCommonParams(const AtmosphereSettings &settings, AtmosphereCommonParams &out) {
    const float atmosphereHeight = settings.topRadius - settings.groundRadius;

    out.groundRadius = settings.groundRadius;
    out.topRadius = settings.topRadius;
    out.atmosphereHeightRcp = 1.0f / atmosphereHeight;
    out.topHorizonDistance = BE1::Math::Sqrt(atmosphereHeight * (settings.topRadius + settings.groundRadius));

    out.rayleighScaleHeightRcp = 1.0f / settings.rayleighScaleHeight;
    out.rayleighBaseExtinctionCoeff = float3(settings.rayleighScatteringColor * settings.rayleighScatteringScale);

    // 다중 산란, SkyView, AP 에서 재사용할 Mie 산란 계수와 소멸 계수를 함께 구한다.
    const BE1::Vec3 mieScattering = settings.mieScatteringColor * settings.mieScatteringScale;
    const BE1::Vec3 mieAbsorption = settings.mieAbsorptionColor * settings.mieAbsorptionScale;

    out.mieScaleHeightRcp = 1.0f / settings.mieScaleHeight;
    out.mieBaseScatteringCoeff = float3(mieScattering);
    out.mieBaseExtinctionCoeff = float3(mieScattering + mieAbsorption);

    out.ozoneLayerCenterHeight = settings.ozoneLayerCenterHeight;
    out.ozoneBaseAbsorptionCoeff = float3(settings.ozoneAbsorptionColor * settings.ozoneAbsorptionScale);
    out.ozoneLayerHalfWidthRcp = 1.0f / settings.ozoneLayerHalfWidth;
}

void SkyAtmosphere::ComputeDiskParams(float angularRadius, float exposureEV, bool drawDisk, DiskParams &out) {
    const double sinAngularRadius = BE1::Math::Sin(static_cast<double>(angularRadius));
    out.sinAngularRadius = static_cast<float>(sinAngularRadius);

    if (!drawDisk) {
        out.chordRadius = 0.0f;
        out.illuminanceToLuminanceScale = 0.0f;
        return;
    }

    // 원반 중심과 가장자리 사이를 잇는 현 길이.
    out.chordRadius = 2.0f * BE1::Math::Sin(angularRadius * 0.5f);

    // 원반에서 오는 luminance L 이 균일할 때, 원반을 정면으로 향하는 면에서의 illuminance 는
    // E = \int_{disk} L cos(theta) dOmega = L * pi * sin(angularRadius)^2
    // L = E / (pi * sin(angularRadius)^2) = E / projectedSolidAngle
    const double projectedSolidAngle = BE1::Math::DoublePi * sinAngularRadius * sinAngularRadius;

    // illuminance 를 노출 보정된 luminance 로 변환하는 계수
    const double illuminanceToLuminanceScale = BE1::Math::Exp2(static_cast<double>(exposureEV)) / projectedSolidAngle;

    out.illuminanceToLuminanceScale = static_cast<float>(BE1::Min(illuminanceToLuminanceScale, static_cast<double>(FLT_MAX)));
}

bool SkyAtmosphere::Update(const Desc &src) {
    assert(BE1::Engine::IsInMainThread());

    const bool firstUpdate = transmittanceRevision == 0;
    const bool horizonChanged = !desc.HasSameHorizonSettings(src);
    const bool sunDiskChanged = firstUpdate || !desc.HasSameSunDiskSettings(src);
    const bool moonDiskChanged = firstUpdate || !desc.HasSameMoonDiskSettings(src);
    const bool nightSkyAxisChanged = desc.nightSkyAxis != src.nightSkyAxis;
    const bool nightSkyExposureChanged = firstUpdate || desc.nightSkyExposureEV != src.nightSkyExposureEV;
    const bool nightSkyChanged = desc.nightSkyEnabled != src.nightSkyEnabled || desc.nightSkyTexture != src.nightSkyTexture || nightSkyAxisChanged || nightSkyExposureChanged;

    if (!horizonChanged && !sunDiskChanged && !moonDiskChanged && !nightSkyChanged &&
        desc.applyToDirectionalLight == src.applyToDirectionalLight && desc.HasSameAerialPerspectiveSettings(src) &&
        desc.HasSameScatteringSettings(src)) {
        return true;
    }

    if (!src.IsValid()) {
        return false;
    }

    if (horizonChanged) {
        if (src.extendSkyBelowHorizon) {
            // 모든 뷰에서 -dot(planetUp, viewDir) 과 비교할 페이드 경계값을 미리 구한다.
            constexpr float minWidth = Desc::MinHorizonFadeWidth;
            const float start = BE1::Clamp(src.horizonExtensionAngle, 0.0f, 90.0f - minWidth);
            const float end = BE1::Clamp(src.horizonFadeEndAngle, start + minWidth, 90.0f);
            horizonFadeSin = float2(BE1::Math::Sin(DEG2RAD(start)), BE1::Math::Sin(DEG2RAD(end)));
        } else {
            horizonFadeSin = float2(0.0f, 0.0f);
        }
    }

    if (sunDiskChanged) {
        ComputeDiskParams(src.sunDiskAngularRadius, src.sunDiskExposureEV, src.drawSunDisk, diskParams[AtmosphereLightIndex::Sun]);
    }

    if (moonDiskChanged) {
        ComputeDiskParams(src.moonDiskAngularRadius, src.moonDiskExposureEV, src.drawMoonDisk, diskParams[AtmosphereLightIndex::Moon]);
    }

    if (nightSkyAxisChanged) {
        nightSkyParams.worldToLocalMatrix = src.nightSkyAxis.Transpose();
    }

    if (nightSkyExposureChanged) {
        nightSkyParams.luminanceScale = BE1::Min(BE1::Math::Exp2(src.nightSkyExposureEV), FLT_MAX);
    }

    // 최초 등록 시 또는 투과율 관련 대기 설정이 변경된 경우 공통 대기 셰이더 상수를 갱신한다.
    if (firstUpdate || !desc.atmosphere.HasSameTransmittanceSettings(src.atmosphere)) {
        ComputeAtmosphereCommonParams(src.atmosphere, atmosphereParams);
        transmittanceRevision = ++transmittanceRevisionCounter;
    }

    desc = src;

    if (!transmittanceLUT) {
        transmittanceLUT = MakeShared<AtmosphereTransmittanceLUT>();
    }

    if (!multipleScatteringLUT) {
        multipleScatteringLUT = MakeShared<AtmosphereMultipleScatteringLUT>();
    }

    return true;
}
