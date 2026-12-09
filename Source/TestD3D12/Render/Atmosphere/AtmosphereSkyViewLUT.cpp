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
    return width == rhs.width && height == rhs.height && sampleCount == rhs.sampleCount && multipleScattering == rhs.multipleScattering;
}

bool AtmosphereSkyViewLUT::ValidateSettings(const AtmosphereSettings &atmosphere, const LUTSettings &lut) {
    return atmosphere.IsValid() && lut.width >= 2 && lut.height >= 4 && (lut.height & 1u) == 0 && lut.width <= 16384 && lut.height <= 16384 && lut.sampleCount > 0;
}

bool AtmosphereSkyViewLUT::ValidateView(const AtmosphereSettings &atmosphere, float viewRadius, float sunZenithCosine) {
    return viewRadius >= atmosphere.groundRadius && viewRadius < atmosphere.topRadius && sunZenithCosine >= -1.0f && sunZenithCosine <= 1.0f;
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

    shaderParams.skyViewLut.size = uint2(lut.width, lut.height);
    shaderParams.skyViewLut.sizeRcp = float2(1.0f / lut.width, 1.0f / lut.height);
    shaderParams.skyViewLut.texelIndexScale = float2(1.0f / (lut.width - 1), 1.0f / (lut.height / 2 - 1));
    shaderParams.skyViewLut.sampleCount = lut.sampleCount;
    shaderParams.skyViewLut.sampleCountRcp = 1.0f / lut.sampleCount;
    shaderParams.multipleScatteringEnabled = lut.multipleScattering ? 1u : 0u;
    shaderParams.mieBaseScatteringCoeff = float3(atmosphere.mieBaseScatteringCoeff);
    shaderParams.miePhaseG = atmosphere.miePhaseG;

    hasSettings = true;
    dirty = true;

    UpdateViewParams();

    return true;
}

bool AtmosphereSkyViewLUT::SetView(float viewRadius, float sunZenithCosine) {
    if (!hasSettings || !ValidateView(atmosphereSettings, viewRadius, sunZenithCosine)) {
        return false;
    }

    if (hasView && this->viewRadius == viewRadius && this->sunZenithCosine == sunZenithCosine) {
        return true;
    }

    this->viewRadius = viewRadius;
    this->sunZenithCosine = sunZenithCosine;
    hasView = true;
    dirty = true;

    UpdateViewParams();

    return true;
}

void AtmosphereSkyViewLUT::UpdateViewParams() {
    if (!hasView || !ValidateView(atmosphereSettings, viewRadius, sunZenithCosine)) {
        return;
    }

    const float groundRadius = atmosphereSettings.groundRadius;

    shaderParams.viewRadius = viewRadius;
    shaderParams.sunZenithCosine = sunZenithCosine;
    shaderParams.sunZenithSine = BE1::Math::Sqrt(BE1::Max(1.0f - shaderParams.sunZenithCosine * shaderParams.sunZenithCosine, 0.0f));
    shaderParams.horizonCosine = -BE1::Math::Sqrt((viewRadius - groundRadius) * (viewRadius + groundRadius)) / viewRadius;
    shaderParams.horizonAngle = BE1::Math::ACos(shaderParams.horizonCosine);
    shaderParams.horizonAngleRcp = 1.0f / shaderParams.horizonAngle;
    shaderParams.groundAngle = BE1::Math::Pi - shaderParams.horizonAngle;
    shaderParams.groundAngleRcp = 1.0f / shaderParams.groundAngle;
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
