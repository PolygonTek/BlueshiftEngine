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
#include "AtmosphereMultipleScatteringLUTGenerator.h"
#include "AtmosphereMultipleScatteringLUT.h"
#include "AtmosphereTransmittanceLUT.h"
#include "Render/Backend/RenderBackend.h"
#include "Render/GpuTiming.h"
#include "Render/ShaderPipeline/ShaderPipelineBootstrap.h"
#include "Render/ShaderPipeline/ShaderPipeline.h"
#include "Render/ShaderPipeline/ShaderPipelineCache.h"
#include "Render/ShaderPipeline/ShaderTemplateManager.h"

// 렌더 스레드에서 직렬로 증가시킨다. 대기를 교체해도 서로 다른 LUT 의 버전이 겹치지 않는다.
static uint64_t multipleScatteringGeneration = 0;

void AtmosphereMultipleScatteringLUTGenerator::Init() {
    shaderTemplate = shaderTemplateManager.CreateComputeShaderTemplate("_genAtmosphereMultipleScatteringLUTShader", RHI::Renderer::MinimumShaderModel(), "Atmosphere/GenMultipleScatteringLUT.hlsl", "Source/TestD3D12/Shaders");
    pipeline = shaderPipelineCache.GetComputePipeline(shaderTemplate, {}, true);
}

void AtmosphereMultipleScatteringLUTGenerator::Shutdown() {
    pipeline.reset();
    shaderTemplate.reset();
}

void AtmosphereMultipleScatteringLUTGenerator::TrackBootstrapPipelines(ShaderPipelineBootstrap &bootstrap) const {
    bootstrap.TrackPipeline("AtmosphereMultipleScatteringLUT", pipeline);
}

bool AtmosphereMultipleScatteringLUTGenerator::IsPipelineReady() const {
    return ShaderPipeline::GetReadyPSO(pipeline) != nullptr;
}

bool AtmosphereMultipleScatteringLUTGenerator::Generate(RenderBackend &backend, const AtmosphereTransmittanceLUT &transmittanceLut, AtmosphereMultipleScatteringLUT &lut) const {
    PROFILER_CPU_SCOPED_EVENT("AtmosphereMultipleScatteringLUTGenerator::Generate");

    if (!transmittanceLut.IsReady()) {
        lut.dirty = true;
        return false;
    }

    if (lut.IsReady() && lut.transmittanceGeneration == transmittanceLut.GetGeneration()) {
        return true;
    }

    lut.dirty = true;

    RHI::PipelineState *pso = ShaderPipeline::GetReadyPSO(pipeline);
    if (!lut.hasSettings || !pso || !lut.atmosphereSettings.HasSameTransmittanceSettings(transmittanceLut.GetAtmosphereSettings()) || !lut.EnsureResources()) {
        return false;
    }

    const AtmosphereTransmittanceParams &transmittanceParams = *transmittanceLut.GetShaderParams();
    lut.shaderParams.atmosphere = transmittanceParams.atmosphere;
    lut.shaderParams.transmittanceLut = transmittanceParams.lut;

    RHI::ConstantBuffer *constantBuffer = backend.GetFrameThreadData()->AllocConstant(sizeof(lut.shaderParams), &lut.shaderParams);
    if (!constantBuffer) {
        return false;
    }

    RHI::CommandList *commandList = backend.GetCommandList();
    GpuTiming::ScopedTimer gpuScope(backend.GetGpuTiming(), commandList, GpuTiming::Tag::GenAtmosphereMultipleScatteringLUT);

    RHI::renderer->Barrier(commandList, RHI::Renderer::MakeTextureBarrier(lut.texture, RHI::GPUResourceState::ShaderResource, RHI::GPUResourceState::UnorderedAccess));

    RHI::renderer->SetPSO(commandList, pso);
    RHI::renderer->SetTexture(commandList, 0, false, transmittanceLut.GetTexture());
    RHI::renderer->SetTexture(commandList, 0, true, lut.texture);
    RHI::renderer->SetConstantBuffer(commandList, 0, constantBuffer);

    // 한 texel 을 64 개 방향의 thread group 하나가 계산한다.
    RHI::renderer->Dispatch(commandList, lut.lutSettings.width, lut.lutSettings.height, 1);

    RHI::renderer->Barrier(commandList, RHI::Renderer::MakeTextureBarrier(lut.texture, RHI::GPUResourceState::UnorderedAccess, RHI::GPUResourceState::ShaderResource));

    lut.transmittanceGeneration = transmittanceLut.GetGeneration();
    lut.generation = ++multipleScatteringGeneration; // 생성 명령을 성공적으로 기록한 뒤에만 버전을 갱신한다.
    lut.dirty = false;
    return true;
}
