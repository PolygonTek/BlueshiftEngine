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

    if (!frameSky.pso || !frameSky.skyViewLut || !frameSky.skyViewLut->IsReady() || !transmittanceLut.IsReady()) {
        return false;
    }

    RHI::ConstantBuffer *buffer = frameThreadData->AllocConstant(sizeof(AtmosphereSkyRenderParams));
    if (!buffer) {
        return false;
    }

    AtmosphereSkyRenderParams &params = *reinterpret_cast<AtmosphereSkyRenderParams *>(buffer->mappedPtr);
    params = {};
    params.skyView = *frameSky.skyViewLut->GetShaderParams();
    params.planetUp = frameSky.planetUp;
    params.sunDirection = float3(frameSky.sunDirection);
    params.sunIlluminance = float3(frameSky.sunIlluminance);
    params.sunChordRadius = frameSky.sunChordRadius;
    params.sunLuminanceScale = frameSky.sunLuminanceScale;
    params.maxSceneLuminance = frameSky.maxSceneLuminance;

    draw.pso = frameSky.pso;
    draw.skyConstantBuffer = buffer;
    draw.transmittanceTexture = transmittanceLut.GetTexture();
    draw.skyViewTexture = frameSky.skyViewLut->GetTexture();
    return true;
}

void AtmosphereSkyRenderer::Draw(RHI::CommandList *commandList, const RHI::ConstantBuffer *cameraConstants, const PreparedDraw &draw) const {
    PROFILER_CPU_SCOPED_EVENT("AtmosphereSkyRenderer::Draw");

    RHI::renderer->SetPSO(commandList, draw.pso);
    RHI::renderer->SetConstantBuffer(commandList, 0, cameraConstants);
    RHI::renderer->SetConstantBuffer(commandList, 1, draw.skyConstantBuffer);
    RHI::renderer->SetTexture(commandList, 0, false, draw.transmittanceTexture);
    RHI::renderer->SetTexture(commandList, 1, false, draw.skyViewTexture);
    RHI::renderer->Draw(commandList, 3, 0);
}
