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
#include "RenderWorld.h"
#include "Render/RenderContext.h"
#include "Render/RenderSystem.h"
#include "Render/Mesh/MeshInstance.h"
#include "Shaders/Ocean/OceanInterop.h"

static bool HasAtmosphereLight(const BE1::Array<RenderLight *> &lights, bool includeMoon = true) {
    for (const RenderLight *light : lights) {
        if (!light) {
            continue;
        }

        const auto role = light->GetAtmosphereRole();
        if (role == RenderLight::AtmosphereRole::Sun || (includeMoon && role == RenderLight::AtmosphereRole::Moon)) {
            return true;
        }
    }
    return false;
}

static bool ValidateLightAssignment(const BE1::Array<RenderLight *> &lights, RenderLight::Type type, RenderLight::AtmosphereRole role, const RenderLight *excluded = nullptr) {
    if (role == RenderLight::AtmosphereRole::None) {
        return true;
    }

    if (type != RenderLight::Type::Directional) {
        BE_WARNLOG("Only directional lights can have an atmosphere role\n");
        return false;
    }

    for (const RenderLight *light : lights) {
        if (light && light != excluded && light->GetAtmosphereRole() == role) {
            BE_WARNLOG("Only one directional light per atmosphere role is supported\n");
            return false;
        }
    }
    return true;
}

RenderWorld::RenderWorld() {
    renderObjects.Reserve(65536);
    renderObjects.SetGranularity(4096);

    textMesh.SetCoordFrame(GuiMesh::CoordFrame::CoordFrame3D);

    debugLineColor.Set(0, 0, 0, 0);
    debugFillColor.Set(0, 0, 0, 0);
}

RenderWorld::~RenderWorld() {
    ClearScene();
}

void RenderWorld::BeginFrame() {
    assert(BE1::Engine::IsInMainThread());
    assert(!frameActive);

    if (IsSkyAtmosphereEnabled() && RenderContext::activeContext) {
        const RenderFrame *frame = RenderContext::activeContext->GetCurrentFrontendFrame();
        UpdateAtmosphereLUTSettings(frame->GetRenderFrameSettings().atmosphereLUTSettings);
    }

    frameActive = true;
    frameIndex++;

    ExpireDebugPrimitives(BE1::PlatformTime::Microseconds());

    if (RenderContext::activeContext) {
        renderSystem->GetProbeBakeSystem().CapturePendingSky(this);
    }
}

void RenderWorld::EndFrame() {
    assert(BE1::Engine::IsInMainThread());
    assert(frameActive);

    frameActive = false;
}

void RenderWorld::ClearScene(ClearFlag clearFlags) {
    assert(BE1::Engine::IsInMainThread());
    assert(!frameActive);

    if (BE1::HasFlag(clearFlags, ClearFlag::EnvironmentLight)) {
        if (renderSystem) {
            renderSystem->GetProbeBakeSystem().CancelEnvironmentLightProbeBake(this);
        }

        if (hasEnvironmentLight) {
            envLight.Reset();
            hasEnvironmentLight = false;
        }
    }

    const bool skyChanged = hasEnvironmentLight && !envLight.GetDesc().radianceCubeMap && IsSkyAtmosphereEnabled() &&
        (BE1::HasFlag(clearFlags, ClearFlag::SkyAtmosphere) || (BE1::HasFlag(clearFlags, ClearFlag::RenderLights) && HasAtmosphereLight(renderLights)));

    if (BE1::HasFlag(clearFlags, ClearFlag::RenderObjects)) {
        renderObjects.DeleteContents(true);
    }

    if (BE1::HasFlag(clearFlags, ClearFlag::RenderLights)) {
        renderLights.DeleteContents(true);
        numLocalLights = 0;
    }

    if (BE1::HasFlag(clearFlags, ClearFlag::OceanSurface) && hasOceanSurface) {
        oceanSurface = OceanSurface();
        hasOceanSurface = false;
    }

    if (BE1::HasFlag(clearFlags, ClearFlag::HeightFog)) {
        heightFog = HeightFog();
        hasHeightFog = false;
    }

    if (BE1::HasFlag(clearFlags, ClearFlag::LocalFogVolumes)) {
        localFogVolumes.DeleteContents(true);
    }

    if (BE1::HasFlag(clearFlags, ClearFlag::SkyAtmosphere)) {
        skyAtmosphere = SkyAtmosphere();
        hasSkyAtmosphere = false;
    }

    if (skyChanged) {
        OnSkyLightingChanged();
    }
}

