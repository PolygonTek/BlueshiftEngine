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

#ifdef ENABLE_IMGUI
    void                        BuildImGui() override;
#endif

private:
#ifdef ENABLE_IMGUI
    void                        BuildImGuiSkyAtmosphere();
    void                        BuildImGuiDirectionalLight(const char *label, GameLight &light, float &azimuth, float &elevation);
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

    void                        DrawBuoyancyPontoons() const;

    RenderWorld *               renderWorld = nullptr;
    SharedPtr<Mesh>             buoyantMeshes[BuoyantShapeCount];
    SharedPtr<Material>         buoyantMaterials[BuoyantObjectCount];
    BuoyantObject               buoyantObjects[BuoyantObjectCount];
    OceanSurface::Desc          oceanDesc;
    GameLight                   sunLight;
    GameLight                   moonLight;
    float                       sunAzimuth = 190.0f;
    float                       sunElevation = 48.0f;
    float                       moonAzimuth = 140.0f;
    float                       moonElevation = 15.0f;
    bool                        showPontoons = false;
    bool                        oceanAdded = false;
    bool                        envLightAdded = false;

#ifdef ENABLE_IMGUI
    SharedPtr<Texture>          disabledNightSkyTexture;
    BE1::Angles                 nightSkyAngles = BE1::Angles::zero;
    float                       envLightRotation = 0.0f;
#endif
};
