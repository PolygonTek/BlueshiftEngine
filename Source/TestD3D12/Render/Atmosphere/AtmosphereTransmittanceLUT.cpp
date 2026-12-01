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
#include "Profiler.h"
#include "AtmosphereTransmittanceLUT.h"
#include "Render/ShaderPipeline/ShaderPipelineBootstrap.h"
#include "Render/ShaderPipeline/ShaderPipeline.h"
#include "Render/ShaderPipeline/ShaderPipelineCache.h"
#include "Render/ShaderPipeline/ShaderTemplateManager.h"

AtmosphereTransmittanceLUT::AtmosphereSettings::AtmosphereSettings() :
    // 지구 반지름 약 6,360 km
    groundRadius(6360000.0f),
    // 지구 대기권 높이 약 100 km
    topRadius(6460000.0f),
    // Rayleigh 산란 높이 스케일: 고도가 8 km 높아질 때마다 밀도가 이전의 약 37 % 로 감소
    rayleighScaleHeight(8000.0f),
    // 1013.25 hPa, 288.15 K(15°C) 조건하의 대표 파장 (680/550/440 nm) 에서의 Rayleigh 산란 계수 (단위 1/m)
    rayleighBaseScatteringCoeff(4.847e-6f, 1.149e-5f, 2.870e-5f),
    // Mie 산란 높이 스케일: 고도가 1.2 km 높아질 때마다 밀도가 이전의 약 37 % 로 감소
    mieScaleHeight(1200.0f),
    // 대표 파장 (680/550/440 nm) 에서의 Mie 산란 계수 (단위 1/m)
    mieBaseScatteringCoeff(3.996e-6f),
    // Mie 산란 비율 90%
    mieSingleScatteringAlbedo(0.9f) {
}

bool AtmosphereTransmittanceLUT::AtmosphereSettings::operator==(const AtmosphereSettings &rhs) const {
    return groundRadius == rhs.groundRadius && topRadius == rhs.topRadius &&
        rayleighScaleHeight == rhs.rayleighScaleHeight && mieScaleHeight == rhs.mieScaleHeight &&
        rayleighBaseScatteringCoeff == rhs.rayleighBaseScatteringCoeff && mieBaseScatteringCoeff == rhs.mieBaseScatteringCoeff &&
        mieSingleScatteringAlbedo == rhs.mieSingleScatteringAlbedo;
}

bool AtmosphereTransmittanceLUT::LUTSettings::operator==(const LUTSettings &rhs) const {
    return width == rhs.width && height == rhs.height && sampleCount == rhs.sampleCount;
}

// 입력값의 유한성과 기본 범위만 검사한다.
bool AtmosphereTransmittanceLUT::ValidateSettings(const AtmosphereSettings &atmosphere, const LUTSettings &lut) {
    if (!BE1::Math::IsFinite(atmosphere.groundRadius) || !BE1::Math::IsFinite(atmosphere.topRadius) ||
        atmosphere.groundRadius <= 0.0f || atmosphere.topRadius <= atmosphere.groundRadius ||
        !BE1::Math::IsFinite(atmosphere.rayleighScaleHeight) || atmosphere.rayleighScaleHeight <= 0.0f ||
        !BE1::Math::IsFinite(atmosphere.mieScaleHeight) || atmosphere.mieScaleHeight <= 0.0f ||
        !atmosphere.rayleighBaseScatteringCoeff.IsFinite() || !atmosphere.mieBaseScatteringCoeff.IsFinite() ||
        !BE1::Math::IsFinite(atmosphere.mieSingleScatteringAlbedo) ||
        atmosphere.mieSingleScatteringAlbedo <= 0.0f || atmosphere.mieSingleScatteringAlbedo > 1.0f ||
        lut.width < 2 || lut.height < 2 || lut.width > 16384 || lut.height > 16384 || lut.sampleCount == 0) {
        return false;
    }

    for (int channel = 0; channel < 3; ++channel) {
        if (atmosphere.rayleighBaseScatteringCoeff[channel] < 0.0f || atmosphere.mieBaseScatteringCoeff[channel] < 0.0f) {
            return false;
        }
    }
    return true;
}

