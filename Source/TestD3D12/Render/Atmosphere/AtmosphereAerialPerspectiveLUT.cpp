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
#include "AtmosphereAerialPerspectiveLUT.h"
#include "Render/RenderInternal.h"
#include "Render/RenderUtils.h"
#include <cmath>

bool AtmosphereAerialPerspectiveLUT::LUTSettings::IsValid() const {
    return width >= 2 && width <= 2048 && height >= 2 && height <= 2048 && sliceCount > 0 && sliceCount < 2048 &&
        samplesPerSlice > 0 && samplesPerSlice <= UINT32_MAX / sliceCount && maxDistance > 0.0f;
}

bool AtmosphereAerialPerspectiveLUT::LUTSettings::operator==(const LUTSettings &rhs) const {
    return width == rhs.width && height == rhs.height && sliceCount == rhs.sliceCount && samplesPerSlice == rhs.samplesPerSlice && maxDistance == rhs.maxDistance;
}

bool AtmosphereAerialPerspectiveLUT::SetSettings(const LUTSettings &newSettings, float startDistanceKm) {
    if (hasSettings && lutSettings == newSettings && shaderParams.startDistanceKm == startDistanceKm) {
        return true;
    }

    if (!newSettings.IsValid() || !(startDistanceKm >= 0.0f && startDistanceKm < newSettings.maxDistance)) {
        return false;
    }

    lutSettings = newSettings;

    shaderParams.startDistanceKm = startDistanceKm;
    shaderParams.lut.packedSize = newSettings.width | (newSettings.height << 16);
    shaderParams.lut.sliceDistanceScale = (newSettings.maxDistance - startDistanceKm) / float(newSettings.sliceCount * newSettings.sliceCount);
    shaderParams.lut.sliceCount = newSettings.sliceCount;
    shaderParams.lut.samplesPerSlice = newSettings.samplesPerSlice;

    hasSettings = true;
    dirty = true;
    return true;
}

bool AtmosphereAerialPerspectiveLUT::MatchesView(const FrameCamera &camera) const {
    const FrameAtmosphereSky &frameSky = camera.atmosphereSky;

    const AerialPerspectiveCommonParams &cachedParams = shaderParams.common;
    if (cachedParams.viewRadius != frameSky.viewRadius || !ShaderTypes::Equal(cachedParams.planetUp, frameSky.planetUp) ||
        shaderParams.lightMask != frameSky.atmosphereLightMask || viewAxis != camera.axis || projectionScaleBiasXY != camera.projectionScaleBiasXY) {
        return false;
    }

    for (uint32_t lightIndex = 0; lightIndex < AtmosphereMaxLights; ++lightIndex) {
        if (frameSky.atmosphereLightMask & BIT(lightIndex)) {
            const AerialPerspectiveLight &cachedLight = cachedParams.lights[lightIndex];
            const FrameAtmosphereLight &light = frameSky.atmosphereLights[lightIndex];

            if (!ShaderTypes::Equal(cachedLight.direction, float3(light.direction)) ||
                !ShaderTypes::Equal(cachedLight.illuminance, float3(light.illuminance))) {
                return false;
            }
        }
    }
    return true;
}

void AtmosphereAerialPerspectiveLUT::UpdateViewParams(const FrameCamera &camera) {
    viewAxis = camera.axis;
    projectionScaleBiasXY = camera.projectionScaleBiasXY;

    const float invWidth = 1.0f / lutSettings.width;
    const float invHeight = 1.0f / lutSettings.height;

    const BE1::Vec3 &forward = viewAxis[EngineAxis::Forward];

    // 카메라 전방 거리 1 에 위치한 평면에서의 반폭 길이 월드 공간 벡터.
    const BE1::Vec3 right = -viewAxis[EngineAxis::Left] / projectionScaleBiasXY.x;
    const BE1::Vec3 up = viewAxis[EngineAxis::Up] / projectionScaleBiasXY.y;

    // 카메라 전방 거리 1 에 위치한 평면에서 좌측 상단 텍셀 중심을 향하는 월드 공간 벡터.
    shaderParams.rayDir00 = float3(forward + right * (invWidth - 1.0f - projectionScaleBiasXY.z) + up * (1.0f - invHeight - projectionScaleBiasXY.w));

    // 카메라 전방 거리 1 에 위치한 평면에서 한 texel 이동하는 월드 공간 벡터.
    shaderParams.rayStepX = float3(right * (2.0f * invWidth));
    shaderParams.rayStepY = float3(up * (-2.0f * invHeight));

    const FrameAtmosphereSky &frameSky = camera.atmosphereSky;
    const float groundRadius = frameSky.atmosphereSettings.groundRadius;
    shaderParams.horizonDistance = BE1::Math::Sqrt((frameSky.viewRadius - groundRadius) * (frameSky.viewRadius + groundRadius));
    shaderParams.lightMask = frameSky.atmosphereLightMask;
}

bool AtmosphereAerialPerspectiveLUT::EnsureResources() {
    // 각 슬라이스 경계에 누적 적분 결과를 저장하므로 텍스처 깊이는 슬라이스 개수보다 1 크다.
    const uint32_t depth = lutSettings.sliceCount + 1;
    if (texture && texture->GetWidth() == lutSettings.width && texture->GetHeight() == lutSettings.height && texture->GetDepth() == depth) {
        return true;
    }

    SharedPtr<BE1::Image> image = MakeShared<BE1::Image>();
    image->Init3DFromMemory(lutSettings.width, lutSettings.height, depth, 1, BE1::Image::Format::R16G16B16A16_FLOAT, BE1::Image::GammaSpace::Linear, nullptr);
    RHI::Texture *newTexture = RHI::renderer->CreateTexture(RHI::TextureType::Texture3D, RHI::TextureFlag::ShaderResource | RHI::TextureFlag::UnorderedAccess,
        image, RHI::TextureMipInitMode::FromImage, {}, 1, RHI::GPUResourceState::ShaderResource);
    if (!newTexture) {
        return false;
    }

    Destroy();

    texture = newTexture;
    RHI::renderer->SetName(texture, "AtmosphereAerialPerspectiveLUT");
    return true;
}

void AtmosphereAerialPerspectiveLUT::Destroy() {
    if (texture) {
        RHI::renderer->DestroyTexture(texture);
        texture = nullptr;
    }

    transmittanceGeneration = 0;
    msGeneration = 0;
    dirty = true;
}
