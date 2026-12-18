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
#include "Render/RenderInternal.h"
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

bool AtmosphereSkyViewLUTGenerator::Generate(RenderBackend &backend, const FrameAtmosphereSky &frameSky, const AtmosphereMultipleScatteringLUT *msLUT, AtmosphereSkyViewLUT &skyViewLUT) const {
    PROFILER_CPU_SCOPED_EVENT("AtmosphereSkyViewLUTGenerator::Generate");

    const AtmosphereTransmittanceLUT *transmittanceLUT = frameSky.transmittanceLUT.get();
    if (!transmittanceLUT || !transmittanceLUT->CanReuse(frameSky.transmittanceRevision)) {
        skyViewLUT.Invalidate();
        return false;
    }

    const float3 groundAlbedo(frameSky.atmosphereSettings.groundAlbedo);
    const uint64_t transmittanceGeneration = transmittanceLUT->GetGeneration();
    uint64_t msGeneration = 0;
    const bool useMultipleScattering = msLUT != nullptr;
    if (useMultipleScattering) {
        if (!msLUT->CanReuse(transmittanceGeneration, groundAlbedo)) {
            skyViewLUT.Invalidate();
            return false;
        }
        msGeneration = msLUT->GetGeneration();
    }

    // 단일 산란 경로에서도 지표면의 직접 반사와 Mie 위상 함수를 사용한다.
    if (skyViewLUT.IsReady() &&
        skyViewLUT.transmittanceGeneration == transmittanceGeneration &&
        skyViewLUT.msGeneration == msGeneration &&
        skyViewLUT.shaderParams.miePhaseG == frameSky.atmosphereSettings.miePhaseG &&
        ShaderTypes::Equal(skyViewLUT.shaderParams.groundAlbedo, groundAlbedo)) {
        return true;
    }

    skyViewLUT.Invalidate();

    RHI::PipelineState *pso = ShaderPipeline::GetReadyPSO(pipeline);
    if (!skyViewLUT.hasSettings || !skyViewLUT.hasView || !pso || skyViewLUT.viewRadius < frameSky.atmosphereSettings.groundRadius) {
        return false;
    }

    RHI::Texture *transmittanceLutTexture = transmittanceLUT->GetTexture();
    RHI::Texture *msLutTexture = nullptr;
    float2 msLutSizeRcp(0, 0);

    if (useMultipleScattering) {
        msLutTexture = msLUT->GetTexture();
        msLutSizeRcp = msLUT->GetShaderParams()->lut.sizeRcp;
    }

    if (!skyViewLUT.EnsureResources()) {
        return false;
    }

    const TransmittanceParams &input = *transmittanceLUT->GetShaderParams();
    SkyViewParams &params = skyViewLUT.shaderParams;

    // 이전 반지름과 비교할 수 있도록 공통 대기 상수를 덮어쓰기 전에 뷰를 갱신한다.
    skyViewLUT.UpdateViewParams(input.atmosphere);
    if (skyViewLUT.transmittanceGeneration != transmittanceGeneration) {
        params.atmosphere = input.atmosphere;
        params.mieBaseScatteringCoeff = float3(frameSky.atmosphereSettings.mieBaseScatteringCoeff);
        params.transmittanceLUT = input.lut;
    }
    params.miePhaseG = frameSky.atmosphereSettings.miePhaseG;
    params.groundAlbedo = groundAlbedo;
    params.msLutSizeRcp = msLutSizeRcp;
    params.msEnabled = useMultipleScattering ? 1u : 0u;

    RHI::ConstantBuffer *constantBuffer = backend.GetFrameThreadData()->AllocConstant(sizeof(params), &params);
    if (!constantBuffer) {
        skyViewLUT.transmittanceGeneration = 0;
        return false;
    }

    RHI::CommandList *commandList = backend.GetCommandList();
    GpuTiming::ScopedTimer gpuScope(backend.GetGpuTiming(), commandList, GpuTiming::Tag::GenAtmosphereSkyViewLUT);

    RHI::renderer->Barrier(commandList, RHI::Renderer::MakeTextureBarrier(skyViewLUT.texture, RHI::GPUResourceState::ShaderResource, RHI::GPUResourceState::UnorderedAccess));

    RHI::renderer->SetPSO(commandList, pso);
    RHI::renderer->SetTexture(commandList, 0, false, transmittanceLutTexture);

    // single scattering 셰이더 경로는 t1 을 읽지 않으므로 transmittance LUT texture 의 SRV 로 슬롯을 채운다.
    RHI::renderer->SetTexture(commandList, 1, false, msLutTexture ? msLutTexture : transmittanceLutTexture);
    RHI::renderer->SetTexture(commandList, 0, true, skyViewLUT.texture);
    RHI::renderer->SetConstantBuffer(commandList, 0, constantBuffer);
    RHI::renderer->Dispatch(commandList, BE1::DivCeil(skyViewLUT.lutSettings.width, AtmosphereSkyViewBlockSize), BE1::DivCeil(skyViewLUT.lutSettings.height, AtmosphereSkyViewBlockSize), 1);

    RHI::renderer->Barrier(commandList, RHI::Renderer::MakeTextureBarrier(skyViewLUT.texture, RHI::GPUResourceState::UnorderedAccess, RHI::GPUResourceState::ShaderResource));

    skyViewLUT.transmittanceGeneration = transmittanceGeneration;
    skyViewLUT.msGeneration = msGeneration;
    skyViewLUT.dirty = false;
    return true;
}
