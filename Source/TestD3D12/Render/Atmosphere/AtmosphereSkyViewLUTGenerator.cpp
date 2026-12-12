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

bool AtmosphereSkyViewLUTGenerator::Generate(RenderBackend &backend, const AtmosphereTransmittanceLUT &transmittanceLUT, const AtmosphereMultipleScatteringLUT *multipleScatteringLUT, AtmosphereSkyViewLUT &skyViewLUT) const {
    PROFILER_CPU_SCOPED_EVENT("AtmosphereSkyViewLUTGenerator::Generate");

    const bool useMultipleScattering = multipleScatteringLUT != nullptr;
    if (!transmittanceLUT.IsReady()) {
        skyViewLUT.dirty = true;
        return false;
    }

    const uint64_t transmittanceGeneration = transmittanceLUT.GetGeneration();
    uint64_t multipleScatteringGeneration = 0;
    if (useMultipleScattering) {
        if (!multipleScatteringLUT->IsReady() || multipleScatteringLUT->GetTransmittanceGeneration() != transmittanceGeneration) {
            skyViewLUT.dirty = true;
            return false;
        }
        multipleScatteringGeneration = multipleScatteringLUT->GetGeneration();
    }

    if (skyViewLUT.IsReady() &&
        skyViewLUT.transmittanceGeneration == transmittanceGeneration &&
        skyViewLUT.multipleScatteringGeneration == multipleScatteringGeneration) {
        return true;
    }

    skyViewLUT.dirty = true;

    RHI::PipelineState *pso = ShaderPipeline::GetReadyPSO(pipeline);
    if (!skyViewLUT.hasSettings || !skyViewLUT.hasView || !pso) {
        return false;
    }

    if (!AtmosphereSkyViewLUT::ValidateView(skyViewLUT.atmosphereSettings, skyViewLUT.viewRadius, skyViewLUT.sunZenithCosine) ||
        !skyViewLUT.atmosphereSettings.HasSameTransmittanceSettings(transmittanceLUT.GetAtmosphereSettings())) {
        return false;
    }

    RHI::Texture *transmittanceLutTexture = transmittanceLUT.GetTexture();
    RHI::Texture *multipleScatteringLutTexture = nullptr;
    float2 multipleScatteringLutSizeRcp(0, 0);

    if (useMultipleScattering) {
        if (!skyViewLUT.atmosphereSettings.HasSameMultipleScatteringSettings(multipleScatteringLUT->GetAtmosphereSettings())) {
            return false;
        }

        multipleScatteringLutTexture = multipleScatteringLUT->GetTexture();
        multipleScatteringLutSizeRcp = multipleScatteringLUT->GetShaderParams()->lut.sizeRcp;
    }

    if (!skyViewLUT.EnsureResources()) {
        return false;
    }

    const AtmosphereTransmittanceParams &params = *transmittanceLUT.GetShaderParams();
    skyViewLUT.shaderParams.atmosphere = params.atmosphere;
    skyViewLUT.shaderParams.transmittanceLUT = params.lut;
    skyViewLUT.shaderParams.multipleScatteringLutSizeRcp = multipleScatteringLutSizeRcp;
    skyViewLUT.shaderParams.multipleScatteringEnabled = useMultipleScattering ? 1u : 0u;

    RHI::ConstantBuffer *constantBuffer = backend.GetFrameThreadData()->AllocConstant(sizeof(skyViewLUT.shaderParams), &skyViewLUT.shaderParams);
    if (!constantBuffer) {
        return false;
    }

    RHI::CommandList *commandList = backend.GetCommandList();
    GpuTiming::ScopedTimer gpuScope(backend.GetGpuTiming(), commandList, GpuTiming::Tag::GenAtmosphereSkyViewLUT);

    RHI::renderer->Barrier(commandList, RHI::Renderer::MakeTextureBarrier(skyViewLUT.texture, RHI::GPUResourceState::ShaderResource, RHI::GPUResourceState::UnorderedAccess));

    RHI::renderer->SetPSO(commandList, pso);
    RHI::renderer->SetTexture(commandList, 0, false, transmittanceLutTexture);
    // single scattering 셰이더 경로는 t1 을 읽지 않으므로 transmittance LUT texture 의 SRV 로 슬롯을 채운다.
    RHI::renderer->SetTexture(commandList, 1, false, multipleScatteringLutTexture ? multipleScatteringLutTexture : transmittanceLutTexture);
    RHI::renderer->SetTexture(commandList, 0, true, skyViewLUT.texture);
    RHI::renderer->SetConstantBuffer(commandList, 0, constantBuffer);
    RHI::renderer->Dispatch(commandList, BE1::DivCeil(skyViewLUT.lutSettings.width, AtmosphereSkyViewBlockSize), BE1::DivCeil(skyViewLUT.lutSettings.height, AtmosphereSkyViewBlockSize), 1);

    RHI::renderer->Barrier(commandList, RHI::Renderer::MakeTextureBarrier(skyViewLUT.texture, RHI::GPUResourceState::UnorderedAccess, RHI::GPUResourceState::ShaderResource));

    skyViewLUT.transmittanceGeneration = transmittanceGeneration;
    skyViewLUT.multipleScatteringGeneration = multipleScatteringGeneration;
    skyViewLUT.dirty = false;
    return true;
}
