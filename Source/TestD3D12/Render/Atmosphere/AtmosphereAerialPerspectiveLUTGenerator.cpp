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
#include "AtmosphereAerialPerspectiveLUTGenerator.h"
#include "AtmosphereAerialPerspective.h"
#include "AtmosphereAerialPerspectiveLUT.h"
#include "Render/Backend/RenderBackend.h"
#include "Render/RenderInternal.h"
#include "Render/ShaderPipeline/ShaderPipelineBootstrap.h"
#include "Render/ShaderPipeline/ShaderPipeline.h"
#include "Render/ShaderPipeline/ShaderPipelineCache.h"
#include "Render/ShaderPipeline/ShaderTemplateManager.h"

void AtmosphereAerialPerspectiveLUTGenerator::Init() {
    shaderTemplate = shaderTemplateManager.CreateComputeShaderTemplate("_genAtmosphereAerialPerspectiveLUTShader", RHI::Renderer::MinimumShaderModel(), "Atmosphere/GenAerialPerspectiveLUT.hlsl", "Source/TestD3D12/Shaders");
    pipeline = shaderPipelineCache.GetComputePipeline(shaderTemplate, {}, true);
}

void AtmosphereAerialPerspectiveLUTGenerator::Shutdown() {
    pipeline.reset();
    shaderTemplate.reset();
}

void AtmosphereAerialPerspectiveLUTGenerator::TrackBootstrapPipelines(ShaderPipelineBootstrap &bootstrap) const {
    bootstrap.TrackPipeline("AtmosphereAerialPerspectiveLUT", pipeline);
}

bool AtmosphereAerialPerspectiveLUTGenerator::IsPipelineReady() const {
    return ShaderPipeline::GetReadyPSO(pipeline) != nullptr;
}

bool AtmosphereAerialPerspectiveLUTGenerator::Generate(RenderBackend &backend, const FrameCamera &frameCamera, AtmosphereAerialPerspectiveLUT &apLUT) const {
    PROFILER_CPU_SCOPED_EVENT("AtmosphereAerialPerspectiveLUTGenerator::Generate");

    const FrameAtmosphereSky &frameSky = frameCamera.atmosphereSky;
    const AtmosphereTransmittanceLUT *transmittanceLUT = frameSky.transmittanceLUT.get();
    const AtmosphereMultipleScatteringLUT *msLUT = frameSky.multipleScatteringLUT.get();

    if (!apLUT.hasSettings || frameCamera.projectionOrthogonal || !transmittanceLUT || !transmittanceLUT->CanReuse(frameSky.transmittanceRevision)) {
        apLUT.Invalidate();
        return false;
    }

    const uint64_t transmittanceGeneration = transmittanceLUT->GetGeneration();
    uint64_t msGeneration = 0;

    const bool useMultipleScattering = msLUT != nullptr;
    if (useMultipleScattering) {
        if (!msLUT->CanReuse(transmittanceGeneration, float3(frameSky.atmosphereSettings.groundAlbedo))) {
            apLUT.Invalidate();
            return false;
        }
        msGeneration = msLUT->GetGeneration();
    }

    const float opticalDepthScale = frameSky.apOpticalDepthScale;
    const bool opticalDepthScaleChanged = apLUT.opticalDepthScale != opticalDepthScale;

    if (apLUT.IsReady() && !opticalDepthScaleChanged &&
        apLUT.transmittanceGeneration == transmittanceGeneration && apLUT.msGeneration == msGeneration &&
        apLUT.shaderParams.common.miePhaseG == frameSky.atmosphereSettings.miePhaseG && apLUT.MatchesView(frameCamera)) {
        return true;
    }

    apLUT.Invalidate();

    RHI::PipelineState *pso = ShaderPipeline::GetReadyPSO(pipeline);
    if (!pso || frameCamera.projectionScaleBiasXY.x == 0.0f || frameCamera.projectionScaleBiasXY.y == 0.0f ||
        frameSky.viewRadius < frameSky.atmosphereSettings.groundRadius) {
        return false;
    }

    if (!apLUT.EnsureResources()) {
        return false;
    }

    AerialPerspectiveParams &params = apLUT.shaderParams;
    const bool updateOpticalCoefficients = opticalDepthScaleChanged || apLUT.transmittanceGeneration != transmittanceGeneration;
    BuildAerialPerspectiveCommonParams(frameSky, updateOpticalCoefficients, params.common);
    apLUT.UpdateViewParams(frameCamera);

    RHI::ConstantBuffer *buffer = backend.GetFrameThreadData()->AllocConstant(sizeof(params), &params);
    if (!buffer) {
        apLUT.transmittanceGeneration = 0;
        return false;
    }

    RHI::CommandList *commandList = backend.GetCommandList();
    GpuTiming::ScopedTimer gpuScope(backend.GetGpuTiming(), commandList, GpuTiming::Tag::GenAtmosphereAerialPerspectiveLUT);

    RHI::renderer->Barrier(commandList, RHI::Renderer::MakeTextureBarrier(apLUT.texture, RHI::GPUResourceState::ShaderResource, RHI::GPUResourceState::UnorderedAccess));

    RHI::Texture *transmittanceTexture = transmittanceLUT->GetTexture();

    RHI::renderer->SetPSO(commandList, pso);
    RHI::renderer->SetTexture(commandList, 0, false, transmittanceTexture);

    // 다중 산란이 꺼져 있어도 디스크립터 테이블의 t1 에 유효한 SRV 가 필요하다.
    RHI::renderer->SetTexture(commandList, 1, false, useMultipleScattering ? msLUT->GetTexture() : transmittanceTexture);
    RHI::renderer->SetTexture(commandList, 0, true, apLUT.texture);
    RHI::renderer->SetConstantBuffer(commandList, 0, buffer);

    constexpr uint32_t blockSize = AtmosphereAerialPerspectiveBlockSize;
    RHI::renderer->Dispatch(commandList, BE1::DivCeil(apLUT.lutSettings.width, blockSize), BE1::DivCeil(apLUT.lutSettings.height, blockSize), BE1::DivCeil(apLUT.lutSettings.sliceCount, blockSize));

    RHI::renderer->Barrier(commandList, RHI::Renderer::MakeTextureBarrier(apLUT.texture, RHI::GPUResourceState::UnorderedAccess, RHI::GPUResourceState::ShaderResource));

    apLUT.opticalDepthScale = opticalDepthScale;
    apLUT.transmittanceGeneration = transmittanceGeneration;
    apLUT.msGeneration = msGeneration;
    apLUT.dirty = false;
    return true;
}
