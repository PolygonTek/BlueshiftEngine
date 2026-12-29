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
#include "Bloom.h"
#include "Render/Backend/RenderBackend.h"
#include "Render/RenderInternal.h"
#include "Render/ShaderPipeline/ShaderPipeline.h"
#include "Render/ShaderPipeline/ShaderPipelineCache.h"
#include "Render/ShaderPipeline/ShaderTemplateManager.h"
#include "Render/ShaderPipeline/ShaderPipelineBootstrap.h"

void Bloom::Init() {
    const char *baseDir = "Source/TestD3D12/Shaders";
    const RHI::ShaderModel computeShaderModel = RHI::Renderer::MinimumShaderModel();

    bloomPrefilterShaderTemplate = shaderTemplateManager.CreateComputeShaderTemplate("_bloomPrefilterShader", computeShaderModel, "Bloom/BloomPrefilter.hlsl", baseDir);
    bloomDownsampleHorizontalShaderTemplate = shaderTemplateManager.CreateComputeShaderTemplate("_bloomDownsampleHorizontalShader", computeShaderModel, "Bloom/BloomDownsample.hlsl", baseDir, "CSHorizontal");
    bloomDownsampleVerticalShaderTemplate = shaderTemplateManager.CreateComputeShaderTemplate("_bloomDownsampleVerticalShader", computeShaderModel, "Bloom/BloomDownsample.hlsl", baseDir, "CSVertical");
    bloomUpsampleShaderTemplate = shaderTemplateManager.CreateComputeShaderTemplate("_bloomUpsampleShader", computeShaderModel, "Bloom/BloomUpsample.hlsl", baseDir);
    convolutionBloomPrefilterShaderTemplate = shaderTemplateManager.CreateComputeShaderTemplate("_convolutionBloomPrefilterShader", computeShaderModel, "Bloom/ConvolutionBloomPrefilter.hlsl", baseDir);
    convolutionBloomScreenPrepareShaderTemplate = shaderTemplateManager.CreateComputeShaderTemplate("_convolutionBloomScreenPrepareShader", computeShaderModel, "Bloom/ConvolutionBloomScreenPrepare.hlsl", baseDir);
    convolutionBloomKernelPrepareShaderTemplate = shaderTemplateManager.CreateComputeShaderTemplate("_convolutionBloomKernelPrepareShader", computeShaderModel, "Bloom/ConvolutionBloomKernelPrepare.hlsl", baseDir);
    convolutionBloomNormalizeKernelSpectrumShaderTemplate = shaderTemplateManager.CreateComputeShaderTemplate("_convolutionBloomNormalizeKernelSpectrumShader", computeShaderModel, "Bloom/ConvolutionBloomNormalizeKernelSpectrum.hlsl", baseDir);
    convolutionBloomResolveShaderTemplate = shaderTemplateManager.CreateComputeShaderTemplate("_convolutionBloomResolveShader", computeShaderModel, "Bloom/ConvolutionBloomResolve.hlsl", baseDir);

    bloomPrefilterPipeline = shaderPipelineCache.GetComputePipeline(bloomPrefilterShaderTemplate, {}, true);
    bloomDownsampleHorizontalPipeline = shaderPipelineCache.GetComputePipeline(bloomDownsampleHorizontalShaderTemplate, {}, true);
    bloomDownsampleVerticalPipeline = shaderPipelineCache.GetComputePipeline(bloomDownsampleVerticalShaderTemplate, {}, true);
    bloomUpsamplePipeline = shaderPipelineCache.GetComputePipeline(bloomUpsampleShaderTemplate, {}, true);
    convolutionBloomPrefilterPipeline = shaderPipelineCache.GetComputePipeline(convolutionBloomPrefilterShaderTemplate, {}, true);
    convolutionBloomScreenPreparePipeline = shaderPipelineCache.GetComputePipeline(convolutionBloomScreenPrepareShaderTemplate, {}, true);
    convolutionBloomKernelPreparePipeline = shaderPipelineCache.GetComputePipeline(convolutionBloomKernelPrepareShaderTemplate, {}, true);
    convolutionBloomNormalizeKernelSpectrumPipeline = shaderPipelineCache.GetComputePipeline(convolutionBloomNormalizeKernelSpectrumShaderTemplate, {}, true);
    convolutionBloomResolvePipeline = shaderPipelineCache.GetComputePipeline(convolutionBloomResolveShaderTemplate, {}, true);
}

