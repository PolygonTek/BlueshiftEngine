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
#include "AtmosphereSkyViewLUT.h"

bool AtmosphereSkyViewLUT::LUTSettings::operator==(const LUTSettings &rhs) const {
    return width == rhs.width && height == rhs.height && sampleCount == rhs.sampleCount;
}

bool AtmosphereSkyViewLUT::ValidateSettings(const AtmosphereSettings &atmosphere, const LUTSettings &lut) {
    return atmosphere.IsValid() && lut.width >= 2 && lut.height >= 4 && (lut.height & 1u) == 0 && lut.width <= 16384 && lut.height <= 16384 && lut.sampleCount > 0;
}

bool AtmosphereSkyViewLUT::ValidateView(const AtmosphereSettings &atmosphere, float viewRadius, float lightZenithCosine) {
    return viewRadius >= atmosphere.groundRadius && lightZenithCosine >= -1.0f && lightZenithCosine <= 1.0f;
}

bool AtmosphereSkyViewLUT::SetSettings(const AtmosphereSettings &atmosphere, const LUTSettings &lut) {
    if (hasSettings && atmosphereSettings == atmosphere && lutSettings == lut) {
        return true;
    }

    if (!ValidateSettings(atmosphere, lut)) {
        return false;
    }

    atmosphereSettings = atmosphere;
    lutSettings = lut;

    shaderParams.skyViewLUT.size = uint2(lut.width, lut.height);
    shaderParams.skyViewLUT.sizeRcp = float2(1.0f / lut.width, 1.0f / lut.height);
    shaderParams.skyViewLUT.texelIndexScale = float2(1.0f / (lut.width - 1), 1.0f / (lut.height / 2 - 1));
    shaderParams.skyViewLUT.sampleCount = lut.sampleCount;
    shaderParams.skyViewLUT.sampleCountRcp = 1.0f / lut.sampleCount;
    shaderParams.mieBaseScatteringCoeff = float3(atmosphere.mieBaseScatteringCoeff);
    shaderParams.miePhaseG = atmosphere.miePhaseG;
    shaderParams.groundAlbedo = float3(atmosphere.groundAlbedo);

    hasSettings = true;
    dirty = true;

    UpdateViewParams();

    return true;
}

bool AtmosphereSkyViewLUT::SetView(float viewRadius, float lightZenithCosine) {
    if (!hasSettings || !ValidateView(atmosphereSettings, viewRadius, lightZenithCosine)) {
        return false;
    }

    if (hasView && this->viewRadius == viewRadius && this->lightZenithCosine == lightZenithCosine) {
        return true;
    }

    this->viewRadius = viewRadius;
    this->lightZenithCosine = lightZenithCosine;
    hasView = true;
    dirty = true;

    UpdateViewParams();

    return true;
}

void AtmosphereSkyViewLUT::UpdateViewParams() {
    if (!hasView || !ValidateView(atmosphereSettings, viewRadius, lightZenithCosine)) {
        return;
    }

    const float groundRadius = atmosphereSettings.groundRadius;
    const float topRadius = atmosphereSettings.topRadius;

    // 행성 중심에서 적분 시작점까지의 거리
    const float startRadius = BE1::Min(viewRadius, topRadius);

    shaderParams.viewRadius = viewRadius;
    shaderParams.lightZenithCosine = lightZenithCosine;
    shaderParams.lightZenithSine = BE1::Math::Sqrt(BE1::Max(1.0f - shaderParams.lightZenithCosine * shaderParams.lightZenithCosine, 0.0f));
    shaderParams.horizonCosine = -BE1::Math::Sqrt((startRadius - groundRadius) * (startRadius + groundRadius)) / startRadius;
    shaderParams.horizonAngle = BE1::Math::ACos(shaderParams.horizonCosine);
    shaderParams.groundAngle = BE1::Math::Pi - shaderParams.horizonAngle;
    shaderParams.groundAngleRcp = 1.0f / shaderParams.groundAngle;

    // 적분 시작점의 고도가 대기 두께의 절반을 넘으면 천정각 0..pi/2 구간의 할당 폭을 부드럽게 줄인다. (pi/2..horzonAngle 구간은 항상 할당)
    // 적분 시작점이 대기 상단인 경우: outwardAngleScale = 0.0f, skyAngle = horizonAngle - 90
    // 적분 시작점이 대기 중간~상단까지: outwardAngleScale = 0..1, skyAngle = horizonAngle - 0..90
    const float halfAtmosphereHeight = (topRadius - groundRadius) * 0.5f;
    const float heightToTop = topRadius - startRadius;
    shaderParams.outwardAngleScale = BE1::Math::SmoothStep(0.0f, halfAtmosphereHeight, heightToTop);

    // SkyView LUT 상단 절반에 매핑하는 전체 각도 범위
    shaderParams.skyAngle = shaderParams.horizonAngle - BE1::Math::HalfPi * (1.0f - shaderParams.outwardAngleScale);
    shaderParams.skyAngleRcp = 1.0f / shaderParams.skyAngle;
}

bool AtmosphereSkyViewLUT::IsReady() const {
    return !dirty && texture;
}

RHI::Texture *AtmosphereSkyViewLUT::GetTexture() const {
    return IsReady() ? texture : nullptr;
}

const AtmosphereSkyViewParams *AtmosphereSkyViewLUT::GetShaderParams() const {
    return IsReady() ? &shaderParams : nullptr;
}

bool AtmosphereSkyViewLUT::EnsureResources() {
    if (texture && texture->GetWidth() == lutSettings.width && texture->GetHeight() == lutSettings.height) {
        return true;
    }

    SharedPtr<BE1::Image> image = MakeShared<BE1::Image>();
    image->Init2DFromMemory(lutSettings.width, lutSettings.height, 1, BE1::Image::Format::R16G16B16A16_FLOAT, BE1::Image::GammaSpace::Linear, nullptr);
    RHI::Texture *newTexture = RHI::renderer->CreateTexture(RHI::TextureType::Texture2D, RHI::TextureFlag::ShaderResource | RHI::TextureFlag::UnorderedAccess,
        image, RHI::TextureMipInitMode::FromImage, {}, 1, RHI::GPUResourceState::ShaderResource);
    if (!newTexture) {
        return false;
    }

    Destroy();
    texture = newTexture;
    RHI::renderer->SetName(texture, "AtmosphereSkyViewLUT");
    return true;
}

void AtmosphereSkyViewLUT::Destroy() {
    if (texture) {
        RHI::renderer->DestroyTexture(texture);
        texture = nullptr;
    }
    transmittanceGeneration = 0;
    multipleScatteringGeneration = 0;
    dirty = true;
}
