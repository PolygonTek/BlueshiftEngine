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
#include "App.h"
#include "Render/Frontend/RenderWorld.h"
#include "Render/Material/MaterialManager.h"
#include "Render/Mesh/MeshInstance.h"
#include "Render/Mesh/MeshManager.h"
#include "Render/Texture/TextureManager.h"
#include "Scene/ScenePlanet.h"

#ifdef ENABLE_IMGUI
#include "imgui/imgui.h"
#endif

void ScenePlanet::Init(RenderWorld *renderWorld, BE1::PhysicsWorld *) {
    this->renderWorld = renderWorld;

    // 지표 메시를 끄면 SkyView LUT 의 구면 지표 반사광과 대기 산란만 관찰할 수 있다.
    skyDesc.planetCenter = BE1::Vec3::origin;
    skyDesc.atmosphere.groundRadius = 1.0f; // km
    skyDesc.atmosphere.groundAlbedo = BE1::Vec3(0.35f, 0.20f, 0.11f);
    skyDesc.nightSkyTexture = textureManager.GetTexture("EngineTextures/NightSky/starmap_2020_8k.dds", Texture::Flag::HighQuality);
    UpdateAtmosphereProfile();
    renderWorld->AddSkyAtmosphere(skyDesc);
    InitGroundMesh();

    sunLight.type = RenderLight::Type::Directional;
    sunLight.atmosphereRole = RenderLight::AtmosphereRole::Sun;
    sunLight.linearColor = BE1::Color3(1.0f, 0.891f, 0.860f);
    sunLight.intensity = 5.0f;
    UpdateSunDirection();
    sunLight.SetEnabled(renderWorld, true);

    app.SetCameraPitchYaw(20.0f, 0.0f);
    app.SetCameraMaxDistance(FLT_MAX);
    app.SetCameraOrbit(skyDesc.planetCenter, BE1::KmToUnit(4.0f * skyDesc.atmosphere.groundRadius));
}

void ScenePlanet::Shutdown() {
    if (renderWorld) {
        renderWorld->ClearScene();
        renderWorld = nullptr;
    }
    sunLight.renderLightHandle = -1;
    groundHandle = -1;
    groundMaterial.reset();
    groundMesh.reset();
    skyDesc.nightSkyTexture.reset();
}

float ScenePlanet::GetMinCameraFarDistance(const BE1::Vec3 &cameraOrigin) const {
    if (groundHandle < 0) {
        return 0.0f;
    }
    return (cameraOrigin - skyDesc.planetCenter).Length() + BE1::KmToUnit(skyDesc.atmosphere.groundRadius);
}

void ScenePlanet::InitGroundMesh() {
    // 단위 구를 한 번만 만들고 반지름이 바뀌면 월드 변환만 갱신한다.
    const SharedPtr<Mesh> mesh = meshManager.AllocTransientMesh("_planetGround");
    mesh->CreateSphere(BE1::Vec3::origin, BE1::Mat3::identity, 1.0f, 256);
    groundMesh = mesh->GetStaticInstance();
    if (!groundMesh) {
        BE_WARNLOG("ScenePlanet::InitGroundMesh: failed to create the ground mesh\n");
        return;
    }

    // 장면 재진입 시 이전 프레임이 아직 참조 중인 머티리얼을 재사용한다.
    groundMaterial = materialManager.FindMaterial("_planetGround");
    if (!groundMaterial) {
        groundMaterial = materialManager.AllocMaterial("_planetGround");
        if (!groundMaterial->Create(
            "{ shaderTemplate \"Source/TestD3D12/Shaders/Lit/Lit\" properties { "
            "_BASECOLOR \"0\" _ROUGHNESS \"0\" roughnessFactor \"1\" "
            "_METALLIC \"0\" metallicFactor \"0\" _NORMAL \"0\" } }", nullptr)) {
            BE_WARNLOG("ScenePlanet::InitGroundMesh: failed to create the ground material\n");
            groundMaterial.reset();
            return;
        }
    }
    UpdateGroundAlbedo();
    SetGroundMeshEnabled(true);
}

BE1::Mat3x4 ScenePlanet::GetGroundTransform() const {
    BE1::Mat3x4 transform;
    transform.SetTRS(skyDesc.planetCenter, BE1::Mat3::identity, BE1::Vec3(BE1::KmToUnit(skyDesc.atmosphere.groundRadius)));
    return transform;
}

