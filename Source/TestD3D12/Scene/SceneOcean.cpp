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
#include "Profiler.h"
#include "App.h"
#include "Math/OBB.h"
#include "Physics/Physics.h"
#include "Render/RenderSystem.h"
#include "Render/Frontend/EnvironmentLight.h"
#include "Render/Frontend/HeightFog.h"
#include "Render/Frontend/RenderWorld.h"
#include "Render/Material/MaterialManager.h"
#include "Render/Mesh/MeshInstance.h"
#include "Render/Mesh/MeshManager.h"
#include "Render/Texture/TextureManager.h"
#include "Scene/SceneOcean.h"

#ifdef ENABLE_IMGUI
#include "imgui/imgui.h"
#endif

static SharedPtr<Material> CreateOceanLitMaterial(const char *name, const BE1::Color3 &color, float roughness) {
    // A previous render frame may still retain these materials when the scene is reopened.
    SharedPtr<Material> material = materialManager.FindMaterial(name);
    if (material) {
        return material;
    }

    char text[512];
    BE1::Str::snPrintf(text, sizeof(text),
        "{ shaderTemplate \"Source/TestD3D12/Shaders/Lit/Lit\" properties { "
        "_BASECOLOR \"0\" baseColorFactor \"%f %f %f 1\" "
        "_ROUGHNESS \"0\" roughnessFactor \"%f\" "
        "_METALLIC \"0\" metallicFactor \"0\" _NORMAL \"0\" } }",
        color.r, color.g, color.b, roughness);
    material = materialManager.AllocMaterial(name);
    if (!material->Create(text, nullptr)) {
        BE_WARNLOG("SceneOcean::Init: failed to create material '%s'", name);
        return materialManager.whiteLitMaterial;
    }
    return material;
}

