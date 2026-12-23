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

#include "Render/Frontend/RenderLight.h"

class RenderWorld;

class GameLight {
public:
    bool                        SetEnabled(RenderWorld *renderWorld, bool enabled);

    RenderLight::Type           type = RenderLight::Type::Point;
    RenderLight::AtmosphereRole atmosphereRole = RenderLight::AtmosphereRole::None;
    RenderLight::Flag           flags = RenderLight::Flag::None;
    uint8_t                     layer = 0;
    BE1::Vec3                   origin = BE1::Vec3::origin;
    BE1::Mat3                   axis = BE1::Mat3::identity;
    float                       range = 1.0f;                       // Point/Spot 거리 감쇠 반경 (meter)
    float                       innerConeAngle = 30.0f;             // Spot 중심축에서 잰 반각 (degree)
    float                       outerConeAngle = 45.0f;             // Spot 중심축에서 잰 반각 (degree)
    float                       zNear = 0.01f;
    float                       shadowConstantBias = 1.0f;
    float                       shadowNormalBias = 5.0f;
    BE1::Color3                 linearColor = BE1::Color3::white;   // Linear RGB 색상. 휘도 정규화하며 검정색은 발광하지 않는다.
    float                       intensity = 1.0f;                   // Directional: 수직 입사면 조도 (lux), Point/Spot: 광도 (cd). Spot 은 inner cone 기준.
    float                       fogScatteringIntensity = 1.0f;      // 안개에 산란되는 이 광원의 직사광 배율.
    int                         renderLightHandle = -1;
};