void AtmosphereTransmittanceLUT::Init() {
    if (!hasSettings) {
        SetSettings(atmosphereSettings, lutSettings);
    }

    shaderTemplate = shaderTemplateManager.CreateComputeShaderTemplate("_genAtmosphereTransmittanceLUTShader", RHI::Renderer::MinimumShaderModel(), "Atmosphere/GenTransmittanceLUT.hlsl", "Source/TestD3D12/Shaders");
    pipeline = shaderPipelineCache.GetComputePipeline(shaderTemplate, {}, true);
}

void AtmosphereTransmittanceLUT::Shutdown() {
    DestroyResources();

    pipeline.reset();
    shaderTemplate.reset();
}

void AtmosphereTransmittanceLUT::TrackBootstrapPipelines(ShaderPipelineBootstrap &bootstrap) const {
    bootstrap.TrackPipeline("AtmosphereTransmittanceLUT", pipeline);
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

    atmosphereSettings = atmosphere;
    lutSettings = lut;

    const float atmosphereHeight = atmosphere.topRadius - atmosphere.groundRadius;

    shaderParams = {};
    shaderParams.atmosphere.groundRadius = atmosphere.groundRadius;
    shaderParams.atmosphere.topRadius = atmosphere.topRadius;
    shaderParams.atmosphere.atmosphereHeightRcp = 1.0f / atmosphereHeight;
    shaderParams.atmosphere.topHorizonDistance = BE1::Math::Sqrt(atmosphereHeight * (atmosphere.topRadius + atmosphere.groundRadius));
    shaderParams.atmosphere.rayleighScaleHeightRcp = 1.0f / atmosphere.rayleighScaleHeight;
    shaderParams.atmosphere.rayleighExtinctionCoeff = float3(atmosphere.rayleighBaseScatteringCoeff);
    shaderParams.atmosphere.mieScaleHeightRcp = 1.0f / atmosphere.mieScaleHeight;
    shaderParams.atmosphere.mieExtinctionCoeff = float3(atmosphere.mieBaseScatteringCoeff / atmosphere.mieSingleScatteringAlbedo);
    shaderParams.lut.size = uint2(lut.width, lut.height);
    shaderParams.lut.sizeRcp = float2(1.0f / lut.width, 1.0f / lut.height);
    shaderParams.lut.texelIndexScale = float2(1.0f / (lut.width - 1), 1.0f / (lut.height - 1));
    shaderParams.lut.sampleCount = lut.sampleCount;
    shaderParams.lut.sampleCountRcp = 1.0f / lut.sampleCount;
    hasSettings = true;
    dirty = true;
    return true;
}

bool AtmosphereTransmittanceLUT::IsPipelineReady() const {
    return ShaderPipeline::GetReadyPSO(pipeline) != nullptr;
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
    DestroyResources();

    texture = newTexture;
    RHI::renderer->SetName(texture, "AtmosphereTransmittanceLUT");
    return true;
}

void AtmosphereTransmittanceLUT::DestroyResources() {
    if (texture) {
        RHI::renderer->DestroyTexture(texture);
        texture = nullptr;
    }

    dirty = true;
}

bool AtmosphereTransmittanceLUT::Generate(RHI::CommandList *commandList) {
    PROFILER_CPU_SCOPED_EVENT("AtmosphereTransmittanceLUT::Generate");

    if (IsReady()) {
        return true;
    }

    RHI::PipelineState *pso = ShaderPipeline::GetReadyPSO(pipeline);
    if (!commandList || !hasSettings || !pso || !EnsureResources()) {
        return false;
    }

    RHI::renderer->Barrier(commandList, RHI::Renderer::MakeTextureBarrier(texture, RHI::GPUResourceState::ShaderResource, RHI::GPUResourceState::UnorderedAccess));

    RHI::renderer->SetPSO(commandList, pso);
    RHI::renderer->SetTexture(commandList, 0, true, texture);
    RHI::renderer->SetConstants(commandList, 0, &shaderParams, sizeof(shaderParams), 0);
    RHI::renderer->Dispatch(commandList, BE1::DivCeil(lutSettings.width, AtmosphereTransmittanceBlockSize), BE1::DivCeil(lutSettings.height, AtmosphereTransmittanceBlockSize), 1);

    RHI::renderer->Barrier(commandList, RHI::Renderer::MakeTextureBarrier(texture, RHI::GPUResourceState::UnorderedAccess, RHI::GPUResourceState::ShaderResource));

    dirty = false;
    return true;
}
