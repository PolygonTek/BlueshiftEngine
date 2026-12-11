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
#include "AtmosphereSkyRenderer.h"
#include "AtmosphereTransmittanceLUT.h"
#include "Render/RenderInternal.h"
#include "Render/ShaderPipeline/ShaderPipelineBootstrap.h"
#include "Render/ShaderPipeline/ShaderPipelineCache.h"
#include "Render/ShaderPipeline/ShaderTemplateManager.h"

static GraphicsPipelineDesc SkyPipelineDesc(const RHI::RenderDest &renderDest) {
    GraphicsPipelineDesc desc;
    desc.renderDest = renderDest;
    desc.depthStencilStateType = RHI::DepthStencilStateType::EqualNoWrite;
    desc.rasterizerStateType = RHI::RasterizerStateType::SolidTwoSided;
    return desc;
}

void AtmosphereSkyRenderer::Init() {
    shaderTemplate = shaderTemplateManager.GetShaderTemplate("Source/TestD3D12/Shaders/Atmosphere/AtmosphereSky");

    RHI::RenderDest dest;
    dest.renderTargetCount = 1;
    dest.renderTargetFormats[0] = RHI::Format::R16G16B16A16_FLOAT;
    dest.depthStencilFormat = RHI::Format::D32_FLOAT;

    pipeline = shaderPipelineCache.GetGraphicsPipeline(shaderTemplate, {}, SkyPipelineDesc(dest), true);
}

void AtmosphereSkyRenderer::Shutdown() {
    pipeline.reset();
    shaderTemplate.reset();
}

void AtmosphereSkyRenderer::TrackBootstrapPipelines(ShaderPipelineBootstrap &bootstrap) const {
    bootstrap.TrackPipeline("AtmosphereSky", pipeline);
}

RHI::PipelineState *AtmosphereSkyRenderer::GetPipeline(const RHI::RenderDest &renderDest, bool async) const {
    if (!shaderTemplate) {
        return nullptr;
    }

    return ShaderPipeline::GetReadyPSO(shaderPipelineCache.GetGraphicsPipelinePtr(shaderTemplate, {}, SkyPipelineDesc(renderDest), async));
}

bool AtmosphereSkyRenderer::Prepare(RHI::FrameThreadData *frameThreadData, const FrameAtmosphereSky &frameSky, const AtmosphereTransmittanceLUT &transmittanceLut, PreparedDraw &draw) const {
    draw = {};

    if (!frameSky.pso || !transmittanceLut.IsReady()) {
        return false;
    }

    RHI::ConstantBuffer *buffer = frameThreadData->AllocConstant(sizeof(AtmosphereSkyRenderParams));
    if (!buffer) {
        return false;
    }

    const AtmosphereTransmittanceParams *transmittanceParams = transmittanceLut.GetShaderParams();

    AtmosphereSkyRenderParams &params = *reinterpret_cast<AtmosphereSkyRenderParams *>(buffer->mappedPtr);
    params = {};
    params.atmosphere = transmittanceParams->atmosphere;
    params.transmittanceLut = transmittanceParams->lut;
    params.planetUp = frameSky.planetUp;
    params.viewRadius = frameSky.viewRadius;
    params.maxSceneLuminance = frameSky.maxSceneLuminance;

    draw.transmittanceLutTexture = transmittanceLut.GetTexture();
    for (uint32_t i = 0; i < AtmosphereMaxLights; ++i) {
        const FrameAtmosphereLight &atmosphereLight = frameSky.atmosphereLights[i];
        if (!atmosphereLight.skyViewLut) {
            // 디스크립터 테이블의 미사용 슬롯에도 유효한 SRV 가 필요하다.
            draw.skyViewLutTextures[i] = draw.transmittanceLutTexture;
            continue;
        }

        if (!atmosphereLight.skyViewLut->IsReady()) {
            return false;
        }

        if (params.lightMask == 0) {
            const AtmosphereSkyViewParams *skyViewParams = atmosphereLight.skyViewLut->GetShaderParams();
            params.skyViewSizeRcp = skyViewParams->skyViewLut.sizeRcp;
            params.horizonCosine = skyViewParams->horizonCosine;
            params.horizonAngle = skyViewParams->horizonAngle;
            params.horizonAngleRcp = skyViewParams->horizonAngleRcp;
            params.groundAngleRcp = skyViewParams->groundAngleRcp;
        }

        params.lightMask |= 1u << i;

        AtmosphereDiskLight &disk = params.lights[i];
        disk.direction = float3(atmosphereLight.direction);
        disk.illuminance = float3(atmosphereLight.illuminance);
        disk.chordRadius = atmosphereLight.chordRadius;
        disk.luminanceScale = atmosphereLight.luminanceScale;

        draw.skyViewLutTextures[i] = atmosphereLight.skyViewLut->GetTexture();
    }

    draw.pso = frameSky.pso;
    draw.skyConstantBuffer = buffer;

    return params.lightMask != 0;
}

void AtmosphereSkyRenderer::Draw(RHI::CommandList *commandList, const RHI::ConstantBuffer *cameraConstants, const PreparedDraw &draw) const {
    PROFILER_CPU_SCOPED_EVENT("AtmosphereSkyRenderer::Draw");

    RHI::renderer->SetPSO(commandList, draw.pso);
    RHI::renderer->SetConstantBuffer(commandList, 0, cameraConstants);
    RHI::renderer->SetConstantBuffer(commandList, 1, draw.skyConstantBuffer);
    RHI::renderer->SetTexture(commandList, 0, false, draw.transmittanceLutTexture);
    for (uint32_t i = 0; i < AtmosphereMaxLights; ++i) {
        RHI::renderer->SetTexture(commandList, 1 + i, false, draw.skyViewLutTextures[i]);
    }
    RHI::renderer->Draw(commandList, 3, 0);
}