void ScenePlanet::UpdateGroundAlbedo() {
    const BE1::Vec3 &albedo = skyDesc.atmosphere.groundAlbedo;
    groundMaterial->SetPropertyValue("baseColorFactor", BE1::Color4(albedo.x, albedo.y, albedo.z, 1.0f));
}

void ScenePlanet::SetGroundMeshEnabled(bool enabled) {
    if (enabled == (groundHandle >= 0)) {
        return;
    }
    if (!enabled) {
        renderWorld->RemoveRenderObject(groundHandle);
        groundHandle = -1;
        return;
    }

    RenderObject::Desc desc;
    desc.worldMatrix = GetGroundTransform();
    desc.meshInstance = groundMesh;
    desc.aabb = groundMesh->GetAABB();
    desc.materials.Append(groundMaterial);
    groundHandle = renderWorld->AddRenderObject(desc);
}

void ScenePlanet::UpdateAtmosphereProfile() {
    static const AtmosphereSettings earth;
    AtmosphereSettings &atmosphere = skyDesc.atmosphere;
    const float thicknessKm = atmosphere.groundRadius * (atmosphereThicknessPercent * 0.01f);
    atmosphere.topRadius = atmosphere.groundRadius + thicknessKm;

    // 밀도 분포를 압축하고 계수는 반비례시켜 수직 광학 두께를 유지한다.
    const float scale = thicknessKm / (earth.topRadius - earth.groundRadius);
    const float invScale = 1.0f / scale;
    atmosphere.rayleighScaleHeight = earth.rayleighScaleHeight * scale;
    atmosphere.mieScaleHeight = earth.mieScaleHeight * scale;
    atmosphere.ozoneLayerCenterHeight = earth.ozoneLayerCenterHeight * scale;
    atmosphere.ozoneLayerHalfWidth = earth.ozoneLayerHalfWidth * scale;
    atmosphere.rayleighBaseScatteringCoeff = earth.rayleighBaseScatteringCoeff * (rayleighStrength * invScale);
    atmosphere.mieBaseScatteringCoeff = earth.mieBaseScatteringCoeff * (mieStrength * invScale);
    atmosphere.ozoneBaseAbsorptionCoeff = earth.ozoneBaseAbsorptionCoeff * (ozoneStrength * invScale);
}

void ScenePlanet::UpdateSunDirection() {
    // UI 는 태양을 향한 방향을, 광원의 axis[0] 은 빛이 진행하는 방향을 나타낸다.
    sunLight.axis = BE1::Angles(0.0f, sunElevation, sunAzimuth + 180.0f).ToMat3();
    if (sunLight.renderLightHandle >= 0) {
        renderWorld->UpdateRenderLightTransform(sunLight.renderLightHandle, sunLight.origin, sunLight.axis);
    }
}

