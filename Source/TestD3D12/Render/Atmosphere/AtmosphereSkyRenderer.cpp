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

bool AtmosphereSkyRenderer::Prepare(RHI::FrameThreadData *frameThreadData, const FrameAtmosphereSky &frameSky, const AtmosphereTransmittanceLUT &transmittanceLUT, PreparedDraw &draw) const {
    draw = {};

    if (!frameSky.pso) {
        return false;
    }

    const TransmittanceParams *transmittanceParams = transmittanceLUT.GetShaderParams();
    if (!transmittanceParams) {
        return false;
    }

    draw.transmittanceLutTexture = transmittanceLUT.GetTexture();

    const SkyViewParams *skyViewParams = nullptr;
    uint32_t lightMask = 0;

    for (uint32_t lightIndex = 0; lightIndex < AtmosphereMaxLights; ++lightIndex) {
        const AtmosphereSkyViewLUT *skyViewLUT = frameSky.atmosphereLights[lightIndex].skyViewLUT.get();
        if (!skyViewLUT) {
            // 디스크립터 테이블의 미사용 슬롯에도 유효한 SRV 가 필요하다.
            draw.skyViewLutTextures[lightIndex] = draw.transmittanceLutTexture;
            continue;
        }

        draw.skyViewLutTextures[lightIndex] = skyViewLUT->GetTexture();
        if (!draw.skyViewLutTextures[lightIndex]) {
            return false;
        }

        if (!skyViewParams) {
            skyViewParams = skyViewLUT->GetShaderParams();
        }

        lightMask |= 1u << lightIndex;
    }

    if (!skyViewParams && !frameSky.nightSkyTexture) {
        return false;
    }

    RHI::ConstantBuffer *buffer = frameThreadData->AllocConstant(sizeof(SkyRenderParams));
    if (!buffer) {
        return false;
    }

    SkyRenderParams &params = *reinterpret_cast<SkyRenderParams *>(buffer->mappedPtr);
    params.groundRadius = transmittanceParams->atmosphere.groundRadius;
    params.topRadius = transmittanceParams->atmosphere.topRadius;
    params.topHorizonDistance = transmittanceParams->atmosphere.topHorizonDistance;
    params.skyHorizonFadeSin = frameSky.skyHorizonFadeSin;
    params.transmittanceLutSizeRcp = transmittanceParams->lut.sizeRcp;
    params.nightSkyLuminanceScale = frameSky.nightSkyTexture ? frameSky.nightSkyLuminanceScale : 0.0f;

    if (skyViewParams) {
        params.outwardAngleScale = skyViewParams->outwardAngleScale;
        params.skyViewSizeRcp = skyViewParams->skyViewLUT.sizeRcp;
        params.horizonCosine = skyViewParams->horizonCosine;
        params.horizonAngle = skyViewParams->horizonAngle;
        params.skyAngleRcp = skyViewParams->skyAngleRcp;
        params.groundAngleRcp = skyViewParams->groundAngleRcp;
    } else {
        // 밤하늘만 그릴 때는 SkyView LUT 를 사용하지 않는다.
        params.outwardAngleScale = 0.0f;
        params.skyViewSizeRcp = float2(0.0f, 0.0f);
        params.horizonCosine = 0.0f;
        params.horizonAngle = 0.0f;
        params.skyAngleRcp = 0.0f;
        params.groundAngleRcp = 0.0f;
    }

    params.viewRadius = frameSky.viewRadius;
    params.maxSceneLuminance = frameSky.maxSceneLuminance;
    params.planetUp = frameSky.planetUp;
    params.lightMask = lightMask;

    for (uint32_t lightIndex = 0; lightIndex < AtmosphereMaxLights; ++lightIndex) {
        AtmosphereDiskLight &disk = params.diskLights[lightIndex];
        if (!(lightMask & (1u << lightIndex))) {
            disk = {};
            continue;
        }

        const FrameAtmosphereLight &atmosphereLight = frameSky.atmosphereLights[lightIndex];
        disk.direction = float3(atmosphereLight.direction);
        disk.chordRadius = atmosphereLight.chordRadius;
        disk.illuminance = float3(atmosphereLight.illuminance);
        disk.illuminanceToLuminanceScale = atmosphereLight.illuminanceToLuminanceScale;
    }

    if (frameSky.nightSkyTexture) {
        // BE1::Mat3 의 열에서 HLSL row_major 행렬의 각 행을 구성한다.
        const BE1::Mat3 &m = frameSky.nightSkyWorldToLocalMatrix;
        params.nightSkyWorldToLocalMatrix = float3x4(
            m[0].x, m[1].x, m[2].x, 0.0f,
            m[0].y, m[1].y, m[2].y, 0.0f,
            m[0].z, m[1].z, m[2].z, 0.0f);
        draw.nightSkyTexture = frameSky.nightSkyTexture;
    } else {
        // 밤하늘 휘도 배율은 0 으로 두고 미사용 슬롯에 유효한 SRV 를 바인딩한다.
        params.nightSkyWorldToLocalMatrix = {};
        draw.nightSkyTexture = draw.transmittanceLutTexture;
    }

    draw.pso = frameSky.pso;
    draw.skyConstantBuffer = buffer;
    return true;
}

void AtmosphereSkyRenderer::Draw(RHI::CommandList *commandList, const RHI::ConstantBuffer *cameraConstants, const PreparedDraw &draw) const {
    PROFILER_CPU_SCOPED_EVENT("AtmosphereSkyRenderer::Draw");

    RHI::renderer->SetPSO(commandList, draw.pso);
    RHI::renderer->SetConstantBuffer(commandList, 0, cameraConstants);
    RHI::renderer->SetConstantBuffer(commandList, 1, draw.skyConstantBuffer);
    RHI::renderer->SetTexture(commandList, 0, false, draw.transmittanceLutTexture);
    for (uint32_t lightIndex = 0; lightIndex < AtmosphereMaxLights; ++lightIndex) {
        RHI::renderer->SetTexture(commandList, 1 + lightIndex, false, draw.skyViewLutTextures[lightIndex]);
    }
    RHI::renderer->SetTexture(commandList, 1 + AtmosphereMaxLights, false, draw.nightSkyTexture);
    RHI::renderer->Draw(commandList, 3, 0);
}