void RenderWorld::UpdateAtmosphereLUTSettings(const AtmosphereLUTSettings &newSettings) {
    const bool transmittanceChanged = atmosphereLUTSettings.transmittance != newSettings.transmittance;
    const bool skyViewChanged = atmosphereLUTSettings.skyView != newSettings.skyView;

    if (!transmittanceChanged && !skyViewChanged && atmosphereLUTSettings.multipleScattering == newSettings.multipleScattering) {
        // 모든 LUT 설정이 동일하면 업데이트를 생략한다.
        return;
    }

    atmosphereLUTSettings = newSettings;

    bool skyChanged;
    if (transmittanceChanged || skyViewChanged) {
        // 태양과 달은 두 LUT 를 모두 사용하고, 밤하늘은 투과율 LUT 만 사용한다.
        skyChanged = (transmittanceChanged && skyAtmosphere.GetDesc().nightSkyTexture) || HasAtmosphereLight(renderLights);
    } else {
        // 다중 산란 LUT 설정만 바뀐 경우에는 이 LUT 를 사용하는 태양이 있을 때만 하늘과 환경광을 갱신한다.
        skyChanged = skyAtmosphere.GetDesc().sunMSEnabled && HasAtmosphereLight(renderLights, false);
    }

    if (skyChanged) {
        OnSkyLightingChanged();
    }
}

bool RenderWorld::AddSkyAtmosphere(const SkyAtmosphere::Desc &desc) {
    assert(BE1::Engine::IsInMainThread());
    assert(!frameActive);

    if (hasSkyAtmosphere) {
        BE_WARNLOG("RenderWorld::AddSkyAtmosphere: only one sky atmosphere is supported\n");
        return false;
    }

    if (!skyAtmosphere.Update(desc)) {
        BE_WARNLOG("RenderWorld::AddSkyAtmosphere: invalid descriptor\n");
        return false;
    }

    hasSkyAtmosphere = true;

    if (desc.enabled) {
        OnSkyLightingChanged();
    }
    return true;
}

bool RenderWorld::UpdateSkyAtmosphere(const SkyAtmosphere::Desc &desc) {
    assert(BE1::Engine::IsInMainThread());
    assert(!frameActive);

    if (!hasSkyAtmosphere) {
        BE_WARNLOG("RenderWorld::UpdateSkyAtmosphere: missing atmosphere\n");
        return false;
    }

    // 환경광 캡처에는 대기 산란과 밤하늘이 포함된다. 천체 원반은 제외한다.
    const SkyAtmosphere::Desc &previousDesc = skyAtmosphere.GetDesc();
    const bool skyChanged = (previousDesc.enabled || desc.enabled) &&
        (!previousDesc.HasSameScatteringSettings(desc) ||
         ((previousDesc.extendSkyBelowHorizon || desc.extendSkyBelowHorizon) && !previousDesc.HasSameHorizonSettings(desc)) ||
         ((previousDesc.nightSkyTexture || desc.nightSkyTexture) && !previousDesc.HasSameNightSkySettings(desc)));

    if (!skyAtmosphere.Update(desc)) {
        BE_WARNLOG("RenderWorld::UpdateSkyAtmosphere: invalid descriptor\n");
        return false;
    }

    if (skyChanged) {
        OnSkyLightingChanged();
    }

    return true;
}

void RenderWorld::RemoveSkyAtmosphere() {
    assert(BE1::Engine::IsInMainThread());
    assert(!frameActive);

    if (!hasSkyAtmosphere) {
        return;
    }

    const bool wasEnabled = skyAtmosphere.GetDesc().enabled;
    skyAtmosphere = SkyAtmosphere();
    hasSkyAtmosphere = false;

    if (wasEnabled) {
        OnSkyLightingChanged();
    }
}

RenderObject *RenderWorld::GetRenderObject(int index) const {
    if (index < 0 || index >= renderObjects.Count()) {
        BE_WARNLOG("RenderWorld::GetRenderObject: index %i > %i\n", index, renderObjects.Count() - 1);
        return nullptr;
    }

    RenderObject *renderObject = renderObjects[index];
    if (!renderObject) {
        BE_WARNLOG("RenderWorld::GetRenderObject: index %i is nullptr\n", index);
        return nullptr;
    }

    return renderObject;
}

int RenderWorld::AddRenderObject(const RenderObject::Desc &desc) {
    assert(BE1::Engine::IsInMainThread());
    assert(!frameActive);

    int index = renderObjects.FindNull();
    if (index == -1) {
        index = renderObjects.Append(nullptr);
    }

    RenderObject *renderObject = new RenderObject;
    renderObject->index = index;
    renderObjects[index] = renderObject;

    renderObject->Update(desc, RenderObject::Desc::UpdateFlag::All);
    return index;
}

