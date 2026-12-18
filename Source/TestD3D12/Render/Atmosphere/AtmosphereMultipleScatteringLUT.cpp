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
#include "AtmosphereMultipleScatteringLUT.h"

bool AtmosphereMultipleScatteringLUT::LUTSettings::IsValid() const {
    return width >= 2 && height >= 2 && width <= 16384 && height <= 16384 && sampleCount > 0;
}

bool AtmosphereMultipleScatteringLUT::LUTSettings::operator==(const LUTSettings &rhs) const {
    return width == rhs.width && height == rhs.height && sampleCount == rhs.sampleCount;
}

bool AtmosphereMultipleScatteringLUT::SetSettings(const LUTSettings &newSettings) {
    if (hasSettings && lutSettings == newSettings) {
        return true;
    }

    // 유효하지 않은 입력은 기존 설정과 생성 상태를 바꾸지 않는다.
    if (!newSettings.IsValid()) {
        return false;
    }

    lutSettings = newSettings;

    shaderParams.lut.size = uint2(newSettings.width, newSettings.height);
    shaderParams.lut.sizeRcp = float2(1.0f / newSettings.width, 1.0f / newSettings.height);
    shaderParams.lut.texelIndexScale = float2(1.0f / (newSettings.width - 1), 1.0f / (newSettings.height - 1));
    shaderParams.lut.sampleCount = newSettings.sampleCount;
    shaderParams.lut.sampleCountRcp = 1.0f / newSettings.sampleCount;

    hasSettings = true;
    dirty = true;
    return true;
}

bool AtmosphereMultipleScatteringLUT::CanReuse(uint64_t inputGeneration, const float3 &groundAlbedo) const {
    // 등방성 근사에는 Mie phase G 가 사용되지 않으므로 투과율 외에는 지표면 반사율만 비교한다.
    return IsReady() && transmittanceGeneration == inputGeneration && ShaderTypes::Equal(shaderParams.groundAlbedo, groundAlbedo);
}

bool AtmosphereMultipleScatteringLUT::EnsureResources() {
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
    RHI::renderer->SetName(texture, "AtmosphereMultipleScatteringLUT");
    return true;
}

void AtmosphereMultipleScatteringLUT::Destroy() {
    if (texture) {
        RHI::renderer->DestroyTexture(texture);
        texture = nullptr;
    }
    transmittanceGeneration = 0;
    dirty = true;
}
