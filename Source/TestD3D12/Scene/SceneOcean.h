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

#include "TimeOfDay.h"
#include "Scene/Scene.h"
#include "Scene/GameObject.h"
#include "Scene/GameLight.h"
#include "Render/Frontend/OceanSurface.h"

class Material;
class Mesh;
class Texture;

namespace BE1 {
    class Collider;
    class PhysRigidBody;
}

class SceneOcean : public Scene {
public:
    void                        Init(RenderWorld *renderWorld, BE1::PhysicsWorld *physicsWorld) override;
    void                        Shutdown() override;

    void                        Update(uint64_t elapsedUsec) override;
    float                       GetMinCameraFarDistance(const BE1::Vec3 &) const override { return BE1::KmToUnit(60.0f); }

#ifdef ENABLE_IMGUI
    void                        BuildImGui() override;
#endif

private:
#ifdef ENABLE_IMGUI
    void                        BuildImGuiOcean();
    void                        BuildImGuiSkyAtmosphere();
    void                        BuildImGuiTimeOfDay();
    void                        BuildImGuiDirectionalLight(const char *label, GameLight &light);
#endif
    static constexpr uint32_t   BuoyantShapeCount = 4;
    static constexpr uint32_t   BuoyantVariantsPerShape = 3;
    static constexpr uint32_t   BuoyantObjectCount = BuoyantShapeCount * BuoyantVariantsPerShape;

    struct BuoyantObject {
        GameObject              gameObject;
        BE1::Vec3               scale;
        BE1::Collider *         collider = nullptr;
        BE1::PhysRigidBody *    rigidBody = nullptr;
    };

    void                        ApplyTimeOfDay();
    void                        DrawBuoyancyPontoons() const;

    RenderWorld *               renderWorld = nullptr;
    SharedPtr<Mesh>             buoyantMeshes[BuoyantShapeCount];
    SharedPtr<Material>         buoyantMaterials[BuoyantObjectCount];
    BuoyantObject               buoyantObjects[BuoyantObjectCount];
    OceanSurface::Desc          oceanDesc;
    TimeOfDay                   timeOfDay;
    uint64_t                    previousUpdateUsec = UINT64_MAX;
    GameLight                   sunLight;
    GameLight                   moonLight;
    bool                        showPontoons = false;
    bool                        oceanAdded = false;
    bool                        envLightAdded = false;

#ifdef ENABLE_IMGUI
    SharedPtr<Texture>          disabledNightSkyTexture;
    float                       envLightRotation = 0.0f;
#endif
};