void SceneOcean::Init(RenderWorld *renderWorld, BE1::PhysicsWorld *physicsWorld) {
    this->renderWorld = renderWorld;
    previousUpdateUsec = UINT64_MAX;

    EnvironmentLight::Desc envLightDesc;
    renderWorld->SetSkyboxMaterial(materialManager.GetMaterial("Source/TestD3D12/Materials/skybox.material"));
    renderWorld->SetSkyboxLighting(envLightDesc.linearColor, envLightDesc.intensity);
    renderWorld->SetSkyboxRotation(envLightDesc.axis);

    constexpr float initialCameraYaw = 100.0f;
    app.SetCameraPitchYaw(9.0f, initialCameraYaw);
    app.SetCameraDistance(80.0f);

    sunLight.type = RenderLight::Type::Directional;
    sunLight.atmosphereRole = RenderLight::AtmosphereRole::Sun;
    sunLight.flags = RenderLight::Flag::CastShadows | RenderLight::Flag::CastVolumetricShadows;
    sunLight.linearColor = BE1::Color3(1.0f, 0.891f, 0.860f);
    sunLight.intensity = 5.0f;
    sunLight.axis = timeOfDay.GetSunAxis();
    sunLight.SetEnabled(renderWorld, true);

    moonLight.type = RenderLight::Type::Directional;
    moonLight.atmosphereRole = RenderLight::AtmosphereRole::Moon;
    moonLight.flags = RenderLight::Flag::CastShadows | RenderLight::Flag::CastVolumetricShadows;
    moonLight.linearColor = BE1::Color3(1.0f, 0.764f, 0.589f);
    moonLight.intensity = 0.01f;
    moonLight.axis = timeOfDay.GetMoonAxis();
    moonLight.SetEnabled(renderWorld, true);

    SkyAtmosphere::Desc skyDesc;
    skyDesc.extendSkyBelowHorizon = true;
    skyDesc.horizonExtensionAngle = 20.0f;
    skyDesc.horizonFadeEndAngle = 60.0f;
    skyDesc.nightSkyTexture = textureManager.GetTexture("EngineTextures/NightSky/starmap_2020_8k.dds", Texture::Flag::HighQuality);
    skyDesc.nightSkyAxis = timeOfDay.GetNightSkyAxis();
    renderWorld->AddSkyAtmosphere(skyDesc);

    enum class BuoyantShape : uint32_t {
        Box,
        Sphere,
        Cylinder,
        Capsule
    };

    struct BuoyantObjectInitDesc {
        BuoyantShape shape;
        BE1::Vec3 position;
        BE1::Mat3 axis;
        BE1::Vec3 scale;
        float mass;
        float relativeDensity;
        float dragCoefficient;
    };

    static const BuoyantObjectInitDesc buoyantObjectInitDescs[BuoyantObjectCount] = {
        { BuoyantShape::Box, BE1::Vec3(-18.0f, -10.0f, 12.0f), BE1::Mat3::identity, BE1::Vec3(1.5f, 1.5f, 1.5f), 10.0f, 0.6f, 1.0f },
        { BuoyantShape::Box, BE1::Vec3(-18.0f,   0.0f, 12.0f), BE1::Angles(20.0f, 15.0f, 25.0f).ToMat3(), BE1::Vec3(2.25f, 1.0f, 0.75f), 10.0f, 0.6f, 1.0f },
        { BuoyantShape::Box, BE1::Vec3(-18.0f,  10.0f, 12.0f), BE1::Angles(-15.0f, 30.0f, -35.0f).ToMat3(), BE1::Vec3(1.0f, 2.0f, 1.0f), 10.0f, 0.6f, 1.0f },

        { BuoyantShape::Sphere,  BE1::Vec3( -6.0f, -10.0f, 12.0f), BE1::Angles(15.0f, 0.0f, 20.0f).ToMat3(), BE1::Vec3(1.0f), 10.0f, 0.6f, 1.0f },
        { BuoyantShape::Sphere,  BE1::Vec3( -6.0f,   0.0f, 12.0f), BE1::Angles(-20.0f, 35.0f, 10.0f).ToMat3(), BE1::Vec3(1.5f), 10.0f, 0.6f, 1.0f },
        { BuoyantShape::Sphere,  BE1::Vec3( -6.0f,  10.0f, 12.0f), BE1::Angles(30.0f, -25.0f, 40.0f).ToMat3(), BE1::Vec3(2.0f), 10.0f, 0.6f, 1.0f },

        { BuoyantShape::Cylinder, BE1::Vec3(6.0f, -10.0f, 12.0f), BE1::Mat3::identity, BE1::Vec3(1.25f, 1.25f, 0.5f), 10.0f, 0.6f, 1.0f },
        { BuoyantShape::Cylinder, BE1::Vec3(6.0f,   0.0f, 12.0f), BE1::Angles(35.0f, 10.0f, 15.0f).ToMat3(), BE1::Vec3(1.0f, 1.0f, 1.0f), 10.0f, 0.6f, 1.0f },
        { BuoyantShape::Cylinder, BE1::Vec3(6.0f,  10.0f, 12.0f), BE1::Angles(-20.0f, 55.0f, -30.0f).ToMat3(), BE1::Vec3(1.5f, 1.5f, 0.375f), 10.0f, 0.6f, 1.0f },

        { BuoyantShape::Capsule, BE1::Vec3(18.0f, -10.0f, 12.0f), BE1::Mat3::identity, BE1::Vec3(1.0f), 100.0f, 0.6f, 1.0f },
        { BuoyantShape::Capsule, BE1::Vec3(18.0f,   0.0f, 12.0f), BE1::Angles(40.0f, 20.0f, -15.0f).ToMat3(), BE1::Vec3(1.25f), 10.0f, 0.6f, 1.0f },
        { BuoyantShape::Capsule, BE1::Vec3(18.0f,  10.0f, 12.0f), BE1::Angles(-30.0f, 50.0f, 25.0f).ToMat3(), BE1::Vec3(1.5f), 10.0f, 0.6f, 1.0f }
    };

    buoyantMeshes[static_cast<uint32_t>(BuoyantShape::Box)] = meshManager.GetMesh("_defaultBoxMesh");
    buoyantMeshes[static_cast<uint32_t>(BuoyantShape::Sphere)] = meshManager.GetMesh("_defaultSphereMesh");
    buoyantMeshes[static_cast<uint32_t>(BuoyantShape::Cylinder)] = meshManager.GetMesh("_defaultCylinderMesh");
    buoyantMeshes[static_cast<uint32_t>(BuoyantShape::Capsule)] = meshManager.GetMesh("_defaultCapsuleMesh");

    static const BE1::Color3 colors[BuoyantObjectCount] = {
        { 0.95f, 0.03f, 0.06f }, { 0.95f, 0.3f, 0.03f }, { 0.95f, 0.8f, 0.03f },
        { 0.02f, 0.65f, 0.2f }, { 0.03f, 0.75f, 0.5f }, { 0.03f, 0.65f, 0.85f },
        { 0.04f, 0.15f, 0.95f }, { 0.2f, 0.07f, 0.85f }, { 0.55f, 0.06f, 0.8f },
        { 0.9f, 0.04f, 0.5f }, { 0.95f, 0.3f, 0.3f }, { 0.8f, 0.8f, 0.8f }
    };

    for (uint32_t objectIndex = 0; objectIndex < BuoyantObjectCount; ++objectIndex) {
        const BuoyantObjectInitDesc &initDesc = buoyantObjectInitDescs[objectIndex];
        const SharedPtr<Mesh> &mesh = buoyantMeshes[static_cast<uint32_t>(initDesc.shape)];
        char materialName[64];
        BE1::Str::snPrintf(materialName, sizeof(materialName), "_oceanBuoyantMaterial%u", objectIndex);
        buoyantMaterials[objectIndex] = CreateOceanLitMaterial(materialName, colors[objectIndex], 0.1f);

        BuoyantObject &object = buoyantObjects[objectIndex];
        object.scale = initDesc.scale;
        object.gameObject.worldMatrix.SetTRS(initDesc.position, initDesc.axis, initDesc.scale);

        RenderObject::Desc renderObjectDesc;
        renderObjectDesc.flags = RenderObject::Flag::CastShadows;
        renderObjectDesc.worldMatrix = object.gameObject.worldMatrix;
        renderObjectDesc.meshInstance = mesh->GetStaticInstance();
        renderObjectDesc.aabb = mesh->GetAABB();
        renderObjectDesc.materials.SetCount(1);
        renderObjectDesc.materials[0] = buoyantMaterials[objectIndex];
        object.gameObject.renderObjectHandle = renderWorld->AddRenderObject(renderObjectDesc);

        const BE1::AABB meshAABB = mesh->GetAABB();
        const BE1::Vec3 colliderCenter = meshAABB.Center() * initDesc.scale;
        const BE1::Vec3 meshExtents = meshAABB.Extents();

        object.collider = BE1::colliderManager.AllocUnnamedCollider();

        switch (initDesc.shape) {
        case BuoyantShape::Box:
            object.collider->CreateBox(colliderCenter, meshExtents * initDesc.scale);
            break;
        case BuoyantShape::Sphere:
            object.collider->CreateSphere(colliderCenter, meshExtents.x * initDesc.scale.x);
            break;
        case BuoyantShape::Cylinder:
            // The built-in cylinder is one unit in diameter and two units high along local Z.
            object.collider->CreateCylinder(colliderCenter, meshExtents.x * initDesc.scale.x, meshExtents.z * initDesc.scale.z * 2.0f, BE1::Collider::Axis::Z);
            break;
        case BuoyantShape::Capsule:
            // Collider capsule height is the straight section between its Z-axis hemispheres.
            object.collider->CreateCapsule(colliderCenter, meshExtents.x * initDesc.scale.x, (meshExtents.z - meshExtents.x) * initDesc.scale.z * 2.0f, BE1::Collider::Axis::Z);
            break;
        }

        BE1::PhysCollidableDesc rigidBodyDesc = {};
        rigidBodyDesc.type = BE1::PhysCollidable::Type::RigidBody;
        rigidBodyDesc.origin = initDesc.position;
        rigidBodyDesc.axis = initDesc.axis;
        rigidBodyDesc.mass = initDesc.mass;
        rigidBodyDesc.restitution = 0.02f;
        rigidBodyDesc.friction = 1.0f;
        rigidBodyDesc.enableCCD = false;
        rigidBodyDesc.rollingFriction = 1.0f;
        rigidBodyDesc.spinningFriction = 1.0f;
        rigidBodyDesc.linearDamping = 0.04f;
        rigidBodyDesc.angularDamping = 0.02f;
        rigidBodyDesc.character = false;
        rigidBodyDesc.kinematic = false;
        rigidBodyDesc.enableBuoyancy = true;
        rigidBodyDesc.buoyancyForceMode = BE1::PhysBuoyancyForceMode::RelativeDensity;
        rigidBodyDesc.buoyancyRelativeDensity = initDesc.relativeDensity;
        rigidBodyDesc.buoyancyDragCoefficient = initDesc.dragCoefficient;
        rigidBodyDesc.buoyancyPontoonSettings.voxelResolution = 2;
        rigidBodyDesc.buoyancyPontoonSettings.subsamplesPerAxis = 2;

        BE1::PhysShapeDesc shapeDesc = {};
        shapeDesc.localOrigin = BE1::Vec3::zero;
        shapeDesc.localAxis = BE1::Mat3::identity;
        shapeDesc.collider = object.collider;
        rigidBodyDesc.shapes.Append(shapeDesc);

        object.rigidBody = static_cast<BE1::PhysRigidBody *>(BE1::physicsSystem.CreateCollidable(rigidBodyDesc));
        object.rigidBody->AddToWorld(physicsWorld);
    }

    // Keep the initial camera view open between two parallel rows of equal-sized cylinders.
    const SharedPtr<Mesh> &cylinderMesh = buoyantMeshes[static_cast<uint32_t>(BuoyantShape::Cylinder)];
    RenderObject::Desc cylinderDesc;
    cylinderDesc.flags = RenderObject::Flag::Static | RenderObject::Flag::CastShadows;
    cylinderDesc.meshInstance = cylinderMesh->GetStaticInstance();
    cylinderDesc.aabb = cylinderMesh->GetAABB();
    cylinderDesc.worldMatrix = BE1::Mat3x4::FromScale(40.0f, 40.0f, 150.0f);
    cylinderDesc.materials.SetCount(1);
    cylinderDesc.materials[0] = CreateOceanLitMaterial("_oceanDistantCylinderMaterial", BE1::Color3(0.95f, 0.95f, 0.95f), 1.0f);

    const auto addDistantCylinder = [&](const BE1::Vec3 &center) {
        cylinderDesc.worldMatrix.SetTranslation(center);
        renderWorld->AddRenderObject(cylinderDesc);
    };

    BE1::Vec3 forward, left;
    BE1::Angles(0.0f, 0.0f, initialCameraYaw).ToVectors(&forward, &left, nullptr);
    const BE1::Vec3 rowStep = forward * BE1::MeterToUnit(300.0f);
    const BE1::Vec3 sideOffset = left * BE1::MeterToUnit(150.0f);
    for (int i = 1; i <= 16; ++i) {
        BE1::Vec3 center = rowStep * static_cast<float>(i);
        center.z = oceanDesc.surface.height;
        addDistantCylinder(center + sideOffset);
        addDistantCylinder(center - sideOffset);
    }

    oceanAdded = renderWorld->AddOceanSurface(oceanDesc);

    envLightAdded = renderWorld->AddEnvironmentLight(envLightDesc);
    if (envLightAdded) {
        renderWorld->RequestEnvironmentLightCubemapRegeneration();
    }

    HeightFog::Desc fogDesc;
    fogDesc.baseHeight = oceanDesc.surface.height;
    fogDesc.heightFalloff = 0.04f;
    fogDesc.medium.baseExtinction = 0.0006f;
    fogDesc.medium.scatteringAlbedo = float3(0.76f, 0.88f, 1.0f);
    renderWorld->AddHeightFog(fogDesc);
}

