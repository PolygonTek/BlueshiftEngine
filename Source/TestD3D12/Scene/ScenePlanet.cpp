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
#include "Render/Texture/TextureManager.h"
#include "Scene/ScenePlanet.h"

#ifdef ENABLE_IMGUI
#include "imgui/imgui.h"
#endif

void ScenePlanet::Init(RenderWorld *renderWorld, BE1::PhysicsWorld *) {
    this->renderWorld = renderWorld;

    // 별도 지표 메시 없이 SkyView LUT 의 구면 지표 반사광과 대기 산란을 관찰한다.
    skyDesc.planetCenter = BE1::Vec3::origin;
    skyDesc.atmosphere.groundRadius = 1.0f; // km
    skyDesc.atmosphere.groundAlbedo = BE1::Vec3(0.35f, 0.20f, 0.11f);
    skyDesc.applyToDirectionalLight = false;
    skyDesc.nightSkyTexture = textureManager.GetTexture("EngineTextures/NightSky/starmap_2020_8k.dds", Texture::Flag::HighQuality);
    UpdateAtmosphereProfile();
    renderWorld->AddSkyAtmosphere(skyDesc);

    sunLight.type = RenderLight::Type::Directional;
    sunLight.atmosphereRole = RenderLight::AtmosphereRole::Sun;
    sunLight.linearColor = BE1::Color3(1.0f, 0.891f, 0.860f);
    sunLight.intensity = 5.0f;
    UpdateSunDirection();
    sunLight.SetEnabled(renderWorld, true);

    app.SetCameraControlMode(App::CameraControlMode::Orbit);
    app.SetCameraPitchYaw(20.0f, 0.0f);
    app.SetCameraMaxDistance(FLT_MAX);
    app.SetCameraDistance(BE1::KmToUnit(4.0f * skyDesc.atmosphere.groundRadius));
}

void ScenePlanet::Shutdown() {
    if (renderWorld) {
        renderWorld->ClearScene();
        renderWorld = nullptr;
    }
    sunLight.renderLightHandle = -1;
    skyDesc.nightSkyTexture.reset();
}

void ScenePlanet::UpdateAtmosphereProfile() {
    static const AtmosphereSettings earth;
    AtmosphereSettings &atmosphere = skyDesc.atmosphere;
    const float heightKm = atmosphere.groundRadius * (profileHeightPercent * 0.01f);
    atmosphere.topRadius = atmosphere.groundRadius + heightKm;

    // 밀도 분포를 압축하고 계수는 반비례시켜 수직 광학 두께를 유지한다.
    const float scale = heightKm / (earth.topRadius - earth.groundRadius);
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

    bool profileChanged = ImGui::SliderFloat("Planet radius", &planetRadiusKm, 0.1f, 5.0f, "%.2f km", flags);
    profileChanged |= ImGui::SliderFloat("Density profile height", &profileHeightPercent, 1.0f, 25.0f, "%.1f%%", flags);
    ImGui::SetItemTooltip("Height as a percentage of the planet radius.\nRescales the Earth profile at constant vertical optical depth.");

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
    changed |= ImGui::ColorEdit3("Ground albedo", skyDesc.atmosphere.groundAlbedo.Ptr(), ImGuiColorEditFlags_Float);
    changed |= ImGui::Checkbox("Sun multiple scattering", &skyDesc.sunMultipleScattering);
    changed |= ImGui::Checkbox("Sun disk", &skyDesc.drawSunDisk);
    changed |= ImGui::SliderFloat("Night sky EV", &skyDesc.nightSkyExposureEV, -16.0f, 16.0f, "%.2f EV", flags);
    if (changed && !renderWorld->UpdateSkyAtmosphere(skyDesc)) {
        ImGui::TextColored(ImVec4(1.0f, 1.0f, 0.0f, 1.0f), "Atmosphere settings were rejected.");
    }

    ImGui::PopItemWidth();
    ImGui::PopID();
}
#endif