RenderObject *RenderWorld::GetRenderObjectForUpdate(int index, const char *functionName) const {
    assert(BE1::Engine::IsInMainThread());
    assert(!frameActive);

    if (!renderObjects.IsValidIndex(index)) {
        BE_WARNLOG("%s: invalid index %i\n", functionName, index);
        return nullptr;
    }

    RenderObject *renderObject = renderObjects[index];
    if (!renderObject) {
        BE_WARNLOG("%s: index %i is nullptr\n", functionName, index);
        return nullptr;
    }

    return renderObject;
}

void RenderWorld::UpdateRenderObject(int index, const RenderObject::Desc &desc, RenderObject::Desc::UpdateFlag updateFlags) {
    RenderObject *renderObject = GetRenderObjectForUpdate(index, "RenderWorld::UpdateRenderObject");
    if (!renderObject) {
        return;
    }

    const bool transformChanged = BE1::HasFlag(updateFlags, RenderObject::Desc::UpdateFlag::Transform);
    if (transformChanged) {
        CapturePrevWorldMatrix(renderObject);
    }

    renderObject->Update(desc, updateFlags);
}

void RenderWorld::UpdateRenderObjectFlags(int index, RenderObject::Flag flags) {
    RenderObject *renderObject = GetRenderObjectForUpdate(index, "RenderWorld::UpdateRenderObjectFlags");
    if (renderObject) {
        renderObject->UpdateFlags(flags);
    }
}

void RenderWorld::UpdateRenderObjectLayer(int index, uint8_t layer) {
    RenderObject *renderObject = GetRenderObjectForUpdate(index, "RenderWorld::UpdateRenderObjectLayer");
    if (renderObject) {
        renderObject->UpdateLayer(layer);
    }
}

void RenderWorld::UpdateRenderObjectTransform(int index, const BE1::Mat3x4 &worldMatrix) {
    RenderObject *renderObject = GetRenderObjectForUpdate(index, "RenderWorld::UpdateRenderObjectTransform");
    if (!renderObject) {
        return;
    }

    CapturePrevWorldMatrix(renderObject);
    renderObject->UpdateTransform(worldMatrix);
}

void RenderWorld::UpdateRenderObjectBounds(int index, const BE1::AABB &aabb) {
    RenderObject *renderObject = GetRenderObjectForUpdate(index, "RenderWorld::UpdateRenderObjectBounds");
    if (renderObject) {
        renderObject->UpdateBounds(aabb);
    }
}

void RenderWorld::UpdateRenderObjectMesh(int index, const SharedPtr<MeshInstance> &meshInstance) {
    RenderObject *renderObject = GetRenderObjectForUpdate(index, "RenderWorld::UpdateRenderObjectMesh");
    if (renderObject) {
        renderObject->UpdateMesh(meshInstance);
    }
}

void RenderWorld::UpdateRenderObjectSkeleton(int index, const SharedPtr<Skeleton> &skeleton) {
    RenderObject *renderObject = GetRenderObjectForUpdate(index, "RenderWorld::UpdateRenderObjectSkeleton");
    if (renderObject) {
        renderObject->UpdateSkeleton(skeleton);
    }
}

void RenderWorld::UpdateRenderObjectMeshLOD(int index, int lodLevel) {
    RenderObject *renderObject = GetRenderObjectForUpdate(index, "RenderWorld::UpdateRenderObjectMeshLOD");
    if (renderObject) {
        renderObject->UpdateMeshLOD(lodLevel);
    }
}

void RenderWorld::UpdateRenderObjectMaterials(int index, const BE1::Array<SharedPtr<Material>> &materials) {
    RenderObject *renderObject = GetRenderObjectForUpdate(index, "RenderWorld::UpdateRenderObjectMaterials");
    if (renderObject) {
        renderObject->UpdateMaterials(materials);
    }
}

void RenderWorld::UpdateRenderObjectFadeOpacity(int index, float fadeOpacity) {
    RenderObject *renderObject = GetRenderObjectForUpdate(index, "RenderWorld::UpdateRenderObjectFadeOpacity");
    if (renderObject) {
        renderObject->UpdateFadeOpacity(fadeOpacity);
    }
}

void RenderWorld::UpdateRenderObjectFont(int index, const SharedPtr<Font> &font) {
    RenderObject *renderObject = GetRenderObjectForUpdate(index, "RenderWorld::UpdateRenderObjectFont");
    if (renderObject) {
        renderObject->UpdateFont(font);
    }
}

void RenderWorld::UpdateRenderObjectText(int index, const BE1::Str &text) {
    RenderObject *renderObject = GetRenderObjectForUpdate(index, "RenderWorld::UpdateRenderObjectText");
    if (renderObject) {
        renderObject->UpdateText(text);
    }
}

void RenderWorld::UpdateRenderObjectTextStyle(int index, const RenderObject::TextDesc &textDesc) {
    RenderObject *renderObject = GetRenderObjectForUpdate(index, "RenderWorld::UpdateRenderObjectTextStyle");
    if (renderObject) {
        renderObject->UpdateTextStyle(textDesc);
    }
}

