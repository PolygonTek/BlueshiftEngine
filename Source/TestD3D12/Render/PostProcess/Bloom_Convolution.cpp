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
#include "Render/RenderSystem.h"
#include "Render/Backend/RenderBackend.h"
#include "Render/RenderInternal.h"
#include "Render/GpuTiming.h"
#include "Render/GpuFFT.h"
#include "Shaders/Bloom/BloomInterop.h"

bool Bloom::DispatchConvolutionBloom(RenderBackend &backend) const {
    PROFILER_CPU_SCOPED_EVENT("Bloom::DispatchConvolutionBloom");

    const FrameBloom &data = backend.GetFrameCamera()->bloom;

    if (data.renderWidth == 0 || data.renderHeight == 0 || data.fftBloomWidth == 0 || data.fftBloomHeight == 0) {
        return false;
    }

    // 커널 버퍼 업데이트가 필요한 경우에만 실행
    if (data.fftBloomKernelDirty) {
        if (!data.fftBloomKernelSourceTexture || !frameConvolutionBloomKernelPreparePSO || !frameConvolutionBloomNormalizeKernelSpectrumPSO) {
            return false;
        }

        // 커널 이미지로 버퍼 준비 (축소 스케일, 회전)
        if (!DispatchConvolutionBloomKernelPrepare(backend)) {
            return false;
        }

        // 커널을 A 에서 B 로 변환한 뒤 정규화된 스펙트럼만 별도 버퍼에 보관한다.
        if (!DispatchConvolutionBloomFFT(backend)) {
            return false;
        }

        // 커널 버퍼 FFT 결과를 정규화한다.
        DispatchConvolutionBloomNormalizeKernelSpectrum(backend);
    }

    // 화면 이미지에 bloom prefilter 를 적용하고, 축소 샘플링에 사용할 밉체인을 만든다.
    if (!DispatchConvolutionBloomScreenPrefilter(backend)) {
        return false;
    }

    // 화면 이미지로 버퍼 준비 (축소 스케일)
    if (!DispatchConvolutionBloomScreenPrepare(backend)) {
        return false;
    }

    // 화면 버퍼 FFT (A -> B)
    if (!DispatchConvolutionBloomFFT(backend)) {
        return false;
    }

    // 화면 스펙트럼과 커널 스펙트럼의 Hadamard 곱 (B * Kernel -> A)
    if (!DispatchConvolutionBloomMultiplySpectrum(backend)) {
        return false;
    }

    // 결과를 IFFT (A -> B)
    if (!DispatchConvolutionBloomIFFT(backend)) {
        return false;
    }

    // IFFT 결과 버퍼를 스크린 half-res 텍스쳐 (fftBloomConvolutionOutputTexture) 에 resolve
    if (!DispatchConvolutionBloomResolve(backend)) {
        return false;
    }

    return true;
}

