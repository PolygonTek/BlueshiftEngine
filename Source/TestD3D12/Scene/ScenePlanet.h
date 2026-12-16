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

#include "Scene/Scene.h"
#include "Scene/GameLight.h"
#include "Render/Frontend/SkyAtmosphere.h"

class ScenePlanet : public Scene {
public:
    void                        Init(RenderWorld *renderWorld, BE1::PhysicsWorld *physicsWorld) override;
    void                        Shutdown() override;
    void                        Update(uint64_t) override {}

#ifdef ENABLE_IMGUI
    void                        BuildImGui() override;
#endif

private:
    void                        UpdateAtmosphereProfile();
    void                        UpdateSunDirection();

    RenderWorld *               renderWorld = nullptr;
    SkyAtmosphere::Desc         skyDesc;
    float                       profileHeightPercent = 10.0f;   // 행성 반지름 대비 대기 밀도 분포 높이 (%)
    float                       rayleighStrength = 1.0f;
    float                       mieStrength = 1.0f;
    float                       ozoneStrength = 1.0f;

    GameLight                   sunLight;
    float                       sunAzimuth = 120.0f;
    float                       sunElevation = 25.0f;
};