void RenderWorld::RemoveRenderObject(int index) {
    assert(BE1::Engine::IsInMainThread());
    assert(!frameActive);

    if (!renderObjects.IsValidIndex(index)) {
        BE_WARNLOG("RenderWorld::RemoveRenderObject: invalid index %i\n", index);
        return;
    }

    RenderObject *renderObject = renderObjects[index];
    if (!renderObject) {
        BE_WARNLOG("RenderWorld::RemoveRenderObject: index %i is nullptr\n", index);
        return;
    }

    delete renderObjects[index];
    renderObjects[index] = nullptr;
}

RenderLight *RenderWorld::GetRenderLight(int index) const {
    if (index < 0 || index >= renderLights.Count()) {
        BE_WARNLOG("RenderWorld::GetRenderLight: index %i > %i\n", index, renderLights.Count() - 1);
        return nullptr;
    }

    RenderLight *renderLight = renderLights[index];
    if (!renderLight) {
        BE_WARNLOG("RenderWorld::GetRenderLight: index %i is nullptr\n", index);
        return nullptr;
    }

    return renderLight;
}

int RenderWorld::AddRenderLight(const RenderLight::Desc &desc) {
    assert(BE1::Engine::IsInMainThread());
    assert(!frameActive);

    if (!ValidateLightAssignment(renderLights, desc.type, desc.atmosphereRole)) {
        return -1;
    }

    int index = renderLights.FindNull();
    if (index == -1) {
        index = renderLights.Append(nullptr);
    }

    RenderLight *renderLight = new RenderLight;
    static uint64_t nextLightId = 0;
    renderLight->lightId = ++nextLightId;
    renderLight->index = index;
    renderLights[index] = renderLight;

    renderLight->Update(desc, RenderLight::Desc::UpdateFlag::All);
    if (desc.type != RenderLight::Type::Directional) {
        ++numLocalLights;
    }

    if (IsSkyAtmosphereEnabled() && renderLight->GetAtmosphereRole() != RenderLight::AtmosphereRole::None) {
        OnSkyLightingChanged();
    }
    return index;
}

RenderLight *RenderWorld::GetRenderLightForUpdate(int index, const char *functionName) const {
    assert(BE1::Engine::IsInMainThread());
    assert(!frameActive);

    if (!renderLights.IsValidIndex(index)) {
        BE_WARNLOG("%s: invalid index %i\n", functionName, index);
        return nullptr;
    }

    RenderLight *renderLight = renderLights[index];
    if (!renderLight) {
        BE_WARNLOG("%s: index %i is nullptr\n", functionName, index);
        return nullptr;
    }

    return renderLight;
}

void RenderWorld::UpdateRenderLight(int index, const RenderLight::Desc &desc, RenderLight::Desc::UpdateFlag updateFlags) {
    RenderLight *renderLight = GetRenderLightForUpdate(index, "RenderWorld::UpdateRenderLight");
    if (!renderLight) {
        return;
    }

    using UpdateFlag = RenderLight::Desc::UpdateFlag;
    using AtmosphereRole = RenderLight::AtmosphereRole;

    const auto previousType = renderLight->GetType();
    const auto previousRole = renderLight->GetAtmosphereRole();
    const auto nextType = BE1::HasFlag(updateFlags, UpdateFlag::Shape) ? desc.type : previousType;
    const bool isLocal = nextType != RenderLight::Type::Directional;

    auto nextRole = previousRole;
    if (BE1::HasFlag(updateFlags, UpdateFlag::AtmosphereRole)) {
        nextRole = desc.atmosphereRole;
    } else if (isLocal) {
        nextRole = AtmosphereRole::None;
    }

    const bool roleChanged = nextRole != previousRole;
    if (nextType != previousType || roleChanged) {
        if (!ValidateLightAssignment(renderLights, nextType, nextRole, renderLight)) {
            return;
        }

        const bool wasLocal = previousType != RenderLight::Type::Directional;
        if (!wasLocal && isLocal) {
            ++numLocalLights;
        } else if (wasLocal && !isLocal) {
            --numLocalLights;
        }
    }

    const bool checkSkyLighting = nextRole != AtmosphereRole::None && BE1::HasAnyFlag(updateFlags, UpdateFlag::Transform | UpdateFlag::Lighting);
    if (!IsSkyAtmosphereEnabled() || (!roleChanged && !checkSkyLighting)) {
        renderLight->Update(desc, updateFlags);
        return;
    }

    // 하늘 캡처에는 천체 역할, 방향과 intensityRGB 만 영향을 준다.
    const auto previousDirection = renderLight->desc.axis[0];
    const auto previousIntensityRGB = renderLight->intensityRGB;

    renderLight->Update(desc, updateFlags);

    if (roleChanged ||
        previousDirection != renderLight->desc.axis[0] ||
        previousIntensityRGB != renderLight->intensityRGB) {
        OnSkyLightingChanged();
    }
}