void SceneOcean::Shutdown() {
    if (renderWorld) {
        renderWorld->ClearScene();
    }
    sunLight.renderLightHandle = -1;
    moonLight.renderLightHandle = -1;
    envLightAdded = false;
    oceanAdded = false;
#ifdef ENABLE_IMGUI
    disabledNightSkyTexture.reset();
#endif

    for (BuoyantObject &object : buoyantObjects) {
        if (object.rigidBody) {
            BE1::physicsSystem.DestroyCollidable(object.rigidBody);
            object.rigidBody = nullptr;
        }

        if (object.collider) {
            BE1::colliderManager.ReleaseCollider(object.collider, true);
            object.collider = nullptr;
        }

        object.gameObject.renderObjectHandle = -1;
    }

    for (SharedPtr<Material> &material : buoyantMaterials) {
        material.reset();
    }
    for (SharedPtr<Mesh> &mesh : buoyantMeshes) {
        mesh.reset();
    }

    renderWorld = nullptr;
}

void SceneOcean::Update(uint64_t elapsedUsec) {
    PROFILER_CPU_SCOPED_EVENT("SceneOcean::Update");

    if (timeOfDay.IsPlaying() && elapsedUsec > previousUpdateUsec) {
        const double previousHour = timeOfDay.GetHour();
        const double deltaSeconds = static_cast<double>(elapsedUsec - previousUpdateUsec) * 1.0e-6;
        timeOfDay.Update(deltaSeconds);
        if (timeOfDay.GetHour() != previousHour) {
            ApplyTimeOfDay();
        }
    }
    previousUpdateUsec = elapsedUsec;

    for (BuoyantObject &object : buoyantObjects) {
        if (!object.rigidBody) {
            continue;
        }

        object.gameObject.worldMatrix.SetTRS(object.rigidBody->GetOrigin(), object.rigidBody->GetAxis(), object.scale);
        if (object.gameObject.renderObjectHandle >= 0) {
            renderWorld->UpdateRenderObjectTransform(object.gameObject.renderObjectHandle, object.gameObject.worldMatrix);
        }
    }

    if (showPontoons) {
        DrawBuoyancyPontoons();
    }
}

void SceneOcean::ApplyTimeOfDay() {
    const auto updateLight = [this](GameLight &light, const BE1::Mat3 &axis) {
        if (light.axis == axis) {
            return;
        }
        light.axis = axis;
        if (light.renderLightHandle >= 0) {
            renderWorld->UpdateRenderLightTransform(light.renderLightHandle, light.origin, light.axis);
        }
    };
    updateLight(sunLight, timeOfDay.GetSunAxis());
    updateLight(moonLight, timeOfDay.GetMoonAxis());

    if (const SkyAtmosphere *skyAtmosphere = renderWorld->GetSkyAtmosphere()) {
        const SkyAtmosphere::Desc &desc = skyAtmosphere->GetDesc();
        if (desc.enabled && desc.nightSkyTexture && desc.nightSkyAxis != timeOfDay.GetNightSkyAxis()) {
            SkyAtmosphere::Desc settings = desc;
            settings.nightSkyAxis = timeOfDay.GetNightSkyAxis();
            renderWorld->UpdateSkyAtmosphere(settings);
        }
    }
}

void SceneOcean::DrawBuoyancyPontoons() const {
    renderWorld->SetDebugColor(BE1::Color4::cyan, BE1::Color4(BE1::Color4::cyan.ToColor3(), 0.08f));

    for (const BuoyantObject &object : buoyantObjects) {
        if (!object.rigidBody) {
            continue;
        }

        const BE1::Vec3 bodyOrigin = object.rigidBody->GetOrigin();
        const BE1::Mat3 bodyAxis = object.rigidBody->GetAxis();

        for (const BE1::PhysBuoyancyPontoon &pontoon : object.rigidBody->GetBuoyancyPontoons()) {
            const BE1::Vec3 worldCenter = bodyOrigin + bodyAxis * pontoon.localCenter;
            const BE1::Mat3 worldAxis = bodyAxis * pontoon.localAxis;
            renderWorld->DrawDebugOBB(BE1::OBB(worldCenter, pontoon.localExtents, worldAxis), true, false);
        }
    }

    renderWorld->SetDebugColor(BE1::Color4::zero, BE1::Color4::zero);
}

