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
#include "Render/GpuTiming.h"
#include "Shaders/Bloom/BloomInterop.h"

bool Bloom::DispatchPyramidBloom(RenderBackend &backend) const {
    PROFILER_CPU_SCOPED_EVENT("Bloom::DispatchPyramidBloom");

    RHI::CommandList *commandList = backend.GetCommandList();
    RHI::Texture *inputColorTexture = backend.GetPostProcessInputTexture();
    const FrameBloom &data = backend.GetFrameCamera()->bloom;

    if (data.bloomMipCount < 2) {
        return false;
    }

    RHI::renderer->Barrier(commandList, RHI::Renderer::MakeTextureBarrier(inputColorTexture, RHI::GPUResourceState::ShaderResource, RHI::GPUResourceState::ShaderResourceCompute));

    // threshold 를 적용해 밝은 영역만 필터링하여 mip-0 에 blur downsample 한다.
    if (!DispatchPyramidBloomPrefilterPass(backend)) {
        RHI::renderer->Barrier(commandList, RHI::Renderer::MakeTextureBarrier(inputColorTexture, RHI::GPUResourceState::ShaderResourceCompute, RHI::GPUResourceState::ShaderResource));
        return false;
    }

    // mip 1 부터 가로 Gaussian 으로 축소한 뒤 같은 해상도에서 세로 Gaussian 을 적용한다.
    for (uint32_t mipLevel = 1; mipLevel < data.bloomMipCount; ++mipLevel) {
        if (!DispatchPyramidBloomDownsamplePass(backend, mipLevel)) {
            RHI::renderer->Barrier(commandList, RHI::Renderer::MakeTextureBarrier(inputColorTexture, RHI::GPUResourceState::ShaderResourceCompute, RHI::GPUResourceState::ShaderResource));
            return false;
        }
    }

    // 낮은 해상도 mip 부터 높은 해상도 mip 으로 한 단계씩 upsampling 한다.
    // 누적 bloom color 와 현재 mip 의 downsample 결과를 가중치 합이 1 이 되도록 보간해, 같은 빛이 단계마다 중복 가산되지 않게 한다.
    RHI::renderer->SetPSO(commandList, frameBloomUpsamplePSO);

    for (uint32_t mipLevel = data.bloomMipCount - 1; mipLevel > 0; --mipLevel) {
        const uint32_t outputMipLevel = mipLevel - 1;

        if (!DispatchPyramidBloomUpsamplePass(backend, outputMipLevel)) {
            RHI::renderer->Barrier(commandList, RHI::Renderer::MakeTextureBarrier(inputColorTexture, RHI::GPUResourceState::ShaderResourceCompute, RHI::GPUResourceState::ShaderResource));
            return false;
        }
    }

    RHI::renderer->Barrier(commandList, RHI::Renderer::MakeTextureBarrier(inputColorTexture, RHI::GPUResourceState::ShaderResourceCompute, RHI::GPUResourceState::ShaderResource));

    return true;
}

bool Bloom::DispatchPyramidBloomPrefilterPass(RenderBackend &backend) const {
    RHI::CommandList *commandList = backend.GetCommandList();
    const FrameBloom &data = backend.GetFrameCamera()->bloom;
    const RenderFrameSettings &settings = backend.GetFrameSettings();
    const uint32_t outputWidth = data.bloomMipWidths[0];
    const uint32_t outputHeight = data.bloomMipHeights[0];

    if (data.renderWidth == 0 || data.renderHeight == 0 || outputWidth == 0 || outputHeight == 0) {
        return false;
    }

    BloomPrefilterParams prefilterParams = {};
    prefilterParams.outputSize = uint2(outputWidth, outputHeight);
    prefilterParams.inputTexelSize = float2(1.0f / data.renderWidth, 1.0f / data.renderHeight);
    prefilterParams.outputTexelSize = float2(1.0f / outputWidth, 1.0f / outputHeight);
    prefilterParams.threshold = settings.bloomThreshold;
    prefilterParams.softThreshold = settings.bloomSoftThreshold;
    prefilterParams.prefilterQuality = settings.pyramidBloomPrefilterQuality;
    prefilterParams.radius = settings.pyramidBloomPrefilterRadius;

    RHI::renderer->SetPSO(commandList, frameBloomPrefilterPSO);
    GpuTiming::ScopedTimer gpuScope(backend.GetGpuTiming(), commandList, GpuTiming::Tag::BloomPrefilter);

    RHI::renderer->Barrier(commandList, RHI::Renderer::MakeTextureBarrier(data.bloomDownTexture, RHI::GPUResourceState::ShaderResource, RHI::GPUResourceState::UnorderedAccess, 0, 0));

    RHI::renderer->SetTexture(commandList, 0, false, backend.GetPostProcessInputTexture(), RHI::ViewID::PrimaryID);
    RHI::renderer->SetTexture(commandList, 0, true, data.bloomDownTexture, data.bloomDownMipUAVs[0]);
    RHI::renderer->SetConstants(commandList, 0, &prefilterParams, sizeof(prefilterParams), 0);

    const uint32_t threadGroupCountX = BE1::DivCeil(outputWidth, BloomBlockSizeX);
    const uint32_t threadGroupCountY = BE1::DivCeil(outputHeight, BloomBlockSizeY);
    RHI::renderer->Dispatch(commandList, threadGroupCountX, threadGroupCountY, 1);

    RHI::renderer->Barrier(commandList, RHI::Renderer::MakeTextureBarrier(data.bloomDownTexture, RHI::GPUResourceState::UnorderedAccess, RHI::GPUResourceState::ShaderResource, 0, 0));

    return true;
}