void RenderWorld::UpdateRenderLightFlags(int index, RenderLight::Flag flags) {
    RenderLight *renderLight = GetRenderLightForUpdate(index, "RenderWorld::UpdateRenderLightFlags");
    if (renderLight) {
        renderLight->UpdateFlags(flags);
    }
}

void RenderWorld::UpdateRenderLightLayer(int index, uint8_t layer) {
    RenderLight *renderLight = GetRenderLightForUpdate(index, "RenderWorld::UpdateRenderLightLayer");
    if (renderLight) {
        renderLight->UpdateLayer(layer);
    }
}

void RenderWorld::UpdateRenderLightTransform(int index, const BE1::Vec3 &origin, const BE1::Mat3 &axis) {
    RenderLight *renderLight = GetRenderLightForUpdate(index, "RenderWorld::UpdateRenderLightTransform");
    if (renderLight) {
        const bool skyDirectionChanged = IsSkyAtmosphereEnabled() && renderLight->GetAtmosphereRole() != RenderLight::AtmosphereRole::None && renderLight->desc.axis[0] != axis[0];

        renderLight->UpdateTransform(origin, axis);

        if (skyDirectionChanged) {
            OnSkyLightingChanged();
        }
    }
}

void RenderWorld::UpdateRenderLightShape(int index, RenderLight::Type type, float range, float zNear, float innerConeAngle, float outerConeAngle) {
    RenderLight *renderLight = GetRenderLightForUpdate(index, "RenderWorld::UpdateRenderLightShape");
    if (!renderLight) {
        return;
    }

    const bool wasLocal = renderLight->GetType() != RenderLight::Type::Directional;
    const bool isLocal = type != RenderLight::Type::Directional;
    if (!wasLocal && isLocal) {
        ++numLocalLights;
    } else if (wasLocal && !isLocal) {
        --numLocalLights;
    }

    // Changing to a local light clears its atmosphere role.
    const bool skyChanged = IsSkyAtmosphereEnabled() && renderLight->GetAtmosphereRole() != RenderLight::AtmosphereRole::None && isLocal;

    renderLight->UpdateShape(type, range, zNear, innerConeAngle, outerConeAngle);

    if (skyChanged) {
        OnSkyLightingChanged();
    }
}

void RenderWorld::UpdateRenderLightLighting(int index, const BE1::Color3 &linearColor, float intensity) {
    RenderLight *renderLight = GetRenderLightForUpdate(index, "RenderWorld::UpdateRenderLightLighting");
    if (!renderLight) {
        return;
    }

    if (!IsSkyAtmosphereEnabled() || renderLight->GetAtmosphereRole() == RenderLight::AtmosphereRole::None) {
        renderLight->UpdateLighting(linearColor, intensity);
        return;
    }

    const BE1::Color3 previousIntensityRGB = renderLight->intensityRGB;

    renderLight->UpdateLighting(linearColor, intensity);

    const bool skyChanged = previousIntensityRGB != renderLight->intensityRGB;

    if (skyChanged) {
        OnSkyLightingChanged();
    }
}

void RenderWorld::UpdateRenderLightFogScatteringIntensity(int index, float fogScatteringIntensity) {
    RenderLight *renderLight = GetRenderLightForUpdate(index, "RenderWorld::UpdateRenderLightFogScatteringIntensity");
    if (renderLight) {
        renderLight->UpdateFogScatteringIntensity(fogScatteringIntensity);
    }
}

void RenderWorld::UpdateRenderLightShadow(int index, float shadowConstantBias, float shadowNormalBias) {
    RenderLight *renderLight = GetRenderLightForUpdate(index, "RenderWorld::UpdateRenderLightShadow");
    if (renderLight) {
        renderLight->UpdateShadow(shadowConstantBias, shadowNormalBias);
    }
}

void RenderWorld::RemoveRenderLight(int index) {
    assert(BE1::Engine::IsInMainThread());
    assert(!frameActive);

    if (!renderLights.IsValidIndex(index)) {
        BE_WARNLOG("RenderWorld::RemoveRenderLight: invalid index %i\n", index);
        return;
    }

    RenderLight *renderLight = renderLights[index];
    if (!renderLight) {
        BE_WARNLOG("RenderWorld::RemoveRenderLight: index %i is nullptr\n", index);
        return;
    }

    const bool wasAtmosphereLight = IsSkyAtmosphereEnabled() && renderLight->GetAtmosphereRole() != RenderLight::AtmosphereRole::None;
    if (renderLight->GetType() != RenderLight::Type::Directional) {
        --numLocalLights;
    }
    delete renderLights[index];
    renderLights[index] = nullptr;

    if (wasAtmosphereLight) {
        OnSkyLightingChanged();
    }
}