bool Bloom::DispatchConvolutionBloomKernelPrepare(RenderBackend &backend) const {
    PROFILER_CPU_SCOPED_EVENT("Bloom::DispatchConvolutionBloomKernelPrepare");

    RHI::CommandList *commandList = backend.GetCommandList();
    GpuTiming &gpuTiming = backend.GetGpuTiming();
    const FrameBloom &data = backend.GetFrameCamera()->bloom;

    RHI::Texture *sourceTexture = data.fftBloomKernelSourceTexture;
    RHI::Buffer *spatialBuffer = data.fftBloomScratchBufferA;
    const uint32_t inputW = sourceTexture->GetWidth();
    const uint32_t inputH = sourceTexture->GetHeight();
    const uint32_t outputW = data.fftBloomWidth;
    const uint32_t outputH = data.fftBloomHeight;
    if (inputW == 0 || inputH == 0 || outputW == 0 || outputH == 0) {
        return false;
    }

    float rotationSin;
    float rotationCos;
    BE1::Math::SinCos(DEG2RAD(data.fftBloomKernelRotation), rotationSin, rotationCos);

    // FFT 각 축의 한 texel 을 커널 UV 단위로 변환한 뒤 역회전한다. 직사각형 FFT 에서도 화면상 회전각이 유지된다.
    const float invKernelW = 1.0f / data.fftBloomMappedKernelSize.x;
    const float invKernelH = 1.0f / data.fftBloomMappedKernelSize.y;
    ConvolutionBloomKernelPrepareParams bloomParams = {};
    bloomParams.outputSize = uint2(outputW, outputH);
    bloomParams.kernelUvStepX = float2(rotationCos * invKernelW, -rotationSin * invKernelW);
    bloomParams.kernelUvStepY = float2(rotationSin * invKernelH, rotationCos * invKernelH);

    // 셰이더와 동일한 회전 및 non-uniform scale 을 적용한 source texel footprint 로 mip level 을 계산한다.
    const auto footprintSquared = [inputW, inputH](const float2 &uvStep) {
        const float x = uvStep.x * inputW;
        const float y = uvStep.y * inputH;
        return x * x + y * y;
    };
    const float maxFootprintSq = BE1::Max(footprintSquared(bloomParams.kernelUvStepX), footprintSquared(bloomParams.kernelUvStepY));
    bloomParams.kernelMipLevel = 0.5f * BE1::Math::Log2(BE1::Max(maxFootprintSq, 1.0f));

    RHI::GPUBarrier startBarriers[] = {
        RHI::Renderer::MakeBufferBarrier(spatialBuffer, RHI::GPUResourceState::Undefined, RHI::GPUResourceState::UnorderedAccess)
    };
    GpuTiming::ScopedTimer gpuScope(gpuTiming, commandList, GpuTiming::Tag::ConvolutionBloomKernelPrepare);

    RHI::renderer->Barrier(commandList, startBarriers, COUNT_OF(startBarriers));

    RHI::renderer->SetPSO(commandList, frameConvolutionBloomKernelPreparePSO);
    RHI::renderer->SetTexture(commandList, 0, false, sourceTexture);
    RHI::renderer->SetBuffer(commandList, 0, true, spatialBuffer);
    RHI::renderer->SetConstants(commandList, 0, &bloomParams, sizeof(bloomParams), 0);

    const uint32_t threadGroupCountX = BE1::DivCeil(outputW, BloomBlockSizeX);
    const uint32_t threadGroupCountY = BE1::DivCeil(outputH, BloomBlockSizeY);
    RHI::renderer->Dispatch(commandList, threadGroupCountX, threadGroupCountY, 1);

    RHI::GPUBarrier endBarriers[] = {
        RHI::Renderer::MakeBufferBarrier(spatialBuffer, RHI::GPUResourceState::UnorderedAccess, RHI::GPUResourceState::Undefined)
    };
    RHI::renderer->Barrier(commandList, endBarriers, COUNT_OF(endBarriers));

    return true;
}

void Bloom::DispatchConvolutionBloomNormalizeKernelSpectrum(RenderBackend &backend) const {
    PROFILER_CPU_SCOPED_EVENT("Bloom::DispatchConvolutionBloomNormalizeKernelSpectrum");

    RHI::CommandList *commandList = backend.GetCommandList();
    const FrameBloom &data = backend.GetFrameCamera()->bloom;
    RHI::Buffer *inputSpectrum = data.fftBloomScratchBufferB;
    RHI::Buffer *normalizedSpectrum = data.fftBloomKernelSpectrumBuffer;

    ConvolutionBloomNormalizeKernelSpectrumParams bloomParams = {};
    bloomParams.channelElementCount = data.fftBloomWidth * data.fftBloomHeight / 2;

    GpuTiming::ScopedTimer gpuScope(backend.GetGpuTiming(), commandList, GpuTiming::Tag::ConvolutionBloomNormalizeKernelSpectrum);

    RHI::GPUBarrier startBarriers[] = {
        RHI::Renderer::MakeBufferBarrier(inputSpectrum, RHI::GPUResourceState::Undefined, RHI::GPUResourceState::ShaderResourceCompute),
        RHI::Renderer::MakeBufferBarrier(normalizedSpectrum, RHI::GPUResourceState::Undefined, RHI::GPUResourceState::UnorderedAccess)
    };
    RHI::renderer->Barrier(commandList, startBarriers, COUNT_OF(startBarriers));

    RHI::renderer->SetPSO(commandList, frameConvolutionBloomNormalizeKernelSpectrumPSO);
    RHI::renderer->SetBuffer(commandList, 0, false, inputSpectrum);
    RHI::renderer->SetBuffer(commandList, 0, true, normalizedSpectrum);
    RHI::renderer->SetConstants(commandList, 0, &bloomParams, sizeof(bloomParams), 0);

    const uint32_t threadGroupCount = BE1::DivCeil(bloomParams.channelElementCount, ConvolutionBloomNormalizeKernelSpectrumBlockSize);
    RHI::renderer->Dispatch(commandList, threadGroupCount, 1, 1);

    RHI::GPUBarrier endBarriers[] = {
        RHI::Renderer::MakeBufferBarrier(inputSpectrum, RHI::GPUResourceState::ShaderResourceCompute, RHI::GPUResourceState::Undefined),
        RHI::Renderer::MakeBufferBarrier(normalizedSpectrum, RHI::GPUResourceState::UnorderedAccess, RHI::GPUResourceState::Undefined)
    };
    RHI::renderer->Barrier(commandList, endBarriers, COUNT_OF(endBarriers));
}

