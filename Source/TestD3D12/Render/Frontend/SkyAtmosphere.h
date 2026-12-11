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

#include "Render/Atmosphere/AtmosphereTransmittanceLUT.h"
#include "Render/Atmosphere/AtmosphereMultipleScatteringLUT.h"
#include "Render/Atmosphere/AtmosphereSkyViewLUT.h"

class RenderWorld;

class SkyAtmosphere {
    friend class RenderWorld;

public:
    struct Desc {
        bool                                enabled = true;
        AtmosphereSettings                  atmosphere;             ///< Atmosphere 설정.
        AtmosphereTransmittanceLUT::LUTSettings transmittanceLUT;   ///< Transmittance LUT 설정.
        AtmosphereMultipleScatteringLUT::LUTSettings multipleScatteringLUT; ///< Multiple Scattering LUT 설정.
        AtmosphereSkyViewLUT::LUTSettings   skyViewLUT;             ///< SkyView LUT 설정.

        BE1::Vec3                           planetCenter;           ///< 행성 중심의 월드 위치.
        float                               sunDiskAngularRadius = 0.004675f; ///< 관측점에서 본 태양 원반의 각반경 (rad).
        float                               sunDiskExposureEV = 0.0f; ///< 태양 원반 휘도의 EV 보정. +1 EV 는 휘도 2배.
        float                               moonDiskAngularRadius = 0.00452f; ///< 관측점에서 본 달 원반의 각반경 (rad).
        float                               moonDiskExposureEV = -4.0f; ///< 달 원반 휘도의 EV 보정.
        bool                                drawSunDisk = true;     ///< Sun disk 를 그릴지 여부.
        bool                                drawMoonDisk = true;    ///< Moon disk 를 그릴지 여부.
        bool                                applyToDirectionalLight = true; ///< 표면과 fog 의 천체 광원에 대기 투과율을 적용한다.

        Desc();

        bool                                IsValid() const;        ///< 입력 설정을 검증한다. 켜진 원반의 각반경과 EV 유한성을 확인한다.

        bool                                operator==(const Desc &rhs) const;

                                            // 태양과 달 원반의 표시/크기/노출과 surface/fog 직사광 보정을 제외한 대기 산란 설정을 비교한다.
        bool                                HasSameScatteringSettings(const Desc &rhs) const;

    };

    const Desc &                            GetDesc() const { return desc; }

    uint64_t                                GetRevision() const { return revision; }

    const SharedPtr<AtmosphereTransmittanceLUT> &GetTransmittanceLUT() const { return transmittanceLUT; }
    const SharedPtr<AtmosphereMultipleScatteringLUT> &GetMultipleScatteringLUT() const { return multipleScatteringLUT; }

                                            // 카메라와 행성 중심으로부터 보정 반지름 (km) 과 월드 공간 단위 up 을 구한다.
    bool                                    GetView(const BE1::Vec3 &cameraPos, float &outViewRadius, float3 &outPlanetUp) const;

private:
    struct DiskParams {
        float                               chordRadius;        // 단위 구에서 원반 중심과 가장자리를 잇는 현의 길이. 2 * sin(angularRadius/2).
        float                               luminanceScale;     // 광원의 조도 (lux) 를 노출 보정된 원반 휘도 (cd/m²) 로 환산하는 계수.
    };

    static void                             ComputeDiskParams(float angularRadius, float exposureEV, DiskParams &out);

    bool                                    Update(const Desc &desc);

    Desc                                    desc;
    DiskParams                              diskParams[AtmosphereMaxLights] = {};
    uint64_t                                revision = 0;
    SharedPtr<AtmosphereTransmittanceLUT>   transmittanceLUT;
    SharedPtr<AtmosphereMultipleScatteringLUT> multipleScatteringLUT;
};
