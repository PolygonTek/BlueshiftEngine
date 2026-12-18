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

bool AtmosphereTransmittanceLUT::LUTSettings::IsValid() const {
    return width >= 2 && height >= 2 && width <= 16384 && height <= 16384 && sampleCount > 0;
}

bool AtmosphereTransmittanceLUT::LUTSettings::operator==(const LUTSettings &rhs) const {
    return width == rhs.width && height == rhs.height && sampleCount == rhs.sampleCount;
}

bool AtmosphereTransmittanceLUT::SetSettings(const LUTSettings &newSettings) {
    // 이미 검증한 설정과 같으면 재검증과 셰이더 상수 갱신을 생략한다.
    if (hasSettings && lutSettings == newSettings) {
        return true;
    }

    // 설정이 유효하지 않으면 기존 설정을 유지한다.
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