bool Bloom::DispatchConvolutionBloomScreenPrefilter(RenderBackend &backend) const {
    PROFILER_CPU_SCOPED_EVENT("Bloom::DispatchConvolutionBloomScreenPrefilter");

    RHI::CommandList *commandList = backend.GetCommandList();
    GpuTiming &gpuTiming = backend.GetGpuTiming();
    RHI::Texture *inputColorTexture = backend.GetPostProcessInputTexture();
    const FrameBloom &data = backend.GetFrameCamera()->bloom;
    const RenderFrameSettings &renderFrameSettings = backend.GetFrameSettings();

    RHI::Texture *inputTexture = inputColorTexture;
    RHI::Texture *outputTexture = data.fftBloomConvolutionOutputTexture;
    const uint32_t inputW = inputTexture ? inputTexture->GetWidth() : 0;
    const uint32_t inputH = inputTexture ? inputTexture->GetHeight() : 0;
    const uint32_t outputW = data.fftBloomConvolutionOutputWidth;
    const uint32_t outputH = data.fftBloomConvolutionOutputHeight;
    const uint32_t mipLevelCount = data.fftBloomConvolutionOutputMipCount;
    if (inputW == 0 || inputH == 0 || outputW == 0 || outputH == 0 || mipLevelCount == 0 || !data.fftBloomConvolutionOutputMipUAVs[0].IsValid()) {
        return false;
    }

    const float bloomThreshold = renderFrameSettings.bloomThreshold;
    const float bloomSoftThreshold = renderFrameSettings.bloomSoftThreshold;
    const float convolutionBloomPrefilterRadius = renderFrameSettings.convolutionBloomPrefilterRadius;

    BloomPrefilterParams bloomParams = {};
    bloomParams.outputSize = uint2(outputW, outputH);
    bloomParams.inputTexelSize = float2(1.0f / inputW, 1.0f / inputH);
    bloomParams.outputTexelSize = float2(1.0f / outputW, 1.0f / outputH);
    bloomParams.threshold = bloomThreshold;
    bloomParams.softThreshold = bloomSoftThreshold;

    // RotatedGrid5Tap 경로를 사용하여 작은 화면 영역의 고립된 고휘도 샘플을 Karis weight 로 억제한다.
    bloomParams.prefilterQuality = 0.0f;
    bloomParams.radius = convolutionBloomPrefilterRadius;

    GpuTiming::ScopedTimer gpuScope(gpuTiming, commandList, GpuTiming::Tag::ConvolutionBloomScreenPrefilter);

    RHI::GPUBarrier startBarriers[] = {
        RHI::Renderer::MakeTextureBarrier(inputTexture, RHI::GPUResourceState::ShaderResource, RHI::GPUResourceState::ShaderResourceCompute),
        RHI::Renderer::MakeTextureBarrier(outputTexture, RHI::GPUResourceState::ShaderResource, RHI::GPUResourceState::UnorderedAccess, 0, 0)
    };
    RHI::renderer->Barrier(commandList, startBarriers, COUNT_OF(startBarriers));

    RHI::renderer->SetPSO(commandList, frameBloomPrefilterPSO);
    RHI::renderer->SetTexture(commandList, 0, false, inputTexture);
    RHI::renderer->SetTexture(commandList, 0, true, outputTexture, data.fftBloomConvolutionOutputMipUAVs[0]);
    RHI::renderer->SetConstants(commandList, 0, &bloomParams, sizeof(bloomParams), 0);

    const uint32_t threadGroupCountX = BE1::DivCeil(outputW, BloomBlockSizeX);
    const uint32_t threadGroupCountY = BE1::DivCeil(outputH, BloomBlockSizeY);
    RHI::renderer->Dispatch(commandList, threadGroupCountX, threadGroupCountY, 1);

    RHI::GPUBarrier endBarriers[] = {
        RHI::Renderer::MakeTextureBarrier(inputTexture, RHI::GPUResourceState::ShaderResourceCompute, RHI::GPUResourceState::ShaderResource),
        RHI::Renderer::MakeTextureBarrier(outputTexture, RHI::GPUResourceState::UnorderedAccess, RHI::GPUResourceState::ShaderResource, 0, 0)
    };
    RHI::renderer->Barrier(commandList, endBarriers, COUNT_OF(endBarriers));

    if (mipLevelCount > 1) {
        RHI::renderer->GenerateMipChain(commandList, outputTexture, data.fftBloomConvolutionOutputMipSRVs, data.fftBloomConvolutionOutputMipUAVs, false);
    }

    return true;
}

