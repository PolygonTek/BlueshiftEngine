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
#include "Render/RenderInternal.h"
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

bool AtmosphereMultipleScatteringLUTGenerator::Generate(RenderBackend &backend, const FrameAtmosphereSky &frameSky, AtmosphereMultipleScatteringLUT &msLUT) const {
    PROFILER_CPU_SCOPED_EVENT("AtmosphereMultipleScatteringLUTGenerator::Generate");

    const AtmosphereTransmittanceLUT *transmittanceLUT = frameSky.transmittanceLUT.get();
    if (!transmittanceLUT || !transmittanceLUT->CanReuse(frameSky.transmittanceRevision)) {
        msLUT.Invalidate();
        return false;
    }

    const uint64_t transmittanceGeneration = transmittanceLUT->GetGeneration();
    const float3 groundAlbedo(frameSky.atmosphereSettings.groundAlbedo);

    if (msLUT.CanReuse(transmittanceGeneration, groundAlbedo)) {
        return true;
    }

    msLUT.Invalidate();

    RHI::PipelineState *pso = ShaderPipeline::GetReadyPSO(pipeline);
    if (!msLUT.hasSettings || !pso || !msLUT.EnsureResources()) {
        return false;
    }

    MultipleScatteringParams &params = msLUT.shaderParams;
    if (msLUT.transmittanceGeneration != transmittanceGeneration) {
        const TransmittanceParams &transmittanceShaderParams = *transmittanceLUT->GetShaderParams();
        params.atmosphere = transmittanceShaderParams.atmosphere;
        params.mieBaseScatteringCoeff = float3(frameSky.atmosphereSettings.mieBaseScatteringCoeff);
        params.transmittanceLUT = transmittanceShaderParams.lut;
    }
    params.groundAlbedo = groundAlbedo;

    RHI::ConstantBuffer *constantBuffer = backend.GetFrameThreadData()->AllocConstant(sizeof(params), &params);
    if (!constantBuffer) {
        msLUT.transmittanceGeneration = 0;
        return false;
    }

    RHI::CommandList *commandList = backend.GetCommandList();
    GpuTiming::ScopedTimer gpuScope(backend.GetGpuTiming(), commandList, GpuTiming::Tag::GenAtmosphereMultipleScatteringLUT);

    RHI::renderer->Barrier(commandList, RHI::Renderer::MakeTextureBarrier(msLUT.texture, RHI::GPUResourceState::ShaderResource, RHI::GPUResourceState::UnorderedAccess));

    RHI::renderer->SetPSO(commandList, pso);
    RHI::renderer->SetTexture(commandList, 0, false, transmittanceLUT->GetTexture());
    RHI::renderer->SetTexture(commandList, 0, true, msLUT.texture);
    RHI::renderer->SetConstantBuffer(commandList, 0, constantBuffer);

    // 한 texel 을 64 개 방향의 thread group 하나가 계산한다.
    RHI::renderer->Dispatch(commandList, msLUT.lutSettings.width, msLUT.lutSettings.height, 1);

    RHI::renderer->Barrier(commandList, RHI::Renderer::MakeTextureBarrier(msLUT.texture, RHI::GPUResourceState::UnorderedAccess, RHI::GPUResourceState::ShaderResource));

    msLUT.transmittanceGeneration = transmittanceGeneration;
    msLUT.generation = ++multipleScatteringGeneration; // 생성 명령을 성공적으로 기록한 뒤에만 버전을 갱신한다.
    msLUT.dirty = false;
    return true;
}