bool Bloom::DispatchPyramidBloomDownsamplePass(RenderBackend &backend, uint32_t outputMipLevel) const {
    RHI::CommandList *commandList = backend.GetCommandList();
    const FrameBloom &data = backend.GetFrameCamera()->bloom;
    const uint32_t inputMipLevel = outputMipLevel - 1;
    const uint32_t inputWidth = data.bloomMipWidths[inputMipLevel];
    const uint32_t inputHeight = data.bloomMipHeights[inputMipLevel];
    const uint32_t outputWidth = data.bloomMipWidths[outputMipLevel];
    const uint32_t outputHeight = data.bloomMipHeights[outputMipLevel];

    if (inputWidth == 0 || inputHeight == 0 || outputWidth == 0 || outputHeight == 0) {
        return false;
    }

    BloomDownsampleParams downsampleParams = {};
    downsampleParams.outputSize = uint2(outputWidth, outputHeight);
    downsampleParams.outputTexelSize = float2(1.0f / outputWidth, 1.0f / outputHeight);
    const float radius = backend.GetFrameSettings().pyramidBloomDownsampleRadius;
    downsampleParams.sampleStepUV = (2.0f * radius) / inputWidth;

    GpuTiming::ScopedTimer gpuScope(backend.GetGpuTiming(), commandList, GpuTiming::Tag::BloomDownsample);

    // bloomUpTexture 를 가로 패스의 임시 출력으로 사용한다.
    RHI::renderer->SetPSO(commandList, frameBloomDownsampleHorizontalPSO);
    RHI::renderer->Barrier(commandList, RHI::Renderer::MakeTextureBarrier(data.bloomUpTexture, RHI::GPUResourceState::ShaderResource, RHI::GPUResourceState::UnorderedAccess, 0, outputMipLevel));
    RHI::renderer->SetTexture(commandList, 0, false, data.bloomDownTexture, data.bloomDownMipSRVs[inputMipLevel]);
    RHI::renderer->SetTexture(commandList, 0, true, data.bloomUpTexture, data.bloomUpMipUAVs[outputMipLevel]);
    RHI::renderer->SetConstants(commandList, 0, &downsampleParams, sizeof(downsampleParams), 0);

    const uint32_t threadGroupCountX = BE1::DivCeil(outputWidth, BloomBlockSizeX);
    const uint32_t threadGroupCountY = BE1::DivCeil(outputHeight, BloomBlockSizeY);
    RHI::renderer->Dispatch(commandList, threadGroupCountX, threadGroupCountY, 1);

    downsampleParams.sampleStepUV = radius * downsampleParams.outputTexelSize.y;

    RHI::renderer->SetPSO(commandList, frameBloomDownsampleVerticalPSO);
    RHI::renderer->Barrier(commandList, RHI::Renderer::MakeTextureBarrier(data.bloomUpTexture, RHI::GPUResourceState::UnorderedAccess, RHI::GPUResourceState::ShaderResource, 0, outputMipLevel));
    RHI::renderer->Barrier(commandList, RHI::Renderer::MakeTextureBarrier(data.bloomDownTexture, RHI::GPUResourceState::ShaderResource, RHI::GPUResourceState::UnorderedAccess, 0, outputMipLevel));
    RHI::renderer->SetTexture(commandList, 0, false, data.bloomUpTexture, data.bloomUpMipSRVs[outputMipLevel]);
    RHI::renderer->SetTexture(commandList, 0, true, data.bloomDownTexture, data.bloomDownMipUAVs[outputMipLevel]);
    RHI::renderer->SetConstants(commandList, 0, &downsampleParams, sizeof(downsampleParams), 0);
    RHI::renderer->Dispatch(commandList, threadGroupCountX, threadGroupCountY, 1);

    RHI::renderer->Barrier(commandList, RHI::Renderer::MakeTextureBarrier(data.bloomDownTexture, RHI::GPUResourceState::UnorderedAccess, RHI::GPUResourceState::ShaderResource, 0, outputMipLevel));

    return true;
}