bool Bloom::DispatchConvolutionBloomScreenPrepare(RenderBackend &backend) const {
    PROFILER_CPU_SCOPED_EVENT("Bloom::DispatchConvolutionBloomScreenPrepare");

    RHI::CommandList *commandList = backend.GetCommandList();
    GpuTiming &gpuTiming = backend.GetGpuTiming();
    const FrameBloom &data = backend.GetFrameCamera()->bloom;

    if (data.renderWidth == 0 || data.renderHeight == 0 || data.fftBloomWidth == 0 || data.fftBloomHeight == 0) {
        return false;
    }

    const uint32_t inputW = data.fftBloomConvolutionOutputWidth;
    const uint32_t inputH = data.fftBloomConvolutionOutputHeight;
    const uint32_t outputW = data.fftBloomWidth;
    const uint32_t outputH = data.fftBloomHeight;
    const uint32_t mipLevelCount = data.fftBloomConvolutionOutputMipCount;
    const float contentW = BE1::Max(data.fftBloomMappedContentRect.w, 1.0f);
    const float contentH = BE1::Max(data.fftBloomMappedContentRect.h, 1.0f);
    if (inputW == 0 || inputH == 0 || outputW == 0 || outputH == 0 || mipLevelCount == 0) {
        return false;
    }

    const float sourceTexelsPerOutputTexel = BE1::Max(static_cast<float>(inputW) / contentW, static_cast<float>(inputH) / contentH);
    const float screenMipLevel = BE1::Min(BE1::Max(BE1::Math::Log2(sourceTexelsPerOutputTexel), 0.0f), static_cast<float>(mipLevelCount - 1));

    ConvolutionBloomScreenPrepareParams bloomParams = {};
    bloomParams.outputSize = uint2(outputW, outputH);
    bloomParams.contentOffset = float2(data.fftBloomMappedContentRect.x, data.fftBloomMappedContentRect.y);
    bloomParams.contentSize = float2(data.fftBloomMappedContentRect.w, data.fftBloomMappedContentRect.h);
    bloomParams.screenMipLevel = screenMipLevel;

    RHI::Texture *inputTexture = data.fftBloomConvolutionOutputTexture;
    RHI::Buffer *outputBuffer = data.fftBloomScratchBufferA;

    GpuTiming::ScopedTimer gpuScope(gpuTiming, commandList, GpuTiming::Tag::ConvolutionBloomScreenPrepare);

    RHI::GPUBarrier startBarriers[] = {
        RHI::Renderer::MakeTextureBarrier(inputTexture, RHI::GPUResourceState::ShaderResource, RHI::GPUResourceState::ShaderResourceCompute),
        RHI::Renderer::MakeBufferBarrier(outputBuffer, RHI::GPUResourceState::Undefined, RHI::GPUResourceState::UnorderedAccess)
    };
    RHI::renderer->Barrier(commandList, startBarriers, COUNT_OF(startBarriers));

    RHI::renderer->SetPSO(commandList, frameConvolutionBloomScreenPreparePSO);
    RHI::renderer->SetTexture(commandList, 0, false, inputTexture);
    RHI::renderer->SetBuffer(commandList, 0, true, outputBuffer);
    RHI::renderer->SetConstants(commandList, 0, &bloomParams, sizeof(bloomParams), 0);

    const uint32_t threadGroupCountX = BE1::DivCeil(outputW, BloomBlockSizeX);
    const uint32_t threadGroupCountY = BE1::DivCeil(outputH, BloomBlockSizeY);
    RHI::renderer->Dispatch(commandList, threadGroupCountX, threadGroupCountY, 1);

    RHI::GPUBarrier endBarriers[] = {
        RHI::Renderer::MakeTextureBarrier(inputTexture, RHI::GPUResourceState::ShaderResourceCompute, RHI::GPUResourceState::ShaderResource),
        RHI::Renderer::MakeBufferBarrier(outputBuffer, RHI::GPUResourceState::UnorderedAccess, RHI::GPUResourceState::Undefined)
    };
    RHI::renderer->Barrier(commandList, endBarriers, COUNT_OF(endBarriers));

    return true;
}

