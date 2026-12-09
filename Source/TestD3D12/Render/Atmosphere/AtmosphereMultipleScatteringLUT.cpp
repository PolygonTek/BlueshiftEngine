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

bool AtmosphereMultipleScatteringLUT::LUTSettings::operator==(const LUTSettings &rhs) const {
    return width == rhs.width && height == rhs.height && sampleCount == rhs.sampleCount;
}

bool AtmosphereMultipleScatteringLUT::ValidateSettings(const AtmosphereSettings &atmosphere, const LUTSettings &lut) {
    return atmosphere.IsValid() && lut.width >= 2 && lut.height >= 2 && lut.width <= 16384 && lut.height <= 16384 && lut.sampleCount > 0;
}

bool AtmosphereMultipleScatteringLUT::SetSettings(const AtmosphereSettings &atmosphere, const LUTSettings &lut) {
    if (hasSettings && atmosphereSettings == atmosphere && lutSettings == lut) {
        return true;
    }

    // 유효하지 않은 입력은 기존 설정과 생성 상태를 바꾸지 않는다.
    if (!ValidateSettings(atmosphere, lut)) {
        return false;
    }

    const bool scatteringUnchanged = hasSettings && atmosphereSettings.HasSameMultipleScatteringSettings(atmosphere) && lutSettings == lut;
    atmosphereSettings = atmosphere;
    lutSettings = lut;

    // 등방성 근사에는 Mie phase G 가 사용되지 않으므로 그 값만 바뀌면 재생성을 생략한다.
    if (scatteringUnchanged) {
        return true;
    }

    shaderParams.mieBaseScatteringCoeff = float3(atmosphere.mieBaseScatteringCoeff);
    shaderParams.groundAlbedo = float3(atmosphere.groundAlbedo);
    shaderParams.lut.size = uint2(lut.width, lut.height);
    shaderParams.lut.sizeRcp = float2(1.0f / lut.width, 1.0f / lut.height);
    shaderParams.lut.texelIndexScale = float2(1.0f / (lut.width - 1), 1.0f / (lut.height - 1));
    shaderParams.lut.sampleCount = lut.sampleCount;
    shaderParams.lut.sampleCountRcp = 1.0f / lut.sampleCount;

    hasSettings = true;
    dirty = true;
    return true;
}

bool AtmosphereMultipleScatteringLUT::IsReady() const {
    return !dirty && texture;
}

RHI::Texture *AtmosphereMultipleScatteringLUT::GetTexture() const {
    return IsReady() ? texture : nullptr;
}

const AtmosphereMultipleScatteringParams *AtmosphereMultipleScatteringLUT::GetShaderParams() const {
    return IsReady() ? &shaderParams : nullptr;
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
