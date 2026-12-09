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

        BE1::Vec3                           planetCenter;           ///< 행성 중심 위치.
        float                               sunAngularRadius = 0.004675f; ///< 관측 위치의 단위 구면에 투영된 태양 원반의 반지름 (rad)
        bool                                drawSunDisk = true;     ///< Sun disk 를 그릴지 여부.
        bool                                applyToDirectionalLight = true; ///< 표면과 fog 의 태양광에 대기 투과율을 적용한다.

        Desc();

        bool                                IsValid() const;

        bool                                operator==(const Desc &rhs) const;

                                            // 태양 원반의 표시/크기와 surface/fog 직사광 보정을 제외한 대기 산란 설정을 비교한다.
        bool                                HasSameScatteringSettings(const Desc &rhs) const;

    };

    const Desc &                            GetDesc() const { return desc; }

    uint64_t                                GetRevision() const { return revision; }

    const SharedPtr<AtmosphereTransmittanceLUT> &GetTransmittanceLUT() const { return transmittanceLUT; }
    const SharedPtr<AtmosphereMultipleScatteringLUT> &GetMultipleScatteringLUT() const { return multipleScatteringLUT; }

                                            // 카메라 위치와 태양 방향으로부터 sky-view LUT 를 조회할 수 있는 뷰 정보를 계산한다.
                                            // outViewRadius: 최소 고도 0.01 km 로 보정된 관측 위치에서 행성 중심까지의 거리 (km).
                                            // outPlanetUp: 관측 위치의 행성 바깥쪽 월드 공간 단위 방향.
                                            // outSunZenithCosine: 관측 위치의 행성 바깥쪽 수직 방향과 태양 방향의 내적.
    bool                                    GetView(const BE1::Vec3 &cameraPos, const BE1::Vec3 &sunDir, float &outViewRadius, float3 &outPlanetUp, float &outSunZenithCosine) const;

private:
    void                                    Update(const Desc &desc);

    Desc                                    desc;
    uint64_t                                revision = 0;
    SharedPtr<AtmosphereTransmittanceLUT>   transmittanceLUT;
    SharedPtr<AtmosphereMultipleScatteringLUT> multipleScatteringLUT;
};