bool Bloom::DispatchConvolutionBloomMultiplySpectrum(RenderBackend &backend) const {
    PROFILER_CPU_SCOPED_EVENT("Bloom::DispatchConvolutionBloomMultiplySpectrum");

    RHI::CommandList *commandList = backend.GetCommandList();
    GpuFFT &gpuFFT = renderSystem->GetGpuFFT();
    GpuTiming &gpuTiming = backend.GetGpuTiming();
    const FrameBloom &data = backend.GetFrameCamera()->bloom;
    const RenderFrameSettings &renderFrameSettings = backend.GetFrameSettings();

    if (data.renderWidth == 0 || data.renderHeight == 0 || data.fftBloomWidth == 0 || data.fftBloomHeight == 0) {
        return false;
    }

    constexpr uint32_t ColorPairCount = 2; // RG, B0

    GpuTiming::ScopedTimer gpuScope(gpuTiming, commandList, GpuTiming::Tag::ConvolutionBloomMultiplySpectrum);

    return gpuFFT.DispatchMultiplyPackedDualRealSpectrum2D(commandList,
        data.fftBloomKernelSpectrumBuffer,
        data.fftBloomScratchBufferB,
        data.fftBloomScratchBufferA,
        data.fftBloomWidth,
        data.fftBloomHeight,
        ColorPairCount,
        renderFrameSettings.convolutionBloomKernelGain);
}