bool Bloom::DispatchPyramidBloomUpsamplePass(RenderBackend &backend, uint32_t outputMipLevel) const {
    RHI::CommandList *commandList = backend.GetCommandList();
    const FrameBloom &data = backend.GetFrameCamera()->bloom;
    const RenderFrameSettings &settings = backend.GetFrameSettings();
    const uint32_t inputMipLevel = outputMipLevel + 1;
    const uint32_t lowerWidth = data.bloomMipWidths[inputMipLevel];
    const uint32_t lowerHeight = data.bloomMipHeights[inputMipLevel];
    const uint32_t outputWidth = data.bloomMipWidths[outputMipLevel];
    const uint32_t outputHeight = data.bloomMipHeights[outputMipLevel];

    if (lowerWidth == 0 || lowerHeight == 0 || outputWidth == 0 || outputHeight == 0) {
        return false;
    }

    BloomUpsampleParams bloomParams = {};
    bloomParams.outputSize = uint2(outputWidth, outputHeight);
    bloomParams.inputTexelSize = float2(1.0f / lowerWidth, 1.0f / lowerHeight);
    bloomParams.outputTexelSize = float2(1.0f / outputWidth, 1.0f / outputHeight);
    bloomParams.weight = BE1::Math::Lerp(0.05f, 0.95f, settings.pyramidBloomScatter);
    bloomParams.radius = settings.pyramidBloomUpsampleRadius;

    const bool firstUpsample = inputMipLevel == data.bloomMipCount - 1;
    RHI::Texture *lowerTexture = firstUpsample ? data.bloomDownTexture : data.bloomUpTexture;
    RHI::ViewID lowerViewID = firstUpsample ? data.bloomDownMipSRVs[inputMipLevel] : data.bloomUpMipSRVs[inputMipLevel];

    GpuTiming::ScopedTimer gpuScope(backend.GetGpuTiming(), commandList, GpuTiming::Tag::BloomUpsample);

    RHI::renderer->Barrier(commandList, RHI::Renderer::MakeTextureBarrier(data.bloomUpTexture, RHI::GPUResourceState::ShaderResource, RHI::GPUResourceState::UnorderedAccess, 0, outputMipLevel));

    RHI::renderer->SetTexture(commandList, 0, false, data.bloomDownTexture, data.bloomDownMipSRVs[outputMipLevel]);
    RHI::renderer->SetTexture(commandList, 1, false, lowerTexture, lowerViewID);
    RHI::renderer->SetTexture(commandList, 0, true, data.bloomUpTexture, data.bloomUpMipUAVs[outputMipLevel]);
    RHI::renderer->SetConstants(commandList, 0, &bloomParams, sizeof(bloomParams), 0);

    const uint32_t threadGroupCountX = BE1::DivCeil(outputWidth, BloomBlockSizeX);
    const uint32_t threadGroupCountY = BE1::DivCeil(outputHeight, BloomBlockSizeY);
    RHI::renderer->Dispatch(commandList, threadGroupCountX, threadGroupCountY, 1);

    RHI::renderer->Barrier(commandList, RHI::Renderer::MakeTextureBarrier(data.bloomUpTexture, RHI::GPUResourceState::UnorderedAccess, RHI::GPUResourceState::ShaderResource, 0, outputMipLevel));

    return true;
}
