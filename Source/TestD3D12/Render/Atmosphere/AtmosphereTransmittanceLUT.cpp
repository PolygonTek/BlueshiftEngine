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
#include "AtmosphereTransmittanceLUT.h"

bool AtmosphereTransmittanceLUT::LUTSettings::operator==(const LUTSettings &rhs) const {
    return width == rhs.width && height == rhs.height && sampleCount == rhs.sampleCount;
}

bool AtmosphereTransmittanceLUT::ValidateSettings(const AtmosphereSettings &atmosphere, const LUTSettings &lut) {
    return atmosphere.IsValid() && lut.width >= 2 && lut.height >= 2 && lut.width <= 16384 && lut.height <= 16384 && lut.sampleCount > 0;
}

AtmosphereTransmittanceLUT::~AtmosphereTransmittanceLUT() {
    Destroy();
}

bool AtmosphereTransmittanceLUT::SetSettings(const AtmosphereSettings &atmosphere, const LUTSettings &lut) {
    // 이미 검증한 설정과 같으면 재검증과 셰이더 상수 갱신을 생략한다.
    if (hasSettings && atmosphereSettings == atmosphere && lutSettings == lut) {
        return true;
    }

    // 설정이 유효하지 않으면 기존 설정을 유지한다.
    if (!ValidateSettings(atmosphere, lut)) {
        return false;
    }

    const bool transmittanceUnchanged = hasSettings && atmosphereSettings.HasSameTransmittanceSettings(atmosphere) && lutSettings == lut;
    atmosphereSettings = atmosphere;
    lutSettings = lut;

    if (transmittanceUnchanged) {
        return true;
    }

    const float atmosphereHeight = atmosphere.topRadius - atmosphere.groundRadius;

    shaderParams = {};
    shaderParams.atmosphere.groundRadius = atmosphere.groundRadius;
    shaderParams.atmosphere.topRadius = atmosphere.topRadius;
    shaderParams.atmosphere.atmosphereHeightRcp = 1.0f / atmosphereHeight;
    shaderParams.atmosphere.topHorizonDistance = BE1::Math::Sqrt(atmosphereHeight * (atmosphere.topRadius + atmosphere.groundRadius));
    shaderParams.atmosphere.rayleighScaleHeightRcp = 1.0f / atmosphere.rayleighScaleHeight;
    shaderParams.atmosphere.rayleighBaseExtinctionCoeff = float3(atmosphere.rayleighBaseScatteringCoeff);
    shaderParams.atmosphere.mieScaleHeightRcp = 1.0f / atmosphere.mieScaleHeight;
    shaderParams.atmosphere.mieBaseExtinctionCoeff = float3(atmosphere.mieBaseScatteringCoeff / atmosphere.mieSingleScatteringAlbedo);
    shaderParams.atmosphere.ozoneLayerCenterHeight = atmosphere.ozoneLayerCenterHeight;
    shaderParams.atmosphere.ozoneBaseAbsorptionCoeff = float3(atmosphere.ozoneBaseAbsorptionCoeff);
    shaderParams.atmosphere.ozoneLayerHalfWidthRcp = 1.0f / atmosphere.ozoneLayerHalfWidth;
    shaderParams.lut.size = uint2(lut.width, lut.height);
    shaderParams.lut.sizeRcp = float2(1.0f / lut.width, 1.0f / lut.height);
    shaderParams.lut.texelIndexScale = float2(1.0f / (lut.width - 1), 1.0f / (lut.height - 1));
    shaderParams.lut.sampleCount = lut.sampleCount;
    shaderParams.lut.sampleCountRcp = 1.0f / lut.sampleCount;

    hasSettings = true;
    dirty = true;
    return true;
}

bool AtmosphereTransmittanceLUT::IsReady() const {
    return !dirty && texture;
}

RHI::Texture *AtmosphereTransmittanceLUT::GetTexture() const {
    return IsReady() ? texture : nullptr;
}

const AtmosphereTransmittanceParams *AtmosphereTransmittanceLUT::GetShaderParams() const {
    return IsReady() ? &shaderParams : nullptr;
}

bool AtmosphereTransmittanceLUT::EnsureResources() {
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

    // 앞서 제출한 읽기 명령이 끝날 때까지 이전 리소스를 유지하도록 지연 해제한다.
    Destroy();

    texture = newTexture;
    RHI::renderer->SetName(texture, "AtmosphereTransmittanceLUT");
    return true;
}

void AtmosphereTransmittanceLUT::Destroy() {
    if (texture) {
        RHI::renderer->DestroyTexture(texture);
        texture = nullptr;
    }

    dirty = true;
}
