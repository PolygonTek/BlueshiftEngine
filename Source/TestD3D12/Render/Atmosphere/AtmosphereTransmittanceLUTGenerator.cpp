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
#include "AtmosphereTransmittanceLUTGenerator.h"
#include "AtmosphereTransmittanceLUT.h"
#include "Render/Backend/RenderBackend.h"
#include "Render/GpuTiming.h"
#include "Render/RenderInternal.h"
#include "Render/ShaderPipeline/ShaderPipelineBootstrap.h"
#include "Render/ShaderPipeline/ShaderPipeline.h"
#include "Render/ShaderPipeline/ShaderPipelineCache.h"
#include "Render/ShaderPipeline/ShaderTemplateManager.h"

// 생성은 렌더 스레드에서 직렬로 기록한다. 서로 다른 LUT 도 같은 버전으로 오인하지 않는다.
static uint64_t transmittanceGeneration = 0;

void AtmosphereTransmittanceLUTGenerator::Init() {
    shaderTemplate = shaderTemplateManager.CreateComputeShaderTemplate("_genAtmosphereTransmittanceLUTShader", RHI::Renderer::MinimumShaderModel(), "Atmosphere/GenTransmittanceLUT.hlsl", "Source/TestD3D12/Shaders");

    pipeline = shaderPipelineCache.GetComputePipeline(shaderTemplate, {}, true);
}

void AtmosphereTransmittanceLUTGenerator::Shutdown() {
    pipeline.reset();
    shaderTemplate.reset();
}

void AtmosphereTransmittanceLUTGenerator::TrackBootstrapPipelines(ShaderPipelineBootstrap &bootstrap) const {
    bootstrap.TrackPipeline("AtmosphereTransmittanceLUT", pipeline);
}

bool AtmosphereTransmittanceLUTGenerator::IsPipelineReady() const {
    return ShaderPipeline::GetReadyPSO(pipeline) != nullptr;
}

bool AtmosphereTransmittanceLUTGenerator::Generate(RenderBackend &backend, const FrameAtmosphereSky &frameSky, AtmosphereTransmittanceLUT &transmittanceLUT) const {
    PROFILER_CPU_SCOPED_EVENT("AtmosphereTransmittanceLUTGenerator::Generate");

    if (transmittanceLUT.CanReuse(frameSky.transmittanceRevision)) {
        return true;
    }

    transmittanceLUT.Invalidate();

    RHI::PipelineState *pso = ShaderPipeline::GetReadyPSO(pipeline);
    if (!transmittanceLUT.hasSettings || !pso || !transmittanceLUT.EnsureResources()) {
        return false;
    }

    const TransmittanceParams params = { frameSky.atmosphereParams, transmittanceLUT.lutParams };

    RHI::CommandList *commandList = backend.GetCommandList();
    GpuTiming::ScopedTimer gpuScope(backend.GetGpuTiming(), commandList, GpuTiming::Tag::GenAtmosphereTransmittanceLUT);

    RHI::renderer->Barrier(commandList, RHI::Renderer::MakeTextureBarrier(transmittanceLUT.texture, RHI::GPUResourceState::ShaderResource, RHI::GPUResourceState::UnorderedAccess));

    RHI::renderer->SetPSO(commandList, pso);
    RHI::renderer->SetTexture(commandList, 0, true, transmittanceLUT.texture);
    RHI::renderer->SetConstants(commandList, 0, &params, sizeof(params), 0);
    RHI::renderer->Dispatch(commandList, BE1::DivCeil(transmittanceLUT.lutSettings.width, AtmosphereTransmittanceBlockSize), BE1::DivCeil(transmittanceLUT.lutSettings.height, AtmosphereTransmittanceBlockSize), 1);

    RHI::renderer->Barrier(commandList, RHI::Renderer::MakeTextureBarrier(transmittanceLUT.texture, RHI::GPUResourceState::UnorderedAccess, RHI::GPUResourceState::ShaderResource));

    transmittanceLUT.transmittanceRevision = frameSky.transmittanceRevision;
    transmittanceLUT.generation = ++transmittanceGeneration; // 성공적으로 기록한 생성 명령의 버전 증가
    transmittanceLUT.dirty = false;
    return true;
}