#ifdef ENABLE_IMGUI
void SceneOcean::BuildImGuiSkyAtmosphere() {
    const SkyAtmosphere *skyAtmosphere = renderWorld->GetSkyAtmosphere();
    if (!skyAtmosphere || !ImGui::CollapsingHeader("Sky Atmosphere")) {
        return;
    }
    ImGui::PushID("SkyAtmosphere");
    const float fontSize = ImGui::GetFontSize();
    const float toDegrees = 180.0f / BE1::Math::Pi;
    static const AtmosphereSettings defaultAtmosphere;
    SkyAtmosphere::Desc settings = skyAtmosphere->GetDesc();
    AtmosphereSettings &atmosphere = settings.atmosphere;

    const auto slider = [fontSize](const char *label, float &value, float minimum, float maximum,
        const char *format, const char *tooltip, float displayScale = 1.0f) {
        float displayed = value * displayScale;
        ImGui::SetNextItemWidth(fontSize * 12.0f);
        const bool changed = ImGui::SliderFloat(label, &displayed, minimum, maximum, format, ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_NoRoundToFormat);
        ImGui::SetItemTooltip("%s", tooltip);
        if (changed) {
            value = displayed / displayScale;
        }
        return changed;
    };
    const auto strength = [&slider](const char *label, BE1::Vec3 &coefficient, const BE1::Vec3 &base, float maximum, const char *tooltip) {
        float scale = coefficient.y / base.y;
        if (!slider(label, scale, 0.0f, maximum, "%.2f x", tooltip)) {
            return false;
        }
        // 항상 기본 RGB 계수에 배율을 적용하여 연속 조작 중 누적 오차나 0 배율 복원 문제를 피한다.
        coefficient = base * scale;
        return true;
    };

    bool changed = ImGui::Checkbox("Enabled", &settings.enabled);
    changed |= ImGui::Checkbox("Sun multiple scattering", &settings.sunMSEnabled);
    ImGui::SetItemTooltip("Includes light scattered more than once. Turn off to compare with single scattering.");
    ImGui::SetNextItemWidth(fontSize * 12.0f);
    changed |= ImGui::ColorEdit3("Ground albedo", atmosphere.groundAlbedo.Ptr(), ImGuiColorEditFlags_Float);
    ImGui::SetItemTooltip("Linear RGB reflectance of the planet's Lambertian ground, from 0 to 1. Adds reflected sunlight to atmospheric multiple scattering.");

    changed |= ImGui::Checkbox("Extend sky below horizon", &settings.extendSkyBelowHorizon);
    ImGui::SetItemTooltip("Mirror the sky below the horizon in the scene and in environment captures.");
    ImGui::BeginDisabled(!settings.enabled || !settings.extendSkyBelowHorizon);
    constexpr float minFadeWidth = SkyAtmosphere::Desc::MinHorizonFadeWidth;
    ImGui::SetNextItemWidth(fontSize * 12.0f);
    if (ImGui::DragFloat("Sky extension", &settings.horizonExtensionAngle, 0.1f, 0.0f, 90.0f - minFadeWidth, "%.1f deg", ImGuiSliderFlags_AlwaysClamp)) {
        settings.horizonFadeEndAngle = BE1::Max(settings.horizonFadeEndAngle, settings.horizonExtensionAngle + minFadeWidth);
        changed = true;
    }
    ImGui::SetItemTooltip("Angle below the horizon where the mirrored sky starts fading out.");
    ImGui::SetNextItemWidth(fontSize * 12.0f);
    if (ImGui::DragFloat("Fade end", &settings.horizonFadeEndAngle, 0.1f, minFadeWidth, 90.0f, "%.1f deg", ImGuiSliderFlags_AlwaysClamp)) {
        settings.horizonExtensionAngle = BE1::Min(settings.horizonExtensionAngle, settings.horizonFadeEndAngle - minFadeWidth);
        changed = true;
    }
    ImGui::SetItemTooltip("Angle below the horizon where the original lower hemisphere is fully restored.");
    ImGui::EndDisabled();

    changed |= ImGui::Checkbox("Apply to directional light", &settings.applyToDirectionalLight);
    ImGui::SetItemTooltip("Applies atmospheric attenuation to sunlight and moonlight on ocean and mesh surfaces, height fog, and local fog volumes.");
    changed |= ImGui::Checkbox("Aerial Perspective", &settings.apEnabled);
    ImGui::SetItemTooltip("Applies atmospheric scattering and extinction between the camera and ocean or mesh surfaces.");
    ImGui::BeginDisabled(!settings.enabled || !settings.apEnabled);
    ImGui::SetNextItemWidth(fontSize * 12.0f);
    changed |= ImGui::SliderFloat("AP Start Distance", &settings.apStartDistance, 0.0f, 10000.0f, "%.1f m", ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_Logarithmic);
    ImGui::SetItemTooltip("Distance from the camera where atmospheric scattering and extinction start. 0 m starts at the camera.");
    changed |= slider("AP Optical Depth Scale", settings.apOpticalDepthScale, 0.0f, 3.0f, "%.2f x",
        "Higher values make distant surfaces look hazier. 1x uses the unscaled optical depth. 0x disables aerial perspective.");
    ImGui::EndDisabled();
    changed |= ImGui::Checkbox("Sun disk", &settings.drawSunDisk);
    changed |= slider("Sun disk angular radius", settings.sunDiskAngularRadius, 0.05f, 2.0f, "%.3f deg",
        "Apparent radius of the sun. A larger disk has lower surface brightness at the same illuminance.", toDegrees);
    changed |= slider("Sun disk EV", settings.sunDiskExposureEV, -16.0f, 16.0f, "%.2f EV",
        "Adjusts the sun disk brightness before bloom and tone mapping. +1 EV doubles its luminance. Scene lighting uses the light's illuminance.");

    changed |= ImGui::Checkbox("Moon disk", &settings.drawMoonDisk);
    changed |= slider("Moon disk angular radius", settings.moonDiskAngularRadius, 0.05f, 2.0f, "%.3f deg",
        "Apparent radius of the moon. A larger disk has lower surface brightness at the same illuminance.", toDegrees);
    changed |= slider("Moon disk EV", settings.moonDiskExposureEV, -16.0f, 16.0f, "%.2f EV",
        "Adjusts the moon disk brightness before bloom and tone mapping. +1 EV doubles its luminance. Scene lighting uses the light's illuminance.");

    bool nightSkyEnabled = settings.nightSkyTexture != nullptr;
    if (ImGui::Checkbox("Night sky", &nightSkyEnabled)) {
        settings.nightSkyTexture.swap(disabledNightSkyTexture);
        changed = true;
    }
    ImGui::BeginDisabled(!nightSkyEnabled);
    changed |= slider("Night sky EV", settings.nightSkyExposureEV, -16.0f, 16.0f, "%.2f EV",
        "Adjusts the panorama brightness. +1 EV doubles its luminance.");
    ImGui::EndDisabled();

    changed |= strength("Rayleigh strength", atmosphere.rayleighBaseScatteringCoeff, defaultAtmosphere.rayleighBaseScatteringCoeff, 4.0f,
        "Scales the default RGB molecular scattering coefficients. 1x restores the Earth reference spectrum.");
    changed |= strength("Mie strength", atmosphere.mieBaseScatteringCoeff, defaultAtmosphere.mieBaseScatteringCoeff, 10.0f,
        "Scales the default aerosol scattering coefficients. Higher values increase haze and attenuation.");
    changed |= slider("Mie phase g", atmosphere.miePhaseG, 0.0f, 0.95f, "%.3f",
        "Higher values concentrate scattering toward each light source.");
    changed |= strength("Ozone strength", atmosphere.ozoneBaseAbsorptionCoeff, defaultAtmosphere.ozoneBaseAbsorptionCoeff, 3.0f,
        "Scales ozone absorption. 0 disables ozone; 1x is 300 DU with the default layer profile.");

    ImGui::SeparatorText("Advanced atmosphere");
    changed |= slider("Rayleigh scale height", atmosphere.rayleighScaleHeight, 0.1f, 20.0f, "%.2f km",
        "Altitude increase that reduces molecular density to 1/e of its previous value.");
    changed |= slider("Mie scale height", atmosphere.mieScaleHeight, 0.1f, 10.0f, "%.2f km",
        "Altitude increase that reduces aerosol density to 1/e of its previous value.");
    changed |= slider("Mie albedo", atmosphere.mieSingleScatteringAlbedo, 0.01f, 1.0f, "%.3f",
        "Scattering / extinction. At fixed Mie strength, lower values add absorption.");
    changed |= slider("Ozone center height", atmosphere.ozoneLayerCenterHeight, 0.0f, 60.0f, "%.2f km",
        "Altitude of maximum ozone density.");
    changed |= slider("Ozone half width", atmosphere.ozoneLayerHalfWidth, 0.1f, 40.0f, "%.2f km",
        "Distance from the layer center to zero density. Changing width also changes the total ozone column.");

    if (changed) {
        // The panorama may have been disabled while the clock was running.
        settings.nightSkyAxis = timeOfDay.GetNightSkyAxis();
        if (!renderWorld->UpdateSkyAtmosphere(settings)) {
            ImGui::TextColored(ImVec4(1.0f, 1.0f, 0.0f, 1.0f), "Atmosphere settings were rejected.");
        }
    }

    ImGui::PopID();
}

void SceneOcean::BuildImGuiTimeOfDay() {
    if (!ImGui::CollapsingHeader("Time of Day")) {
        return;
    }
    ImGui::PushID("TimeOfDay");
    ImGui::PushItemWidth(ImGui::GetFontSize() * 17.0f);

    bool playing = timeOfDay.IsPlaying();
    if (ImGui::Checkbox("Play", &playing)) {
        timeOfDay.SetPlaying(playing);
    }

    float hour = static_cast<float>(timeOfDay.GetHour());
    if (ImGui::SliderFloat("Time", &hour, 0.0f, 24.0f, "%.2f h", ImGuiSliderFlags_AlwaysClamp)) {
        timeOfDay.SetHour(hour);
        ApplyTimeOfDay();
    }
    const int seconds = static_cast<int>(timeOfDay.GetHour() * 3600.0);
    ImGui::SameLine();
    ImGui::Text("%02d:%02d:%02d", seconds / 3600, seconds / 60 % 60, seconds % 60);

    float timeScale = static_cast<float>(timeOfDay.GetTimeScale());
    if (ImGui::SliderFloat("Time scale", &timeScale, -3600.0f, 3600.0f, "%.1f x", ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_AlwaysClamp)) {
        timeOfDay.SetTimeScale(timeScale);
    }
    ImGui::SetItemTooltip("Game seconds per real second. Negative values run the clock backward.");

    ImGui::PopItemWidth();
    ImGui::PopID();
}