#ifdef ENABLE_IMGUI
void ScenePlanet::BuildImGui() {
    ImGui::PushID("Planet");
    ImGui::PushItemWidth(ImGui::GetFontSize() * 13.0f);
    constexpr auto flags = ImGuiSliderFlags_AlwaysClamp;

    ImGui::SeparatorText("Planet");
    float &planetRadiusKm = skyDesc.atmosphere.groundRadius;
    const float distanceToCenter = (app.GetCameraOrigin() - skyDesc.planetCenter).Length();
    const float altitude = BE1::UnitToMeter(distanceToCenter - BE1::KmToUnit(planetRadiusKm));
    ImGui::Text("Altitude %.1f m", altitude);
    if (altitude < 0.0f) {
        ImGui::TextDisabled("Below ground.");
    }

    ImGui::BeginDisabled(!groundMaterial);
    bool showGround = groundHandle >= 0;
    if (ImGui::Checkbox("Ground mesh", &showGround)) {
        SetGroundMeshEnabled(showGround);
    }
    ImGui::SetItemTooltip("Render a lit sphere with surface depth. Turn it off to see the ground from the SkyView LUT.");
    ImGui::EndDisabled();

    const bool radiusChanged = ImGui::SliderFloat("Planet radius", &planetRadiusKm, 0.1f, 5.0f, "%.2f km", flags);
    bool profileChanged = radiusChanged;
    profileChanged |= ImGui::SliderFloat("Atmosphere thickness", &atmosphereThicknessPercent, 1.0f, 25.0f, "%.1f%%", flags);
    ImGui::SetItemTooltip("Atmosphere thickness as a percentage of the planet radius.\nRescales the Earth profile at constant vertical optical depth.");

    ImGui::SeparatorText("Sun");
    bool directionChanged = ImGui::SliderFloat("Azimuth", &sunAzimuth, 0.0f, 360.0f, "%.1f deg", flags);
    directionChanged |= ImGui::SliderFloat("Elevation", &sunElevation, -90.0f, 90.0f, "%.1f deg", flags);
    if (directionChanged) {
        UpdateSunDirection();
    }
    if (ImGui::SliderFloat("Illuminance", &sunLight.intensity, 0.0f, 20.0f, "%.2f lux", flags) && sunLight.renderLightHandle >= 0) {
        renderWorld->UpdateRenderLightLighting(sunLight.renderLightHandle, sunLight.linearColor, sunLight.intensity);
    }

    ImGui::SeparatorText("Sky Atmosphere");
    profileChanged |= ImGui::SliderFloat("Rayleigh strength", &rayleighStrength, 0.0f, 4.0f, "%.2f x", flags);
    profileChanged |= ImGui::SliderFloat("Mie strength", &mieStrength, 0.0f, 10.0f, "%.2f x", flags);
    profileChanged |= ImGui::SliderFloat("Ozone strength", &ozoneStrength, 0.0f, 3.0f, "%.2f x", flags);
    if (profileChanged) {
        UpdateAtmosphereProfile();
    }

    bool changed = profileChanged;
    changed |= ImGui::SliderFloat("Mie phase g", &skyDesc.atmosphere.miePhaseG, 0.0f, 0.95f, "%.3f", flags);
    const bool albedoChanged = ImGui::ColorEdit3("Ground albedo", skyDesc.atmosphere.groundAlbedo.Ptr(), ImGuiColorEditFlags_Float);
    changed |= albedoChanged;
    changed |= ImGui::Checkbox("Sun multiple scattering", &skyDesc.sunMultipleScattering);
    ImGui::BeginDisabled(!showGround);
    changed |= ImGui::Checkbox("Apply to directional light", &skyDesc.applyToDirectionalLight);
    ImGui::SetItemTooltip("Attenuate the sunlight reaching the ground through the atmosphere.");
    changed |= ImGui::Checkbox("Aerial Perspective", &skyDesc.aerialPerspective);
    ImGui::SetItemTooltip("Apply scattering and extinction between the camera and the ground mesh. Select the AP mode under Render > Sky Atmosphere.");
    ImGui::BeginDisabled(!skyDesc.aerialPerspective);
    changed |= ImGui::SliderFloat("AP Start Distance", &skyDesc.apStartDistance, 0.0f, 10000.0f, "%.1f m", flags | ImGuiSliderFlags_Logarithmic);
    ImGui::SetItemTooltip("Distance from the camera, including any travel through space before entering the atmosphere.");
    changed |= ImGui::SliderFloat("AP Optical Depth Scale", &skyDesc.apOpticalDepthScale, 0.0f, 3.0f, "%.2f x", flags);
    ImGui::SetItemTooltip("Higher values make distant surfaces look hazier. 1x uses the unscaled optical depth. 0x disables aerial perspective.");
    ImGui::EndDisabled();
    ImGui::EndDisabled();
    changed |= ImGui::Checkbox("Sun disk", &skyDesc.drawSunDisk);
    changed |= ImGui::SliderFloat("Night sky EV", &skyDesc.nightSkyExposureEV, -16.0f, 16.0f, "%.2f EV", flags);
    if (changed) {
        if (!renderWorld->UpdateSkyAtmosphere(skyDesc)) {
            ImGui::TextColored(ImVec4(1.0f, 1.0f, 0.0f, 1.0f), "Atmosphere settings were rejected.");
        } else {
            if (radiusChanged && groundHandle >= 0) {
                renderWorld->UpdateRenderObjectTransform(groundHandle, GetGroundTransform());
            }
            if (albedoChanged && groundMaterial) {
                UpdateGroundAlbedo();
            }
        }
    }

    ImGui::PopItemWidth();
    ImGui::PopID();
}
#endif
