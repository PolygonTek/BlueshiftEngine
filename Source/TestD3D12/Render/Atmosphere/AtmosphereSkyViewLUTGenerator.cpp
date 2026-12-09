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
#include "AtmosphereSkyViewLUTGenerator.h"
#include "AtmosphereSkyViewLUT.h"
#include "AtmosphereTransmittanceLUT.h"
#include "AtmosphereMultipleScatteringLUT.h"
#include "Render/Backend/RenderBackend.h"
#include "Render/GpuTiming.h"
#include "Render/ShaderPipeline/ShaderPipelineBootstrap.h"
#include "Render/ShaderPipeline/ShaderPipeline.h"
#include "Render/ShaderPipeline/ShaderPipelineCache.h"
#include "Render/ShaderPipeline/ShaderTemplateManager.h"

void AtmosphereSkyViewLUTGenerator::Init() {
    shaderTemplate = shaderTemplateManager.CreateComputeShaderTemplate("_genAtmosphereSkyViewLUTShader", RHI::Renderer::MinimumShaderModel(), "Atmosphere/GenSkyViewLUT.hlsl", "Source/TestD3D12/Shaders");
    pipeline = shaderPipelineCache.GetComputePipeline(shaderTemplate, {}, true);
}

void AtmosphereSkyViewLUTGenerator::Shutdown() {
    pipeline.reset();
    shaderTemplate.reset();
}

void AtmosphereSkyViewLUTGenerator::TrackBootstrapPipelines(ShaderPipelineBootstrap &bootstrap) const {
    bootstrap.TrackPipeline("AtmosphereSkyViewLUT", pipeline);
}

bool AtmosphereSkyViewLUTGenerator::IsPipelineReady() const {
    return ShaderPipeline::GetReadyPSO(pipeline) != nullptr;
}

bool AtmosphereSkyViewLUTGenerator::Generate(RenderBackend &backend, const AtmosphereTransmittanceLUT &transmittanceLut, const AtmosphereMultipleScatteringLUT &multipleScatteringLut, AtmosphereSkyViewLUT &skyViewLut) const {
    PROFILER_CPU_SCOPED_EVENT("AtmosphereSkyViewLUTGenerator::Generate");

    if (!transmittanceLut.IsReady() || !multipleScatteringLut.IsReady() || multipleScatteringLut.GetTransmittanceGeneration() != transmittanceLut.GetGeneration()) {
        skyViewLut.dirty = true;
        return false;
    }

    if (skyViewLut.IsReady() && skyViewLut.transmittanceGeneration == transmittanceLut.GetGeneration() && skyViewLut.multipleScatteringGeneration == multipleScatteringLut.GetGeneration()) {
        return true;
    }

    skyViewLut.dirty = true;

    RHI::PipelineState *pso = ShaderPipeline::GetReadyPSO(pipeline);
    if (!skyViewLut.hasSettings || !skyViewLut.hasView || !pso) {
        return false;
    }

    if (!AtmosphereSkyViewLUT::ValidateView(skyViewLut.atmosphereSettings, skyViewLut.viewRadius, skyViewLut.sunZenithCosine) ||
        !skyViewLut.atmosphereSettings.HasSameTransmittanceSettings(transmittanceLut.GetAtmosphereSettings()) ||
        !skyViewLut.atmosphereSettings.HasSameMultipleScatteringSettings(multipleScatteringLut.GetAtmosphereSettings()) ||
        !skyViewLut.EnsureResources()) {
        return false;
    }

    const AtmosphereTransmittanceParams &params = *transmittanceLut.GetShaderParams();
    skyViewLut.shaderParams.atmosphere = params.atmosphere;
    skyViewLut.shaderParams.transmittanceLut = params.lut;
    skyViewLut.shaderParams.multipleScatteringLutSizeRcp = multipleScatteringLut.GetShaderParams()->lut.sizeRcp;

    RHI::ConstantBuffer *constantBuffer = backend.GetFrameThreadData()->AllocConstant(sizeof(skyViewLut.shaderParams), &skyViewLut.shaderParams);
    if (!constantBuffer) {
        return false;
    }

    RHI::CommandList *commandList = backend.GetCommandList();
    GpuTiming::ScopedTimer gpuScope(backend.GetGpuTiming(), commandList, GpuTiming::Tag::GenAtmosphereSkyViewLUT);

    RHI::renderer->Barrier(commandList, RHI::Renderer::MakeTextureBarrier(skyViewLut.texture, RHI::GPUResourceState::ShaderResource, RHI::GPUResourceState::UnorderedAccess));

    RHI::renderer->SetPSO(commandList, pso);
    RHI::renderer->SetTexture(commandList, 0, false, transmittanceLut.GetTexture());
    RHI::renderer->SetTexture(commandList, 1, false, multipleScatteringLut.GetTexture());
    RHI::renderer->SetTexture(commandList, 0, true, skyViewLut.texture);
    RHI::renderer->SetConstantBuffer(commandList, 0, constantBuffer);
    RHI::renderer->Dispatch(commandList, BE1::DivCeil(skyViewLut.lutSettings.width, AtmosphereSkyViewBlockSize), BE1::DivCeil(skyViewLut.lutSettings.height, AtmosphereSkyViewBlockSize), 1);

    RHI::renderer->Barrier(commandList, RHI::Renderer::MakeTextureBarrier(skyViewLut.texture, RHI::GPUResourceState::UnorderedAccess, RHI::GPUResourceState::ShaderResource));

    skyViewLut.transmittanceGeneration = transmittanceLut.GetGeneration();
    skyViewLut.multipleScatteringGeneration = multipleScatteringLut.GetGeneration();
    skyViewLut.dirty = false;
    return true;
}