void SceneOcean::BuildImGuiDirectionalLight(const char *label, GameLight &light) {
    ImGui::SeparatorText(label);
    ImGui::PushID(label);
    bool enabled = light.renderLightHandle >= 0;

    if (ImGui::Checkbox("Enabled", &enabled)) {
        enabled = light.SetEnabled(renderWorld, enabled);
    }

    ImGui::BeginDisabled(!enabled);
    const float itemWidth = ImGui::GetFontSize() * 17.0f;

    ImGui::SetNextItemWidth(itemWidth);
    bool lightingChanged = ImGui::ColorEdit3("Color", light.linearColor.Ptr(), ImGuiColorEditFlags_Float);

    ImGui::SetNextItemWidth(itemWidth);
    if (ImGui::DragFloat("Illuminance", &light.intensity, BE1::Max(light.intensity * 0.01f, 0.01f), 0.0f, 200000.0f, "%.3f lux", ImGuiSliderFlags_AlwaysClamp)) {
        lightingChanged = true;
    }

    if (lightingChanged) {
        renderWorld->UpdateRenderLightLighting(light.renderLightHandle, light.linearColor, light.intensity);
    }

    constexpr uint32_t castShadows = static_cast<uint32_t>(RenderLight::Flag::CastShadows);
    uint32_t flags = static_cast<uint32_t>(light.flags);
    bool flagsChanged = ImGui::CheckboxFlags("Cast shadows", &flags, castShadows);
    ImGui::BeginDisabled((flags & castShadows) == 0);
    flagsChanged |= ImGui::CheckboxFlags("Cast shadows on volumetric fog", &flags, static_cast<uint32_t>(RenderLight::Flag::CastVolumetricShadows));
    ImGui::EndDisabled();

    if (flagsChanged) {
        light.flags = static_cast<RenderLight::Flag>(flags);
        renderWorld->UpdateRenderLightFlags(light.renderLightHandle, light.flags);
    }
    ImGui::EndDisabled();
    ImGui::PopID();
}