bool RenderWorld::AddEnvironmentLight(const EnvironmentLight::Desc &desc) {
    assert(BE1::Engine::IsInMainThread());
    assert(!frameActive);

    if (hasEnvironmentLight) {
        BE_WARNLOG("RenderWorld::AddEnvironmentLight: only one environment light is supported\n");
        return false;
    }

    envLight.Update(desc);
    hasEnvironmentLight = true;

    if (desc.enabled && !desc.radianceCubeMap) {
        renderSystem->GetProbeBakeSystem().ScheduleEnvironmentLightProbeBake(this, ProbeBakeSystem::BakeMode::Full);
    }
    return true;
}

void RenderWorld::UpdateEnvironmentLight(const EnvironmentLight::Desc &desc) {
    assert(BE1::Engine::IsInMainThread());
    assert(!frameActive);

    if (!hasEnvironmentLight) {
        BE_WARNLOG("RenderWorld::UpdateEnvironmentLight: no environment light has been added\n");
        return;
    }

    const bool wasEnabled = envLight.GetDesc().enabled;
    const bool radianceCubeMapChanged = envLight.GetDesc().radianceCubeMap != desc.radianceCubeMap;

    const bool bakeInputsChanged = envLight.Update(desc);

    // 외부 큐브맵이 변경되었거나, 환경광이 비활성화되었다면 진행 중인 베이크를 취소한다.
    if (radianceCubeMapChanged || (wasEnabled && !desc.enabled)) {
        renderSystem->GetProbeBakeSystem().CancelEnvironmentLightProbeBake(this);
    }

    // 환경광이 활성화되었고, 외부 큐브맵이 없으며, 입력이 변경되어 베이크가 필요하다면 예약한다.
    if (desc.enabled && !desc.radianceCubeMap && (bakeInputsChanged || !wasEnabled) && envLight.NeedsRegeneration()) {
        // 하늘 캡처 설정만 변경된 경우에는 time slice 방식으로 베이크한다.
        const ProbeBakeSystem::BakeMode bakeMode = radianceCubeMapChanged || !wasEnabled ? ProbeBakeSystem::BakeMode::Full : ProbeBakeSystem::BakeMode::TimeSliced;
        renderSystem->GetProbeBakeSystem().ScheduleEnvironmentLightProbeBake(this, bakeMode);
    }
}

// SH 는 두 cubemap 과 같은 원본 radiance 의 3-band RGB 계수 9개 (float4) 이며, 환경광 회전/색상/강도를 포함하지 않는다.
// SH 버퍼의 Primary SRV 는 Buffer<float4> 이고, 사용 시 ShaderResource 상태여야 한다.
// SH 를 생략하면 환경광의 이전 SH 참조를 비워 fog 환경광 산란을 비활성화한다.
bool RenderWorld::SetEnvironmentLightBakedCubeMaps(const SharedPtr<Texture> &diffuseIrradianceCubeMap, const SharedPtr<Texture> &specularPrefilteredCubeMap, const SharedPtr<RHI::Buffer> &radianceSHCoefficients) {
    assert(BE1::Engine::IsInMainThread());
    assert(!frameActive);

    if (!hasEnvironmentLight) {
        BE_WARNLOG("RenderWorld::SetEnvironmentLightBakedCubeMaps: no environment light has been added\n");
        return false;
    }

    envLight.SetBakedCubeMaps(diffuseIrradianceCubeMap, specularPrefilteredCubeMap, radianceSHCoefficients);
    renderSystem->GetProbeBakeSystem().CancelEnvironmentLightProbeBake(this);
    return true;
}

bool RenderWorld::MarkEnvironmentLightForRegeneration(bool force) {
    assert(BE1::Engine::IsInMainThread());
    assert(!frameActive);

    if (!hasEnvironmentLight) {
        if (force) {
            BE_WARNLOG("RenderWorld::RequestEnvironmentLightCubemapRegeneration: no environment light has been added\n");
        }
        return false;
    }

    const EnvironmentLight::Desc &desc = envLight.GetDesc();
    if (!force && desc.radianceCubeMap) {
        return false;
    }

    envLight.MarkRegenerationNeeded();
    return force || desc.enabled;
}

void RenderWorld::OnSkyLightingChanged() {
    if (MarkEnvironmentLightForRegeneration(false)) {
        renderSystem->GetProbeBakeSystem().ScheduleEnvironmentLightProbeBake(this, ProbeBakeSystem::BakeMode::TimeSliced);
    }
}