void Bloom::Shutdown() {
    bloomPrefilterShaderTemplate.reset();
    bloomDownsampleHorizontalShaderTemplate.reset();
    bloomDownsampleVerticalShaderTemplate.reset();
    bloomUpsampleShaderTemplate.reset();
    convolutionBloomPrefilterShaderTemplate.reset();
    convolutionBloomScreenPrepareShaderTemplate.reset();
    convolutionBloomKernelPrepareShaderTemplate.reset();
    convolutionBloomNormalizeKernelSpectrumShaderTemplate.reset();
    convolutionBloomResolveShaderTemplate.reset();

    bloomPrefilterPipeline.reset();
    bloomDownsampleHorizontalPipeline.reset();
    bloomDownsampleVerticalPipeline.reset();
    bloomUpsamplePipeline.reset();
    convolutionBloomPrefilterPipeline.reset();
    convolutionBloomScreenPreparePipeline.reset();
    convolutionBloomKernelPreparePipeline.reset();
    convolutionBloomNormalizeKernelSpectrumPipeline.reset();
    convolutionBloomResolvePipeline.reset();

    frameBloomPrefilterPSO = nullptr;
    frameBloomDownsampleHorizontalPSO = nullptr;
    frameBloomDownsampleVerticalPSO = nullptr;
    frameBloomUpsamplePSO = nullptr;
    frameConvolutionBloomPrefilterPSO = nullptr;
    frameConvolutionBloomScreenPreparePSO = nullptr;
    frameConvolutionBloomKernelPreparePSO = nullptr;
    frameConvolutionBloomNormalizeKernelSpectrumPSO = nullptr;
    frameConvolutionBloomResolvePSO = nullptr;
}

void Bloom::TrackBootstrapPipelines(ShaderPipelineBootstrap &bootstrap) const {
    static constexpr char groupName[] = "Bloom";

    bootstrap.TrackPipeline(groupName, bloomPrefilterPipeline);
    bootstrap.TrackPipeline(groupName, bloomDownsampleHorizontalPipeline);
    bootstrap.TrackPipeline(groupName, bloomDownsampleVerticalPipeline);
    bootstrap.TrackPipeline(groupName, bloomUpsamplePipeline);
    bootstrap.TrackPipeline(groupName, convolutionBloomPrefilterPipeline);
    bootstrap.TrackPipeline(groupName, convolutionBloomScreenPreparePipeline);
    bootstrap.TrackPipeline(groupName, convolutionBloomKernelPreparePipeline);
    bootstrap.TrackPipeline(groupName, convolutionBloomNormalizeKernelSpectrumPipeline);
    bootstrap.TrackPipeline(groupName, convolutionBloomResolvePipeline);
}

void Bloom::UpdateFramePSOs() {
    frameBloomPrefilterPSO = ShaderPipeline::GetReadyPSO(bloomPrefilterPipeline);
    frameBloomDownsampleHorizontalPSO = ShaderPipeline::GetReadyPSO(bloomDownsampleHorizontalPipeline);
    frameBloomDownsampleVerticalPSO = ShaderPipeline::GetReadyPSO(bloomDownsampleVerticalPipeline);
    frameBloomUpsamplePSO = ShaderPipeline::GetReadyPSO(bloomUpsamplePipeline);
    frameConvolutionBloomPrefilterPSO = ShaderPipeline::GetReadyPSO(convolutionBloomPrefilterPipeline);
    frameConvolutionBloomScreenPreparePSO = ShaderPipeline::GetReadyPSO(convolutionBloomScreenPreparePipeline);
    frameConvolutionBloomKernelPreparePSO = ShaderPipeline::GetReadyPSO(convolutionBloomKernelPreparePipeline);
    frameConvolutionBloomNormalizeKernelSpectrumPSO = ShaderPipeline::GetReadyPSO(convolutionBloomNormalizeKernelSpectrumPipeline);
    frameConvolutionBloomResolvePSO = ShaderPipeline::GetReadyPSO(convolutionBloomResolvePipeline);
}

bool Bloom::Dispatch(RenderBackend &backend) const {
    PROFILER_CPU_SCOPED_EVENT("Bloom::Dispatch");

    const RenderFrameSettings &renderFrameSettings = backend.GetFrameSettings();

    const RenderBloomMode bloomMode = renderFrameSettings.bloomMode;
    switch (bloomMode) {
    case RenderBloomMode::Pyramid:
        if (!frameBloomPrefilterPSO || !frameBloomDownsampleHorizontalPSO || !frameBloomDownsampleVerticalPSO || !frameBloomUpsamplePSO) {
            return false;
        }
        return DispatchPyramidBloom(backend);
    case RenderBloomMode::Convolution:
        if (!frameConvolutionBloomPrefilterPSO || !frameConvolutionBloomScreenPreparePSO || !frameConvolutionBloomResolvePSO) {
            return false;
        }
        return DispatchConvolutionBloom(backend);
    default:
        return false;
    }
}