void SceneOcean::BuildImGui() {
    const OceanSurface *oceanSurface = renderWorld->GetOceanSurface();
    if (!oceanSurface) {
        return;
    }

    const float fontSize = ImGui::GetFontSize();
    const auto roundedCollapsingHeader = [fontSize](const char *label) {
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, fontSize * 0.25f);
        const bool isOpen = ImGui::CollapsingHeader(label);
        ImGui::PopStyleVar();
        return isOpen;
    };

    OceanSurface::Desc oceanSettings = oceanSurface->GetDesc();
    GpuOcean::SimulationSettings &simulationSettings = oceanSettings.simulation;
    GpuOceanSurface::Settings &surfaceSettings = oceanSettings.surface;
    bool oceanSettingsChanged = false;
    bool oceanCascadeSettingsChanged = false;
    const float itemWidth = fontSize * 12.0f;

    ImGui::TextUnformatted("Ocean");

    static const char *fftSizeNames[] = { "256", "512", "1024", "2048" };
    int fftSizeIndex = static_cast<int>(simulationSettings.fftSize);
    ImGui::SetNextItemWidth(itemWidth);
    if (ImGui::Combo("FFT size", &fftSizeIndex, fftSizeNames, COUNT_OF(fftSizeNames))) {
        simulationSettings.fftSize = static_cast<GpuFFT::FFTSize>(fftSizeIndex);
        simulationSettings.InitCascades(simulationSettings.cascades[0].patchSize, simulationSettings.cascadeBeta);
        oceanSettingsChanged = true;
    }

    ImGui::SetNextItemWidth(itemWidth);
    if (ImGui::SliderFloat("Displacement scale", &simulationSettings.displacementScale, 0.0f, 5.0f, "%.3f")) {
        simulationSettings.displacementScale = BE1::Max(simulationSettings.displacementScale, 0.0f);
        oceanSettingsChanged = true;
    }

    ImGui::SetNextItemWidth(itemWidth);
    if (ImGui::SliderFloat("Choppiness", &simulationSettings.choppiness, 0.0f, 5.0f, "%.3f")) {
        oceanSettingsChanged = true;
    }

    if (ImGui::Checkbox("Use cross derivative (∂Dx/∂y)", &simulationSettings.crossDerivativeEnabled)) {
        oceanSettingsChanged = true;
    }

    ImGui::SetNextItemWidth(itemWidth);
    if (ImGui::SliderFloat("Time scale", &simulationSettings.timeScale, 0.0f, 10.0f, "%.3f")) {
        oceanSettingsChanged = true;
    }

    if (roundedCollapsingHeader("Spectrum##OceanSpectrumHeader")) {
        static const char *spectrumModelNames[] = { "Phillips", "TMA" };
        int spectrumModelIndex = static_cast<int>(simulationSettings.spectrumModel);
        ImGui::SetNextItemWidth(itemWidth);
        if (ImGui::Combo("Spectrum model", &spectrumModelIndex, spectrumModelNames, COUNT_OF(spectrumModelNames))) {
            simulationSettings.spectrumModel = static_cast<GpuOcean::SpectrumModel>(spectrumModelIndex);
            oceanSettingsChanged = true;
        }

        if (simulationSettings.spectrumModel == GpuOcean::SpectrumModel::Phillips) {
            ImGui::SetNextItemWidth(itemWidth);
            if (ImGui::DragFloat("Spectrum scale", &simulationSettings.phillips.spectrumScale, 0.00001f, 0.0f, 0.01f, "%.6f")) {
                simulationSettings.phillips.spectrumScale = BE1::Max(simulationSettings.phillips.spectrumScale, 0.0f);
                oceanSettingsChanged = true;
            }

            ImGui::SetNextItemWidth(itemWidth);
            if (ImGui::SliderFloat("Opposite wave damping", &simulationSettings.phillips.oppositeWaveDamping, 0.0f, 1.0f, "%.3f")) {
                oceanSettingsChanged = true;
            }
        } else {
            ImGui::SetNextItemWidth(itemWidth);
            if (ImGui::DragFloat("Spectrum scale", &simulationSettings.tma.spectrumScale, 0.01f, 0.0f, 100.0f, "%.4f")) {
                simulationSettings.tma.spectrumScale = BE1::Max(simulationSettings.tma.spectrumScale, 0.0f);
                oceanSettingsChanged = true;
            }

            float fetchKilometers = simulationSettings.tma.fetch * 0.001f;
            ImGui::SetNextItemWidth(itemWidth);
            if (ImGui::DragFloat("Fetch", &fetchKilometers, 1.0f, 0.1f, 1000.0f, "%.1f km")) {
                simulationSettings.tma.fetch = BE1::Max(fetchKilometers, 0.1f) * 1000.0f;
                oceanSettingsChanged = true;
            }

            ImGui::SetNextItemWidth(itemWidth);
            if (ImGui::SliderFloat("Peak enhancement (gamma)", &simulationSettings.tma.peakEnhancement, 1.0f, 7.0f, "%.2f")) {
                oceanSettingsChanged = true;
            }

            static const char *directionalSpreadModelNames[] = { "Positive cosine squared", "Hasselmann", "Donelan-Banner", "Mitsuyasu" };
            int directionalSpreadModelIndex = static_cast<int>(simulationSettings.tma.directionalSpreadModel);
            ImGui::SetNextItemWidth(itemWidth);
            if (ImGui::Combo("Directional model", &directionalSpreadModelIndex, directionalSpreadModelNames, COUNT_OF(directionalSpreadModelNames))) {
                simulationSettings.tma.directionalSpreadModel = static_cast<GpuOcean::DirectionalSpreadModel>(directionalSpreadModelIndex);
                oceanSettingsChanged = true;
            }

            if (simulationSettings.tma.directionalSpreadModel == GpuOcean::DirectionalSpreadModel::Hasselmann) {
                ImGui::SetNextItemWidth(itemWidth);
                if (ImGui::SliderFloat("Swell", &simulationSettings.tma.swell, 0.0f, 1.0f, "%.3f")) {
                    oceanSettingsChanged = true;
                }
            }

            ImGui::SetNextItemWidth(itemWidth);
            if (ImGui::SliderFloat("Isotropic mix", &simulationSettings.tma.spread, 0.0f, 1.0f, "%.3f")) {
                oceanSettingsChanged = true;
            }
        }

        float windDirectionDegrees = simulationSettings.windDirection.ToAngle() * BE1::Math::MulRadianToDegree;
        ImGui::SetNextItemWidth(itemWidth);
        if (ImGui::SliderFloat("Wind direction (from)", &windDirectionDegrees, -180.0f, 180.0f, "%.1f deg")) {
            simulationSettings.windDirection.SetFromAngle(windDirectionDegrees * BE1::Math::MulDegreeToRadian);
            oceanSettingsChanged = true;
        }

        ImGui::SetNextItemWidth(itemWidth);
        if (ImGui::SliderFloat("Wind speed", &simulationSettings.windSpeed, 0.01f, 60.0f, "%.2f m/s")) {
            oceanSettingsChanged = true;
        }

        ImGui::SetNextItemWidth(itemWidth);
        if (ImGui::SliderFloat("Gravity", &simulationSettings.gravity, 1.0f, 20.0f, "%.2f m/s^2")) {
            oceanSettingsChanged = true;
        }

        ImGui::SetNextItemWidth(itemWidth);
        if (ImGui::DragFloat("Depth", &simulationSettings.depth, 1.0f, 0.01f, 10000.0f, "%.2f m")) {
            simulationSettings.depth = BE1::Max(simulationSettings.depth, 0.01f);
            oceanSettingsChanged = true;
        }

        ImGui::SetNextItemWidth(itemWidth);
        if (ImGui::SliderFloat("Small wave damping", &simulationSettings.smallWaveDamping, 0.0f, 0.5f, "%.4f m")) {
            oceanSettingsChanged = true;
        }
    }

    if (roundedCollapsingHeader("Cascades##OceanCascadesHeader")) {
        int cascadeCount = static_cast<int>(simulationSettings.cascadeCount);
        ImGui::SetNextItemWidth(itemWidth);
        if (ImGui::SliderInt("Cascade count", &cascadeCount, 1, static_cast<int>(GpuOcean::MaxCascadeCount), "%d", ImGuiSliderFlags_AlwaysClamp)) {
            simulationSettings.cascadeCount = static_cast<uint32_t>(cascadeCount);
            oceanCascadeSettingsChanged = true;
        }
        ImGui::SetItemTooltip("Changing the count redistributes wavelength bands and resets foam history.");

        float largestCascadePatchSize = simulationSettings.cascades[0].patchSize;
        ImGui::SetNextItemWidth(itemWidth);
        if (ImGui::DragFloat("Largest cascade patch size", &largestCascadePatchSize, 1.0f, 0.01f, 100000.0f, "%.2f m")) {
            largestCascadePatchSize = BE1::Max(largestCascadePatchSize, 0.01f);
            oceanCascadeSettingsChanged = true;
        }

        ImGui::BeginDisabled(simulationSettings.cascadeCount == 1);
        ImGui::SetNextItemWidth(itemWidth);
        if (ImGui::SliderFloat("Cascade beta", &simulationSettings.cascadeBeta, 0.01f, 1.0f, "%.3f")) {
            oceanCascadeSettingsChanged = true;
        }
        ImGui::EndDisabled();

        if (oceanCascadeSettingsChanged) {
            simulationSettings.InitCascades(largestCascadePatchSize, simulationSettings.cascadeBeta);
            oceanSettingsChanged = true;
        }

        ImGui::SetNextItemWidth(itemWidth);
        if (ImGui::DragFloat("Cascade fade scale", &surfaceSettings.cascadeFadeScale, 0.1f, 0.01f, 100.0f, "%.2f")) {
            surfaceSettings.cascadeFadeScale = BE1::Max(surfaceSettings.cascadeFadeScale, 0.01f);
            oceanSettingsChanged = true;
        }

        const uint32_t seedStep = 1u;
        const uint32_t seedFastStep = 100u;
        for (uint32_t cascadeIndex = 0; cascadeIndex < simulationSettings.cascadeCount; ++cascadeIndex) {
            ImGui::PushID(static_cast<int>(cascadeIndex));
            GpuOcean::CascadeDesc &cascadeDesc = simulationSettings.cascades[cascadeIndex];
            if (ImGui::TreeNodeEx("CascadeSettings", ImGuiTreeNodeFlags_DefaultOpen, "Cascade %u (%.2f m)", cascadeIndex, cascadeDesc.patchSize)) {
                ImGui::SetNextItemWidth(itemWidth);
                if (ImGui::InputScalar("Random seed", ImGuiDataType_U32, &cascadeDesc.randomSeed, &seedStep, &seedFastStep, "%u")) {
                    oceanSettingsChanged = true;
                }

                ImGui::SetNextItemWidth(itemWidth);
                if (ImGui::DragFloat("Update rate", &simulationSettings.cascadeSettings[cascadeIndex].updateRate, 0.5f, 1.0f, 240.0f, "%.1f Hz")) {
                    simulationSettings.cascadeSettings[cascadeIndex].updateRate = BE1::Max(simulationSettings.cascadeSettings[cascadeIndex].updateRate, 1.0f);
                    oceanSettingsChanged = true;
                }
                ImGui::TreePop();
            }
            ImGui::PopID();
        }
    }

    if (roundedCollapsingHeader("Surface##OceanSurfaceHeader")) {
        ImGui::SetNextItemWidth(itemWidth);
        if (ImGui::DragFloat("Surface height", &surfaceSettings.height, 0.1f, -10000.0f, 10000.0f, "%.2f m")) {
            oceanSettingsChanged = true;
        }

        ImGui::SetNextItemWidth(itemWidth);
        if (ImGui::DragFloat("Surface grid spacing", &surfaceSettings.clipmap.baseSpacing, 0.05f, 0.01f, 100.0f, "%.2f m")) {
            surfaceSettings.clipmap.baseSpacing = BE1::Max(surfaceSettings.clipmap.baseSpacing, 0.01f);
            oceanSettingsChanged = true;
        }

        int clipmapLevels = static_cast<int>(surfaceSettings.clipmap.levelCount);
        ImGui::SetNextItemWidth(itemWidth);
        if (ImGui::SliderInt("Surface clipmap levels", &clipmapLevels, 1, GeometryClipmap::MaxLevelCount)) {
            surfaceSettings.clipmap.levelCount = static_cast<uint32_t>(clipmapLevels);
            oceanSettingsChanged = true;
        }

        static const char *patchResolutionNames[] = { "16", "32", "64", "128" };
        int patchResolutionIndex = static_cast<int>(GeometryClipmap::GetResolutionIndex(surfaceSettings.clipmap.patchCellCount));
        ImGui::SetNextItemWidth(itemWidth);
        if (ImGui::Combo("Surface patch cells", &patchResolutionIndex, patchResolutionNames, COUNT_OF(patchResolutionNames))) {
            surfaceSettings.clipmap.patchCellCount = GeometryClipmap::MinPatchCellCount << patchResolutionIndex;
            oceanSettingsChanged = true;
        }
        ImGui::SetNextItemWidth(itemWidth);
        oceanSettingsChanged |= ImGui::SliderFloat("Surface morph width", &surfaceSettings.clipmap.morphWidth, 0.05f, 0.75f, "%.2f");
        const float finestWidth = 4.0f * surfaceSettings.clipmap.patchCellCount * surfaceSettings.clipmap.baseSpacing;
        const float surfaceWidth = finestWidth * static_cast<float>(1u << (surfaceSettings.clipmap.levelCount - 1));
        ImGui::Text("Finest level: %.0f m / Surface: %.0f m", finestWidth, surfaceWidth);

        oceanSettingsChanged |= ImGui::Checkbox("Wireframe", &surfaceSettings.wireframe);
        oceanSettingsChanged |= ImGui::Checkbox("Surface frustum culling", &surfaceSettings.frustumCulling);

        ImGui::BeginDisabled(!surfaceSettings.frustumCulling);
        ImGui::SetNextItemWidth(itemWidth);
        if (ImGui::DragFloat("Surface max displacement", &surfaceSettings.maxDisplacement, 0.1f, 0.0f, 1000.0f, "%.2f m")) {
            surfaceSettings.maxDisplacement = BE1::Max(surfaceSettings.maxDisplacement, 0.0f);
            oceanSettingsChanged = true;
        }
        ImGui::EndDisabled();

        ImGui::SetNextItemWidth(itemWidth);
        if (ImGui::SliderFloat("Surface roughness", &surfaceSettings.roughness, 0.02f, 1.0f, "%.3f")) {
            oceanSettingsChanged = true;
        }

        ImGui::SetNextItemWidth(itemWidth);
        if (ImGui::ColorEdit3("Water color", surfaceSettings.waterColor.Ptr(), ImGuiColorEditFlags_Float)) {
            oceanSettingsChanged = true;
        }

        oceanSettingsChanged |= ImGui::Checkbox("Refraction", &surfaceSettings.refractionEnabled);
        ImGui::BeginDisabled(!surfaceSettings.refractionEnabled);
        ImGui::SetNextItemWidth(itemWidth);
        if (ImGui::DragFloat("Refraction distance", &surfaceSettings.refractionDistance, 0.1f, 0.01f, 1000.0f, "%.2f m")) {
            surfaceSettings.refractionDistance = BE1::Max(surfaceSettings.refractionDistance, 0.01f);
            oceanSettingsChanged = true;
        }
        ImGui::SetNextItemWidth(itemWidth);
        if (ImGui::DragFloat("Absorption distance", &surfaceSettings.absorptionDistance, 0.1f, 0.01f, 10000.0f, "%.2f m")) {
            surfaceSettings.absorptionDistance = BE1::Max(surfaceSettings.absorptionDistance, 0.01f);
            oceanSettingsChanged = true;
        }
        ImGui::EndDisabled();

        ImGui::SetNextItemWidth(itemWidth);
        if (ImGui::ColorEdit3("Scatter color", surfaceSettings.scatterColor.Ptr(), ImGuiColorEditFlags_Float)) {
            oceanSettingsChanged = true;
        }

        ImGui::SetNextItemWidth(itemWidth);
        if (ImGui::DragFloat("Scatter height", &surfaceSettings.scatterHeight, 0.05f, 0.01f, 1000.0f, "%.2f m")) {
            surfaceSettings.scatterHeight = BE1::Max(surfaceSettings.scatterHeight, 0.01f);
            oceanSettingsChanged = true;
        }

        ImGui::SetNextItemWidth(itemWidth);
        if (ImGui::SliderFloat("Fresnel F0", &surfaceSettings.fresnelF0, 0.0f, 1.0f, "%.3f")) {
            oceanSettingsChanged = true;
        }
    }

    if (roundedCollapsingHeader("Foam##OceanFoamHeader")) {
        oceanSettingsChanged |= ImGui::Checkbox("Enabled##OceanFoamEnabled", &simulationSettings.foamEnabled);

        ImGui::BeginDisabled(!simulationSettings.foamEnabled);
        ImGui::SetNextItemWidth(itemWidth);
        if (ImGui::ColorEdit3("Foam color", surfaceSettings.foamColor.Ptr(), ImGuiColorEditFlags_Float)) {
            oceanSettingsChanged = true;
        }

        ImGui::SetNextItemWidth(itemWidth);
        if (ImGui::DragFloat("Detail map size", &surfaceSettings.foamDetailMapSize, 0.1f, 0.01f, 1000.0f, "%.2f m")) {
            surfaceSettings.foamDetailMapSize = BE1::Max(surfaceSettings.foamDetailMapSize, 0.01f);
            oceanSettingsChanged = true;
        }

        ImGui::SetNextItemWidth(itemWidth);
        if (ImGui::SliderFloat("Detail strength", &surfaceSettings.foamDetailStrength, 0.0f, 1.0f, "%.3f")) {
            oceanSettingsChanged = true;
        }

        for (uint32_t cascadeIndex = 0; cascadeIndex < simulationSettings.cascadeCount; ++cascadeIndex) {
            ImGui::PushID(static_cast<int>(cascadeIndex));
            const GpuOcean::CascadeDesc &cascadeDesc = simulationSettings.cascades[cascadeIndex];
            GpuOcean::CascadeSettings &cascadeSettings = simulationSettings.cascadeSettings[cascadeIndex];
            if (ImGui::TreeNodeEx("FoamCascadeSettings", ImGuiTreeNodeFlags_DefaultOpen, "Cascade %u (%.2f m)", cascadeIndex, cascadeDesc.patchSize)) {
                ImGui::SetNextItemWidth(itemWidth);
                if (ImGui::SliderFloat("Threshold", &cascadeSettings.foamThreshold, -1.0f, 1.0f, "%.3f")) {
                    oceanSettingsChanged = true;
                }

                ImGui::SetNextItemWidth(itemWidth);
                if (ImGui::DragFloat("Generation rate", &cascadeSettings.foamGenerationRate, 0.05f, 0.0f, 20.0f, "%.3f 1/s")) {
                    cascadeSettings.foamGenerationRate = BE1::Max(cascadeSettings.foamGenerationRate, 0.0f);
                    oceanSettingsChanged = true;
                }

                ImGui::SetNextItemWidth(itemWidth);
                if (ImGui::DragFloat("Half-life", &cascadeSettings.foamHalfLife, 0.01f, 0.01f, 60.0f, "%.3f s")) {
                    cascadeSettings.foamHalfLife = BE1::Max(cascadeSettings.foamHalfLife, 0.01f);
                    oceanSettingsChanged = true;
                }
                ImGui::TreePop();
            }
            ImGui::PopID();
        }
        ImGui::EndDisabled();
    }

    if (roundedCollapsingHeader("Debug##OceanDebugHeader")) {
        ImGui::Checkbox("Show pontoons", &showPontoons);

        enum class DebugTexture : int {
            InitialSpectrum,
            Fields,
            FoamHistory
        };

        enum class DebugField : int {
            Displacement,
            Derivative
        };

        static const char *debugTextureNames[] = {
            "Initial Spectrum",
            "Fields",
            "Foam History"
        };
        static const char *debugFieldNames[] = {
            "Displacement",
            "Derivative"
        };
        static int selectedDebugTexture = static_cast<int>(DebugTexture::InitialSpectrum);
        static int selectedDebugField = static_cast<int>(DebugField::Displacement);
        static int selectedDebugCascade = 0;

        ImGui::SetNextItemWidth(itemWidth);
        ImGui::Combo("Texture##OceanDebugTexture", &selectedDebugTexture, debugTextureNames, COUNT_OF(debugTextureNames));

        selectedDebugCascade = BE1::Clamp(selectedDebugCascade, 0, static_cast<int>(simulationSettings.cascadeCount) - 1);
        ImGui::SetNextItemWidth(itemWidth);
        ImGui::SliderInt("Cascade##OceanDebugCascade", &selectedDebugCascade, 0, static_cast<int>(simulationSettings.cascadeCount) - 1, "%d", ImGuiSliderFlags_AlwaysClamp);

        const DebugTexture debugTextureType = static_cast<DebugTexture>(selectedDebugTexture);
        if (debugTextureType == DebugTexture::Fields) {
            ImGui::SetNextItemWidth(itemWidth);
            ImGui::Combo("Field##OceanDebugField", &selectedDebugField, debugFieldNames, COUNT_OF(debugFieldNames));
        }

        const GpuOcean *gpuOcean = renderSystem ? &renderSystem->GetGpuOcean() : nullptr;
        const RHI::Texture *debugTexture = nullptr;
        if (gpuOcean) {
            switch (static_cast<DebugTexture>(selectedDebugTexture)) {
            case DebugTexture::InitialSpectrum:
                debugTexture = gpuOcean->GetInitialSpectrumTextureArray();
                break;
            case DebugTexture::Fields:
                debugTexture = gpuOcean->GetFieldTextureArray();
                break;
            case DebugTexture::FoamHistory:
                debugTexture = gpuOcean->GetFoamHistoryTextureArray();
                break;
            }
        }

        if (!debugTexture || debugTexture->GetStatus() != RHI::GPUResourceStatus::Ready) {
            ImGui::TextDisabled("Ocean debug texture is unavailable.");
        } else {
            const DebugField debugFieldType = static_cast<DebugField>(selectedDebugField);
            const uint32_t cascadeIndex = static_cast<uint32_t>(selectedDebugCascade);
            const uint32_t sliceIndex = debugTextureType == DebugTexture::Fields
                ? cascadeIndex * 2u + static_cast<uint32_t>(debugFieldType)
                : cascadeIndex;
            const float patchSize = simulationSettings.cascades[cascadeIndex].patchSize;

            ImGui::Text("%u x %u", debugTexture->GetWidth(), debugTexture->GetHeight());
            ImGui::Text("Cascade %u (%.2f m)", cascadeIndex, patchSize);
            switch (debugTextureType) {
            case DebugTexture::InitialSpectrum:
                ImGui::TextWrapped("RG = h0(k), BA = conj(h0(-k))");
                break;
            case DebugTexture::Fields:
                if (debugFieldType == DebugField::Displacement) {
                    ImGui::TextWrapped("R=Dx, G=Dy, B=Dz, A=dDx/dy");
                } else {
                    ImGui::TextWrapped("R=dDz/dx, G=dDz/dy, B=dDx/dx, A=dDy/dy");
                }
                break;
            case DebugTexture::FoamHistory:
                ImGui::TextUnformatted("R = accumulated foam");
                break;
            }

            ImGui::TextDisabled("Raw HDR preview (?)");
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("Signed and out-of-range values are clipped.");
            }
            if (sliceIndex >= debugTexture->GetArraySize() ||
                !App::DrawImGuiTexturePreview(debugTexture, RHI::ViewID::PrimaryID, fontSize * 24.0f, true, sliceIndex)) {
                ImGui::TextDisabled("Ocean debug preview is unavailable.");
            }
        }
    }

    if (oceanSettingsChanged) {
        const bool settingsApplied = renderWorld->UpdateOceanSurface(oceanSettings);
        assert(settingsApplied);
        (void)settingsApplied;
    }

    BuildImGuiSkyAtmosphere();
    BuildImGuiTimeOfDay();
    BuildImGuiDirectionalLight("Sun", sunLight);
    BuildImGuiDirectionalLight("Moon", moonLight);

    if (const EnvironmentLight *envLight = renderWorld ? renderWorld->GetEnvironmentLight() : nullptr) {
        const EnvironmentLight::Desc &currentDesc = envLight->GetDesc();
        bool enabled = currentDesc.enabled;
        float intensity = currentDesc.intensity;
        BE1::Color3 linearColor = currentDesc.linearColor;
        const float envLightItemWidth = ImGui::GetFontSize() * 17.0f;

        ImGui::Separator();
        ImGui::TextUnformatted("Environment Light");
        ImGui::PushID("EnvironmentLight");

        const bool enabledChanged = ImGui::Checkbox("Enabled", &enabled);
        ImGui::BeginDisabled(!enabled);

        ImGui::SetNextItemWidth(envLightItemWidth);
        bool lightingChanged = ImGui::SliderFloat("Intensity", &intensity, 0.0f, 1.0f, "%.3f", ImGuiSliderFlags_AlwaysClamp);

        ImGui::SetNextItemWidth(envLightItemWidth);
        lightingChanged |= ImGui::ColorEdit3("Color", linearColor.Ptr(), ImGuiColorEditFlags_Float);

        ImGui::SetNextItemWidth(envLightItemWidth);
        const bool rotationChanged = ImGui::SliderFloat("Rotation", &envLightRotation, 0.0f, 360.0f, "%.1f deg", ImGuiSliderFlags_AlwaysClamp);

        ImGui::EndDisabled();
        ImGui::PopID();

        if (enabledChanged || lightingChanged || rotationChanged) {
            EnvironmentLight::Desc desc = currentDesc;
            desc.enabled = enabled;
            desc.intensity = intensity;
            desc.linearColor = linearColor;
            if (rotationChanged) {
                desc.axis = BE1::Mat3::FromRotationZ(DEG2RAD(envLightRotation));
                renderWorld->SetSkyboxRotation(desc.axis);
            }
            renderWorld->UpdateEnvironmentLight(desc);
            if (lightingChanged) {
                renderWorld->SetSkyboxLighting(desc.linearColor, desc.intensity);
            }
        }
    }

    if (const HeightFog *fog = renderWorld->GetHeightFog()) {
        HeightFog::Desc desc = fog->GetDesc();
        ImGui::Separator();
        ImGui::TextUnformatted("Height Fog");
        ImGui::PushID("HeightFog");
        ImGui::PushItemWidth(fontSize * 17.0f);

        bool changed = ImGui::Checkbox("Enabled", &desc.enabled);
        ImGui::BeginDisabled(!desc.enabled);
        changed |= ImGui::DragFloat("Base height", &desc.baseHeight, 0.1f, 0.0f, 0.0f, "%.2f m");
        ImGui::SetItemTooltip("World Z height at which base extinction and base emission are defined.");
        changed |= ImGui::SliderFloat("Height falloff", &desc.heightFalloff, 0.0f, 10.0f, "%.3f /m", ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_AlwaysClamp);
        ImGui::SetItemTooltip("Density halves for every 1 / falloff meters above the base height and increases below it. Zero gives a uniform medium.");
        changed |= ImGui::SliderFloat("Base extinction", &desc.medium.baseExtinction, 0.0f, 1000.0f, "%.4f /m", ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_AlwaysClamp);
        ImGui::SetItemTooltip("Extinction at the base height, before height falloff.");
        changed |= ImGui::DragFloat("Max distance", &desc.maxDistance, 10.0f, 0.01f, 1000000.0f, "%.1f m", ImGuiSliderFlags_AlwaysClamp);
        ImGui::SetItemTooltip("Maximum fog ray distance for surfaces and sky. Independent of the froxel far depth.");
        changed |= ImGui::ColorEdit3("Scattering albedo", &desc.medium.scatteringAlbedo.x, ImGuiColorEditFlags_Float);
        if (ImGui::ColorEdit3("Base emission", &desc.medium.baseEmission.x, ImGuiColorEditFlags_Float | ImGuiColorEditFlags_HDR)) {
            desc.medium.baseEmission.x = BE1::Max(desc.medium.baseEmission.x, 0.0f);
            desc.medium.baseEmission.y = BE1::Max(desc.medium.baseEmission.y, 0.0f);
            desc.medium.baseEmission.z = BE1::Max(desc.medium.baseEmission.z, 0.0f);
            changed = true;
        }
        ImGui::SetItemTooltip("RGB radiance emitted per meter at the base height. Scales with height falloff and is independent of scattering albedo.");
        changed |= ImGui::ColorEdit3("Ambient color", desc.ambientColor.Ptr(), ImGuiColorEditFlags_Float);
        changed |= ImGui::DragFloat("Ambient intensity", &desc.ambientIntensity, 0.05f, 0.0f, 32.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
        ImGui::SetItemTooltip("Uniform ambient incident radiance for height fog. Scattering follows extinction, height falloff, and albedo.");
        ImGui::EndDisabled();

        if (changed) {
            renderWorld->UpdateHeightFog(desc);
        }
        ImGui::PopItemWidth();
        ImGui::PopID();
    }
}
#endif