void RenderWorld::RequestEnvironmentLightCubemapRegeneration(bool force) {
    if (MarkEnvironmentLightForRegeneration(force)) {
        renderSystem->GetProbeBakeSystem().ScheduleEnvironmentLightProbeBake(this, ProbeBakeSystem::BakeMode::Full);
    }
}

void RenderWorld::RemoveEnvironmentLight() {
    assert(BE1::Engine::IsInMainThread());
    assert(!frameActive);

    if (!hasEnvironmentLight) {
        BE_WARNLOG("RenderWorld::RemoveEnvironmentLight: no environment light has been added\n");
        return;
    }

    renderSystem->GetProbeBakeSystem().CancelEnvironmentLightProbeBake(this);
    envLight.Reset();
    hasEnvironmentLight = false;
}

bool RenderWorld::AddHeightFog(const HeightFog::Desc &desc) {
    assert(BE1::Engine::IsInMainThread());
    assert(!frameActive);

    if (hasHeightFog) {
        BE_WARNLOG("RenderWorld::AddHeightFog: only one height fog is supported\n");
        return false;
    }

    if (!desc.IsValid()) {
        BE_WARNLOG("RenderWorld::AddHeightFog: invalid descriptor\n");
        return false;
    }

    heightFog.Update(desc);
    hasHeightFog = true;
    return true;
}

bool RenderWorld::UpdateHeightFog(const HeightFog::Desc &desc) {
    assert(BE1::Engine::IsInMainThread());
    assert(!frameActive);

    if (!hasHeightFog) {
        BE_WARNLOG("RenderWorld::UpdateHeightFog: no height fog has been added\n");
        return false;
    }

    if (!desc.IsValid()) {
        BE_WARNLOG("RenderWorld::UpdateHeightFog: invalid descriptor\n");
        return false;
    }

    heightFog.Update(desc);
    return true;
}

void RenderWorld::RemoveHeightFog() {
    assert(BE1::Engine::IsInMainThread());
    assert(!frameActive);

    heightFog = HeightFog();
    hasHeightFog = false;
}

const LocalFogVolume *RenderWorld::GetLocalFogVolume(int index) const {
    if (!localFogVolumes.IsValidIndex(index)) {
        BE_WARNLOG("RenderWorld::GetLocalFogVolume: invalid index %i\n", index);
        return nullptr;
    }

    return localFogVolumes[index];
}

int RenderWorld::AddLocalFogVolume(const LocalFogVolume::Desc &desc) {
    assert(BE1::Engine::IsInMainThread());
    assert(!frameActive);

    if (!desc.IsValid()) {
        BE_WARNLOG("RenderWorld::AddLocalFogVolume: invalid descriptor\n");
        return -1;
    }

    LocalFogVolume *volume = new LocalFogVolume;
    if (!volume->Update(desc)) {
        BE_WARNLOG("RenderWorld::AddLocalFogVolume: invalid world bounds\n");
        delete volume;
        return -1;
    }

    int index = localFogVolumes.FindNull();
    if (index == -1) {
        index = localFogVolumes.Append(nullptr);
    }
    volume->index = index;
    localFogVolumes[index] = volume;
    return index;
}

bool RenderWorld::UpdateLocalFogVolume(int index, const LocalFogVolume::Desc &desc) {
    assert(BE1::Engine::IsInMainThread());
    assert(!frameActive);

    if (!localFogVolumes.IsValidIndex(index) || !localFogVolumes[index]) {
        BE_WARNLOG("RenderWorld::UpdateLocalFogVolume: invalid index %i\n", index);
        return false;
    }

    if (!desc.IsValid()) {
        BE_WARNLOG("RenderWorld::UpdateLocalFogVolume: invalid descriptor\n");
        return false;
    }

    if (!localFogVolumes[index]->Update(desc)) {
        BE_WARNLOG("RenderWorld::UpdateLocalFogVolume: invalid world bounds\n");
        return false;
    }
    return true;
}

void RenderWorld::RemoveLocalFogVolume(int index) {
    assert(BE1::Engine::IsInMainThread());
    assert(!frameActive);

    if (!localFogVolumes.IsValidIndex(index) || !localFogVolumes[index]) {
        BE_WARNLOG("RenderWorld::RemoveLocalFogVolume: invalid index %i\n", index);
        return;
    }

    delete localFogVolumes[index];
    localFogVolumes[index] = nullptr;
}

bool RenderWorld::AddOceanSurface(const OceanSurface::Desc &desc) {
    assert(BE1::Engine::IsInMainThread());
    assert(!frameActive);

    if (hasOceanSurface) {
        BE_WARNLOG("RenderWorld::AddOceanSurface: only one ocean surface is supported\n");
        return false;
    }

    if (!desc.IsValid()) {
        BE_WARNLOG("RenderWorld::AddOceanSurface: invalid descriptor\n");
        return false;
    }

    oceanSurface.Update(desc);
    hasOceanSurface = true;
    return true;
}