bool Bloom::DispatchConvolutionBloomResolve(RenderBackend &backend) const {
    PROFILER_CPU_SCOPED_EVENT("Bloom::DispatchConvolutionBloomResolve");

    RHI::CommandList *commandList = backend.GetCommandList();
    GpuTiming &gpuTiming = backend.GetGpuTiming();
    const FrameBloom &data = backend.GetFrameCamera()->bloom;

    const uint32_t inputW = data.renderWidth;
    const uint32_t inputH = data.renderHeight;
    const uint32_t outputW = data.fftBloomConvolutionOutputWidth;
    const uint32_t outputH = data.fftBloomConvolutionOutputHeight;
    if (inputW == 0 || inputH == 0 || data.fftBloomWidth == 0 || data.fftBloomHeight == 0 || outputW == 0 || outputH == 0) {
        return false;
    }

    ConvolutionBloomResolveParams bloomParams = {};
    bloomParams.inputSize = uint2(data.fftBloomWidth, data.fftBloomHeight);
    bloomParams.outputSize = uint2(outputW, outputH);
    bloomParams.outputTexelSize = float2(1.0f / outputW, 1.0f / outputH);
    bloomParams.contentOffset = float2(data.fftBloomMappedContentRect.x, data.fftBloomMappedContentRect.y);
    bloomParams.contentSize = float2(data.fftBloomMappedContentRect.w, data.fftBloomMappedContentRect.h);

    RHI::Buffer *spatialBuffer = data.fftBloomScratchBufferB;
    RHI::Texture *outputTexture = data.fftBloomConvolutionOutputTexture;

    RHI::GPUBarrier startBarriers[] = {
        RHI::Renderer::MakeBufferBarrier(spatialBuffer, RHI::GPUResourceState::Undefined, RHI::GPUResourceState::ShaderResourceCompute),
        RHI::Renderer::MakeTextureBarrier(outputTexture, RHI::GPUResourceState::ShaderResource, RHI::GPUResourceState::UnorderedAccess)
    };
    GpuTiming::ScopedTimer gpuScope(gpuTiming, commandList, GpuTiming::Tag::ConvolutionBloomResolve);

    RHI::renderer->Barrier(commandList, startBarriers, COUNT_OF(startBarriers));

    RHI::renderer->SetPSO(commandList, frameConvolutionBloomResolvePSO);
    RHI::renderer->SetBuffer(commandList, 0, false, spatialBuffer);
    RHI::renderer->SetTexture(commandList, 0, true, outputTexture);
    RHI::renderer->SetConstants(commandList, 0, &bloomParams, sizeof(bloomParams), 0);

    const uint32_t threadGroupCountX = BE1::DivCeil(outputW, BloomBlockSizeX);
    const uint32_t threadGroupCountY = BE1::DivCeil(outputH, BloomBlockSizeY);
    RHI::renderer->Dispatch(commandList, threadGroupCountX, threadGroupCountY, 1);

    RHI::GPUBarrier endBarriers[] = {
        RHI::Renderer::MakeBufferBarrier(spatialBuffer, RHI::GPUResourceState::ShaderResourceCompute, RHI::GPUResourceState::Undefined),
        RHI::Renderer::MakeTextureBarrier(outputTexture, RHI::GPUResourceState::UnorderedAccess, RHI::GPUResourceState::ShaderResource)
    };
    RHI::renderer->Barrier(commandList, endBarriers, COUNT_OF(endBarriers));

    return true;
}

bool Bloom::DispatchConvolutionBloomFFT(RenderBackend &backend) const {
    RHI::CommandList *commandList = backend.GetCommandList();
    GpuFFT &gpuFFT = renderSystem->GetGpuFFT();
    GpuTiming &gpuTiming = backend.GetGpuTiming();
    const FrameBloom &data = backend.GetFrameCamera()->bloom;

    constexpr uint32_t PlaneCount = 2; // RG, B0

    GpuFFT::FFTSize fftSizeX, fftSizeY;
    if (!GpuFFT::GetGpuFFTSize(data.fftBloomWidth, fftSizeX) || !GpuFFT::GetGpuFFTSize(data.fftBloomHeight, fftSizeY)) {
        return false;
    }

    GpuTiming::ScopedTimer gpuScope(gpuTiming, commandList, GpuTiming::Tag::ConvolutionBloomFFT);

    return gpuFFT.DispatchFFTDualReal2D(commandList, data.fftBloomScratchBufferA, data.fftBloomScratchBufferB, fftSizeX, fftSizeY, PlaneCount);
}

bool Bloom::DispatchConvolutionBloomIFFT(RenderBackend &backend) const {
    RHI::CommandList *commandList = backend.GetCommandList();
    GpuFFT &gpuFFT = renderSystem->GetGpuFFT();
    GpuTiming &gpuTiming = backend.GetGpuTiming();
    const FrameBloom &data = backend.GetFrameCamera()->bloom;

    constexpr uint32_t PlaneCount = 2; // RG, B0

    GpuFFT::FFTSize fftSizeX, fftSizeY;
    if (!GpuFFT::GetGpuFFTSize(data.fftBloomWidth, fftSizeX) || !GpuFFT::GetGpuFFTSize(data.fftBloomHeight, fftSizeY)) {
        return false;
    }

    GpuTiming::ScopedTimer gpuScope(gpuTiming, commandList, GpuTiming::Tag::ConvolutionBloomIFFT);

    return gpuFFT.DispatchIFFTDualReal2D(commandList, data.fftBloomScratchBufferA, data.fftBloomScratchBufferB, fftSizeX, fftSizeY, PlaneCount);
}
