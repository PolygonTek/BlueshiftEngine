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

#include "Math/Matrix3.h"
#include "Shaders/Atmosphere/AtmosphereInterop.h"
#include "Render/Atmosphere/AtmosphereSettings.h"
#include "Render/Atmosphere/AtmosphereTransmittanceLUT.h"
#include "Render/Atmosphere/AtmosphereMultipleScatteringLUT.h"

class Texture;
class RenderWorld;

class SkyAtmosphere {
    friend class RenderWorld;

public:
    struct Desc {
        static constexpr float              MinHorizonFadeWidth = 0.1f;         ///< 페이드 시작과 끝의 최소 각도 차이 (도).

        bool                                enabled = true;
        AtmosphereSettings                  atmosphere;                         ///< Atmosphere 설정.
        BE1::Vec3                           planetCenter;                       ///< 행성 중심의 월드 위치.
        bool                                sunMSEnabled = true;                ///< SkyView 와 AP 계산에 태양광의 다중 산란을 포함한다.
        bool                                applyToDirectionalLight = true;     ///< surface 와 fog 의 천체 광원에 대기 투과율을 적용한다.

        bool                                extendSkyBelowHorizon = false;      ///< 수평선 아래에 같은 방위각의 하늘을 비춘다.
        float                               horizonExtensionAngle = 0.0f;       ///< 수평선 아래로 하늘만 연장할 각도.
        float                               horizonFadeEndAngle = 90.0f;        ///< 원래 하반구 휘도로 완전히 돌아갈 각도.

        bool                                apEnabled = true;                   ///< 카메라에서 표면까지의 대기 산란과 감쇠를 적용한다.
        float                               apStartDistance = 0.0f;             ///< 카메라에서 AP 적분을 시작하는 지점까지의 광선 거리 (m).
        float                               apOpticalDepthScale = 1.0f;         ///< AP 적분에 사용하는 광학적 거리 배율. 0 이면 AP 를 생략한다.

        float                               sunDiskAngularRadius = 0.004675f;   ///< 관측점에서 본 태양 원반의 각반경 (rad).
        float                               sunDiskExposureEV = -3.0f;          ///< 태양 원반 휘도의 EV 보정. +1 EV 는 휘도 2배.
        float                               moonDiskAngularRadius = 0.00452f;   ///< 관측점에서 본 달 원반의 각반경 (rad).
        float                               moonDiskExposureEV = -3.0f;         ///< 달 원반 휘도의 EV 보정.
        bool                                drawSunDisk = true;                 ///< Sun disk 를 그릴지 여부.
        bool                                drawMoonDisk = true;                ///< Moon disk 를 그릴지 여부.

        bool                                nightSkyEnabled = true;             ///< 밤하늘 텍스처를 그린다.
        SharedPtr<Texture>                  nightSkyTexture;
        BE1::Mat3                           nightSkyAxis = BE1::Mat3::identity; ///< 천구 로컬 방향을 월드 방향으로 변환하는 회전.
        float                               nightSkyExposureEV = -3.0f;         ///< 밤하늘 휘도의 EV 보정. +1 EV 는 휘도 2배.

        Desc();

        bool                                IsValid() const;

        bool                                operator==(const Desc &rhs) const;

        bool                                UsesNightSky() const { return enabled && nightSkyEnabled && nightSkyTexture != nullptr; }

        bool                                HasSameScatteringSettings(const Desc &rhs) const;
        bool                                HasSameHorizonSettings(const Desc &rhs) const;
        bool                                HasSameAerialPerspectiveSettings(const Desc &rhs) const;
        bool                                HasSameSunDiskSettings(const Desc &rhs) const;
        bool                                HasSameMoonDiskSettings(const Desc &rhs) const;
        bool                                HasSameNightSkySettings(const Desc &rhs) const;
    };

    const Desc &                            GetDesc() const { return desc; }

    const AtmosphereCommonParams &          GetAtmosphereParams() const { return atmosphereParams; }
    uint64_t                                GetTransmittanceRevision() const { return transmittanceRevision; }

    const SharedPtr<AtmosphereTransmittanceLUT> &GetTransmittanceLUT() const { return transmittanceLUT; }
    const SharedPtr<AtmosphereMultipleScatteringLUT> &GetMultipleScatteringLUT() const { return multipleScatteringLUT; }

                                            // 카메라 위치로부터 행성 중심으로부터의 거리 (km) 과 월드 공간 up 벡터를 구한다.
    bool                                    GetView(const BE1::Vec3 &cameraPos, float &outViewRadius, float3 &outPlanetUp) const;

private:
    struct DiskParams {
        float                               chordRadius;                        // 단위 구에서 원반 중심과 가장자리를 잇는 현의 길이.
        float                               illuminanceToLuminanceScale;        // 광원의 조도 (lux) 를 노출 보정된 원반 휘도 (cd/m^2) 로 환산하는 계수.
        float                               sinAngularRadius;                   // 원반 표시 여부와 무관하게 직사광의 지평선 가시율에 사용한다.
    };

    struct NightSkyParams {
        BE1::Mat3                           worldToLocalMatrix = BE1::Mat3::identity;
        float                               luminanceScale = 1.0f;
    };

    static void                             ComputeAtmosphereCommonParams(const AtmosphereSettings &atmosphere, AtmosphereCommonParams &out);
    static void                             ComputeDiskParams(float angularRadius, float exposureEV, bool drawDisk, DiskParams &out);

    bool                                    Update(const Desc &desc);

    Desc                                    desc;
    AtmosphereCommonParams                  atmosphereParams = {};
    float2                                  horizonFadeSin = float2(0.0f, 0.0f);
    DiskParams                              diskParams[AtmosphereMaxLights] = {};
    NightSkyParams                          nightSkyParams;
    uint64_t                                transmittanceRevision = 0;  // 최초 등록 시와 투과율에 영향을 주는 대기 설정 변경 시 갱신된다.
    SharedPtr<AtmosphereTransmittanceLUT>   transmittanceLUT;
    SharedPtr<AtmosphereMultipleScatteringLUT> multipleScatteringLUT;
};