bool RenderWorld::UpdateOceanSurface(const OceanSurface::Desc &desc) {
    assert(BE1::Engine::IsInMainThread());
    assert(!frameActive);

    if (!hasOceanSurface) {
        BE_WARNLOG("RenderWorld::UpdateOceanSurface: no ocean surface has been added\n");
        return false;
    }

    if (!desc.IsValid()) {
        BE_WARNLOG("RenderWorld::UpdateOceanSurface: invalid descriptor\n");
        return false;
    }

    oceanSurface.Update(desc);
    return true;
}

void RenderWorld::RemoveOceanSurface() {
    assert(BE1::Engine::IsInMainThread());
    assert(!frameActive);

    if (!hasOceanSurface) {
        BE_WARNLOG("RenderWorld::RemoveOceanSurface: no ocean surface has been added\n");
        return;
    }

    oceanSurface = OceanSurface();
    hasOceanSurface = false;
}

bool RenderWorld::SetOceanSurfaceQueries(const OceanSurfaceQueryInput *queries, uint32_t queryCount) {
    assert(BE1::Engine::IsInMainThread());
    assert(!frameActive);

    if (!hasOceanSurface) {
        BE_WARNLOG("RenderWorld::SetOceanSurfaceQueries: no ocean surface has been added\n");
        return false;
    }

    if ((queryCount > 0 && !queries) || queryCount > GpuOceanSurface::MaxQueryCount) {
        BE_WARNLOG("RenderWorld::SetOceanSurfaceQueries: invalid query data or count %u\n", queryCount);
        return false;
    }

    oceanSurface.queries.SetCount(static_cast<int>(queryCount), false);
    if (queryCount > 0) {
        BE1::simdProcessor->Memcpy(oceanSurface.queries.Ptr(), queries, queryCount * sizeof(OceanSurfaceQueryInput));
    }
    return true;
}

bool RenderWorld::GetSurfaceHeightRange(float &minimumHeight, float &maximumHeight) const {
    if (!hasOceanSurface) {
        return false;
    }

    const GpuOceanSurface::Settings &surfaceSettings = oceanSurface.GetDesc().surface;
    minimumHeight = surfaceSettings.height - surfaceSettings.maxDisplacement;
    maximumHeight = surfaceSettings.height + surfaceSettings.maxDisplacement;
    return true;
}

bool RenderWorld::SubmitQueries(const BE1::PhysBuoyancySurfaceQuery *queries, uint32_t queryCount) {
    assert(BE1::Engine::IsInMainThread());
    assert(!frameActive);

    if (!hasOceanSurface || (queryCount > 0 && !queries) || queryCount > GpuOceanSurface::MaxQueryCount) {
        return false;
    }

    oceanSurface.queries.SetCount(static_cast<int>(queryCount), false);

    for (uint32_t queryIndex = 0; queryIndex < queryCount; ++queryIndex) {
        const BE1::PhysBuoyancySurfaceQuery &sourceQuery = queries[queryIndex];
        OceanSurfaceQueryInput &destinationQuery = oceanSurface.queries[queryIndex];
        destinationQuery.worldPositionXY = float2(sourceQuery.worldPosition);
        destinationQuery.sampleDiameter = sourceQuery.sampleDiameter;
        destinationQuery.queryId = sourceQuery.queryId;
    }
    return true;
}

bool RenderWorld::GetQueryResult(uint32_t queryId, BE1::PhysBuoyancySurfaceQueryResult &result) const {
    if (!hasOceanSurface || !renderSystem) {
        return false;
    }

    OceanSurfaceQueryResult oceanResult;
    if (!renderSystem->GetGpuOceanSurface().GetQueryResult(queryId, oceanResult)) {
        return false;
    }

    result.surfacePosition.Set(oceanResult.surfacePosition.x, oceanResult.surfacePosition.y, oceanResult.surfacePosition.z);
    result.surfaceNormal.Set(oceanResult.surfaceNormal.x, oceanResult.surfaceNormal.y, oceanResult.surfaceNormal.z);
    return true;
}

void RenderWorld::CapturePrevWorldMatrix(RenderObject *renderObject) {
    const uint64_t previousFrameIndex = frameIndex;
    if (previousFrameIndex == 0) {
        return;
    }

    // 직전 프레임에 렌더링되지 않은 오브젝트는 이전 월드 매트릭스를 캡처하지 않는다.
    if (renderObject->visibleFrameIndex != previousFrameIndex) {
        return;
    }

    if (renderObject->prevWorldMatrixFrameIndex == previousFrameIndex) {
        return;
    }

    renderObject->prevWorldMatrix = renderObject->desc.worldMatrix;
    renderObject->prevWorldMatrixFrameIndex = previousFrameIndex;
}
