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
    renderWorld->AddSkyAtmosphere(GetScaledSkyDesc());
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

SkyAtmosphere::Desc ScenePlanet::GetScaledSkyDesc() const {
    SkyAtmosphere::Desc scaled = skyDesc;
    AtmosphereSettings &atmosphere = scaled.atmosphere;
    const float thicknessKm = atmosphere.groundRadius * (atmosphereThicknessPercent * 0.01f);
    atmosphere.topRadius = atmosphere.groundRadius + thicknessKm;

    // 밀도 분포를 압축하고 계수는 반비례시켜 수직 광학 두께를 유지한다.
    constexpr float referenceThicknessKm = 100.0f;
    const float scale = thicknessKm / referenceThicknessKm;
    const float invScale = 1.0f / scale;
    atmosphere.rayleighScaleHeight *= scale;
    atmosphere.mieScaleHeight *= scale;
    atmosphere.ozoneLayerCenterHeight *= scale;
    atmosphere.ozoneLayerHalfWidth *= scale;
    atmosphere.rayleighScatteringScale *= invScale;
    atmosphere.mieScatteringScale *= invScale;
    atmosphere.mieAbsorptionScale *= invScale;
    atmosphere.ozoneAbsorptionScale *= invScale;
    return scaled;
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

    const bool radiusChanged = ImGui::SliderFloat("Radius", &planetRadiusKm, 0.1f, 5.0f, "%.2f km", flags);
    bool changed = radiusChanged;
    changed |= ImGui::SliderFloat("Atmosphere thickness", &atmosphereThicknessPercent, 1.0f, 25.0f, "%.1f%%", flags);
    ImGui::SetItemTooltip("Atmosphere thickness as a percentage of the planet radius.\nRescales the Earth profile at constant vertical optical depth.");

    ImGui::SeparatorText("Sun");
    bool directionChanged = ImGui::SliderFloat("Azimuth", &sunAzimuth, 0.0f, 360.0f, "%.1f deg", flags);
    directionChanged |= ImGui::SliderFloat("Elevation", &sunElevation, -90.0f, 90.0f, "%.1f deg", flags);
    if (directionChanged) {
        UpdateSunDirection();
    }
    bool lightingChanged = ImGui::ColorEdit3("Color", sunLight.linearColor.Ptr(), ImGuiColorEditFlags_Float);
    lightingChanged |= ImGui::SliderFloat("Illuminance", &sunLight.intensity, 0.0f, 20.0f, "%.2f lux", flags);
    if (lightingChanged && sunLight.renderLightHandle >= 0) {
        renderWorld->UpdateRenderLightLighting(sunLight.renderLightHandle, sunLight.linearColor, sunLight.intensity);
    }

    ImGui::SeparatorText("Sky Atmosphere");
    AtmosphereSettings &atmosphere = skyDesc.atmosphere;

    changed |= ImGui::Checkbox("Enabled", &skyDesc.enabled);
    ImGui::BeginDisabled(!skyDesc.enabled || !showGround);
    changed |= ImGui::Checkbox("Apply to directional light", &skyDesc.applyToDirectionalLight);
    ImGui::SetItemTooltip("Attenuate the sunlight reaching the ground through the atmosphere.");
    ImGui::EndDisabled();
    changed |= ImGui::Checkbox("Sun multiple scattering", &skyDesc.sunMSEnabled);
    const bool albedoChanged = ImGui::ColorEdit3("Ground albedo", skyDesc.atmosphere.groundAlbedo.Ptr(), ImGuiColorEditFlags_Float);
    changed |= albedoChanged;

    ImGui::Spacing();

    constexpr auto sectionFlags = ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_SpanAvailWidth;
    constexpr auto preciseFlags = flags | ImGuiSliderFlags_NoRoundToFormat;
    constexpr auto scaleFlags = preciseFlags | ImGuiSliderFlags_Logarithmic;

    // 색과 배율을 따로 편집하여 배율을 0 으로 내려도 기존 색을 유지한다.
    if (ImGui::TreeNodeEx("Rayleigh", sectionFlags)) {
        changed |= ImGui::ColorEdit3("Scattering color", atmosphere.rayleighScatteringColor.Ptr(), ImGuiColorEditFlags_Float);
        ImGui::SetItemTooltip("Linear RGB weights for scattering by air molecules.");
        changed |= ImGui::SliderFloat("Scattering scale", &atmosphere.rayleighScatteringScale, 0.0f, 2.0f, "%.7f /km", scaleFlags);
        ImGui::SetItemTooltip("Molecular scattering at ground level.");
        changed |= ImGui::SliderFloat("Scale height", &atmosphere.rayleighScaleHeight, 0.1f, 100.0f, "%.2f km", preciseFlags);
        ImGui::SetItemTooltip("Height at which molecular density falls to 1/e of its ground value. Scales with atmosphere thickness from a 100 km reference.");
        ImGui::TreePop();
    }

    if (ImGui::TreeNodeEx("Mie", sectionFlags)) {
        changed |= ImGui::ColorEdit3("Scattering color", atmosphere.mieScatteringColor.Ptr(), ImGuiColorEditFlags_Float);
        ImGui::SetItemTooltip("Linear RGB weights for light scattered by aerosols.");
        changed |= ImGui::SliderFloat("Scattering scale", &atmosphere.mieScatteringScale, 0.0f, 5.0f, "%.7f /km", scaleFlags);
        ImGui::SetItemTooltip("Aerosol scattering at ground level.");

        changed |= ImGui::ColorEdit3("Absorption color", atmosphere.mieAbsorptionColor.Ptr(), ImGuiColorEditFlags_Float);
        ImGui::SetItemTooltip("Higher values remove more light from the corresponding RGB channels.");
        changed |= ImGui::SliderFloat("Absorption scale", &atmosphere.mieAbsorptionScale, 0.0f, 5.0f, "%.7f /km", scaleFlags);
        ImGui::SetItemTooltip("Aerosol absorption at ground level.");
        changed |= ImGui::SliderFloat("Scale height", &atmosphere.mieScaleHeight, 0.1f, 100.0f, "%.2f km", preciseFlags);
        ImGui::SetItemTooltip("Height at which aerosol density falls to 1/e of its ground value. Scales with atmosphere thickness from a 100 km reference.");
        changed |= ImGui::SliderFloat("Phase g", &skyDesc.atmosphere.miePhaseG, 0.0f, 0.95f, "%.3f", flags);
        ImGui::TreePop();
    }

    if (ImGui::TreeNodeEx("Ozone", sectionFlags)) {
        changed |= ImGui::ColorEdit3("Absorption color", atmosphere.ozoneAbsorptionColor.Ptr(), ImGuiColorEditFlags_Float);
        ImGui::SetItemTooltip("Linear RGB weights for light absorbed by the ozone layer.");
        changed |= ImGui::SliderFloat("Absorption scale", &atmosphere.ozoneAbsorptionScale, 0.0f, 0.2f, "%.7f /km", scaleFlags);
        ImGui::SetItemTooltip("Absorption at the center of the ozone layer. The default settings correspond to 300 DU.");
        changed |= ImGui::SliderFloat("Center height", &atmosphere.ozoneLayerCenterHeight, 0.0f, 60.0f, "%.2f km", preciseFlags);
        ImGui::SetItemTooltip("Height of maximum ozone density. Scales with atmosphere thickness from a 100 km reference.");
        changed |= ImGui::SliderFloat("Half width", &atmosphere.ozoneLayerHalfWidth, 0.1f, 20.0f, "%.2f km", preciseFlags);
        ImGui::SetItemTooltip("Distance from the layer center to zero ozone density. Scales with atmosphere thickness from a 100 km reference.");
        ImGui::TreePop();
    }

    if (ImGui::TreeNodeEx("Aerial Perspective", sectionFlags)) {
        ImGui::BeginDisabled(!skyDesc.enabled || !showGround);
        changed |= ImGui::Checkbox("Enabled", &skyDesc.apEnabled);
        ImGui::SetItemTooltip("Apply scattering and extinction between the camera and the ground mesh. Select the AP mode under Render > Sky Atmosphere.");
        ImGui::BeginDisabled(!skyDesc.apEnabled);
        changed |= ImGui::SliderFloat("Start distance", &skyDesc.apStartDistance, 0.0f, 10000.0f, "%.1f m", flags | ImGuiSliderFlags_Logarithmic);
        ImGui::SetItemTooltip("Distance from the camera, including any travel through space before entering the atmosphere.");
        changed |= ImGui::SliderFloat("Optical depth scale", &skyDesc.apOpticalDepthScale, 0.0f, 5.0f, "%.2f x", flags);
        ImGui::SetItemTooltip("Higher values make distant surfaces look hazier. 1x uses the unscaled optical depth. 0x disables aerial perspective.");
        ImGui::EndDisabled();
        ImGui::EndDisabled();
        ImGui::TreePop();
    }

    ImGui::Spacing();

    if (ImGui::TreeNodeEx("Sun disk", sectionFlags)) {
        changed |= ImGui::Checkbox("Enabled", &skyDesc.drawSunDisk);
        changed |= ImGui::SliderAngle("Angular radius", &skyDesc.sunDiskAngularRadius, 0.05f, 2.0f, "%.3f deg", preciseFlags);
        ImGui::SetItemTooltip("Apparent radius of the sun. A larger disk has lower surface brightness at the same illuminance.");
        changed |= ImGui::SliderFloat("Exposure EV", &skyDesc.sunDiskExposureEV, -16.0f, 16.0f, "%.2f EV", flags);
        ImGui::SetItemTooltip("Adjusts the sun disk brightness before bloom and tone mapping. +1 EV doubles its luminance. Scene lighting uses the light's illuminance.");
        ImGui::TreePop();
    }

    if (ImGui::TreeNodeEx("Night sky", sectionFlags)) {
        changed |= ImGui::Checkbox("Enabled", &skyDesc.nightSkyEnabled);
        ImGui::BeginDisabled(!skyDesc.UsesNightSky());
        changed |= ImGui::SliderFloat("Exposure EV", &skyDesc.nightSkyExposureEV, -16.0f, 16.0f, "%.2f EV", flags);
        ImGui::SetItemTooltip("Adjusts the panorama brightness. +1 EV doubles its luminance.");
        ImGui::EndDisabled();
        ImGui::TreePop();
    }

    if (changed) {
        if (!renderWorld->UpdateSkyAtmosphere(GetScaledSkyDesc())) {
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

    ImGui::PopID();
}
#endif
