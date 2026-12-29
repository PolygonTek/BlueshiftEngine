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

static uint32_t SelectConvolutionBloomScreenMip(const FrameBloom &data) {
    // 축별로 폭이 3 texel 이하면 위치에 관계없이 최대 4 texel 을 두 번의 선형 샘플링으로 처리할 수 있다.
    const float maxInputW = 3.0f * data.fftBloomMappedContentRect.w;
    const float maxInputH = 3.0f * data.fftBloomMappedContentRect.h;
    uint32_t mipLevel = 0;
    while (mipLevel + 1 < data.fftBloomConvolutionOutputMipCount && ((data.fftBloomConvolutionOutputWidth >> mipLevel) > maxInputW || (data.fftBloomConvolutionOutputHeight >> mipLevel) > maxInputH)) {
        ++mipLevel;
    }
    return mipLevel;
}

bool Bloom::DispatchConvolutionBloom(RenderBackend &backend) const {
    PROFILER_CPU_SCOPED_EVENT("Bloom::DispatchConvolutionBloom");

    const FrameBloom &data = backend.GetFrameCamera()->bloom;

    if (data.renderWidth == 0 || data.renderHeight == 0 || data.fftBloomWidth == 0 || data.fftBloomHeight == 0 ||
        data.fftBloomMappedContentRect.w <= 0.0f || data.fftBloomMappedContentRect.h <= 0.0f) {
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

    // 화면 이미지에 bloom prefilter 를 적용하고, 면적 필터에 필요한 mip 까지만 생성한다.
    const uint32_t screenMipLevel = SelectConvolutionBloomScreenMip(data);
    if (!DispatchConvolutionBloomScreenPrefilter(backend, screenMipLevel)) {
        return false;
    }

    // 선택한 화면 mip 을 FFT 의 content 영역으로 리샘플링한다.
    DispatchConvolutionBloomScreenPrepare(backend, screenMipLevel);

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
    bloomParams.kernelCenterUv = float2(data.fftBloomKernelCenterUv.x, data.fftBloomKernelCenterUv.y);

    // 셰이더와 동일한 회전 및 non-uniform scale 을 적용한 source texel footprint 로 mip level 을 계산한다.
    const auto footprintSquared = [inputW, inputH](const float2 &uvStep) {
        const float x = uvStep.x * inputW;
        const float y = uvStep.y * inputH;
        return x * x + y * y;
    };
    const float maxFootprintSq = BE1::Max(footprintSquared(bloomParams.kernelUvStepX), footprintSquared(bloomParams.kernelUvStepY));
    bloomParams.kernelMipLevel = 0.5f * BE1::Math::Log2(BE1::Max(maxFootprintSq, 1.0f));
    bloomParams.kernelUvLimit = float2(1.0f, 1.0f);

    if (data.fftBloomRadialGlowSigma > 0.0f) {
        const float sigmaSq = data.fftBloomRadialGlowSigma * data.fftBloomRadialGlowSigma;
        bloomParams.radialGlowInvSigmaSq = 1.0f / sigmaSq;

        if (data.fftBloomRadialGlowWeight == 1.0f) {
            // Glow 만 확인할 때는 회절 텍스처 샘플링을 생략한다.
            bloomParams.kernelUvLimit = float2(0.0f, 0.0f);
            bloomParams.radialGlowAmplitude = 1.0f;
        } else {
            // Dual-real FFT 에서 B 와 Glow 의 크기 차이가 클 때 발생하는 정밀도 손실을 줄인다.
            // Gaussian 적분값 2πσ² 로 크기를 맞추고 최종 정규화에는 실제 FFT 입력의 합을 사용한다.
            const float kernelArea = data.fftBloomMappedKernelSize.x * data.fftBloomMappedKernelSize.y;
            bloomParams.radialGlowAmplitude = data.fftBloomApertureKernelMeanLuminance * kernelArea * bloomParams.radialGlowInvSigmaSq / (2.0f * BE1::Math::Pi);
        }
    }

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
    bloomParams.radialGlowWeight = data.fftBloomRadialGlowWeight;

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

bool Bloom::DispatchConvolutionBloomScreenPrefilter(RenderBackend &backend, uint32_t screenMipLevel) const {
    PROFILER_CPU_SCOPED_EVENT("Bloom::DispatchConvolutionBloomScreenPrefilter");

    RHI::CommandList *commandList = backend.GetCommandList();
    GpuTiming &gpuTiming = backend.GetGpuTiming();
    const FrameBloom &data = backend.GetFrameCamera()->bloom;
    const RenderFrameSettings &renderFrameSettings = backend.GetFrameSettings();

    RHI::Texture *inputTexture = backend.GetPostProcessInputTexture();
    RHI::Texture *outputTexture = data.fftBloomConvolutionOutputTexture;
    const uint32_t inputW = inputTexture ? inputTexture->GetWidth() : 0;
    const uint32_t inputH = inputTexture ? inputTexture->GetHeight() : 0;
    const uint32_t outputW = data.fftBloomConvolutionOutputWidth;
    const uint32_t outputH = data.fftBloomConvolutionOutputHeight;
    if (!outputTexture || inputW == 0 || inputH == 0 || outputW == 0 || outputH == 0 ||
        screenMipLevel >= data.fftBloomConvolutionOutputMipCount ||
        !data.fftBloomConvolutionOutputMipUAVs[0].IsValid() || !data.fftBloomConvolutionOutputMipSRVs[screenMipLevel].IsValid()) {
        return false;
    }

    GpuTiming::ScopedTimer gpuScope(gpuTiming, commandList, GpuTiming::Tag::ConvolutionBloomScreenPrefilter);

    RHI::GPUBarrier startBarriers[] = {
        RHI::Renderer::MakeTextureBarrier(inputTexture, RHI::GPUResourceState::ShaderResource, RHI::GPUResourceState::ShaderResourceCompute),
        RHI::Renderer::MakeTextureBarrier(outputTexture, RHI::GPUResourceState::ShaderResource, RHI::GPUResourceState::UnorderedAccess, 0, 0)
    };
    RHI::renderer->Barrier(commandList, startBarriers, COUNT_OF(startBarriers));

    ConvolutionBloomPrefilterParams bloomParams = {};
    bloomParams.inputSize = uint2(inputW, inputH);
    bloomParams.outputSize = uint2(outputW, outputH);
    bloomParams.threshold = renderFrameSettings.bloomThreshold;
    bloomParams.softThreshold = renderFrameSettings.bloomSoftThreshold;

    RHI::renderer->SetPSO(commandList, frameConvolutionBloomPrefilterPSO);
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

    if (screenMipLevel == 0) {
        return true;
    }

    // 밝기 추출은 mip 0 에서 끝났다. 이후에는 threshold 를 0 으로 두고 홀수 크기까지 처리하는 Box 필터만 사용한다.
    ConvolutionBloomPrefilterParams mipParams = {};
    mipParams.inputSize = uint2(outputW, outputH);
    for (uint32_t mipLevel = 1; mipLevel <= screenMipLevel; ++mipLevel) {
        mipParams.outputSize = uint2(BE1::Max(1u, outputW >> mipLevel), BE1::Max(1u, outputH >> mipLevel));
        RHI::renderer->Barrier(commandList, RHI::Renderer::MakeTextureBarrier(outputTexture, RHI::GPUResourceState::ShaderResource, RHI::GPUResourceState::UnorderedAccess, 0, mipLevel));
        RHI::renderer->SetTexture(commandList, 0, false, outputTexture, data.fftBloomConvolutionOutputMipSRVs[mipLevel - 1]);
        RHI::renderer->SetTexture(commandList, 0, true, outputTexture, data.fftBloomConvolutionOutputMipUAVs[mipLevel]);
        RHI::renderer->SetConstants(commandList, 0, &mipParams, sizeof(mipParams), 0);

        const uint32_t mipGroupCountX = BE1::DivCeil(mipParams.outputSize.x, BloomBlockSizeX);
        const uint32_t mipGroupCountY = BE1::DivCeil(mipParams.outputSize.y, BloomBlockSizeY);
        RHI::renderer->Dispatch(commandList, mipGroupCountX, mipGroupCountY, 1);
        RHI::renderer->Barrier(commandList, RHI::Renderer::MakeTextureBarrier(outputTexture, RHI::GPUResourceState::UnorderedAccess, RHI::GPUResourceState::ShaderResource, 0, mipLevel));
        mipParams.inputSize = mipParams.outputSize;
    }

    return true;
}

void Bloom::DispatchConvolutionBloomScreenPrepare(RenderBackend &backend, uint32_t screenMipLevel) const {
    PROFILER_CPU_SCOPED_EVENT("Bloom::DispatchConvolutionBloomScreenPrepare");

    RHI::CommandList *commandList = backend.GetCommandList();
    GpuTiming &gpuTiming = backend.GetGpuTiming();
    const FrameBloom &data = backend.GetFrameCamera()->bloom;

    const uint32_t inputW = BE1::Max(1u, data.fftBloomConvolutionOutputWidth >> screenMipLevel);
    const uint32_t inputH = BE1::Max(1u, data.fftBloomConvolutionOutputHeight >> screenMipLevel);
    const uint32_t outputW = data.fftBloomWidth;
    const uint32_t outputH = data.fftBloomHeight;
    const BE1::RectF &content = data.fftBloomMappedContentRect;

    ConvolutionBloomScreenPrepareParams bloomParams = {};
    bloomParams.outputSize = uint2(outputW, outputH);
    bloomParams.contentOffset = float2(content.x, content.y);
    bloomParams.inputSize = float2(static_cast<float>(inputW), static_cast<float>(inputH));
    bloomParams.inputTexelSize = float2(1.0f / inputW, 1.0f / inputH);
    bloomParams.inputTexelsPerOutputTexel = float2(inputW / content.w, inputH / content.h);
    bloomParams.invSampleArea = 1.0f / (bloomParams.inputTexelsPerOutputTexel.x * bloomParams.inputTexelsPerOutputTexel.y);

    RHI::Texture *inputTexture = data.fftBloomConvolutionOutputTexture;
    RHI::Buffer *outputBuffer = data.fftBloomScratchBufferA;

    GpuTiming::ScopedTimer gpuScope(gpuTiming, commandList, GpuTiming::Tag::ConvolutionBloomScreenPrepare);

    RHI::renderer->Barrier(commandList, RHI::Renderer::MakeBufferBarrier(outputBuffer, RHI::GPUResourceState::Undefined, RHI::GPUResourceState::UnorderedAccess));

    RHI::renderer->SetPSO(commandList, frameConvolutionBloomScreenPreparePSO);
    RHI::renderer->SetTexture(commandList, 0, false, inputTexture, data.fftBloomConvolutionOutputMipSRVs[screenMipLevel]);
    RHI::renderer->SetBuffer(commandList, 0, true, outputBuffer);
    RHI::renderer->SetConstants(commandList, 0, &bloomParams, sizeof(bloomParams), 0);

    const uint32_t threadGroupCountX = BE1::DivCeil(outputW, BloomBlockSizeX);
    const uint32_t threadGroupCountY = BE1::DivCeil(outputH, BloomBlockSizeY);
    RHI::renderer->Dispatch(commandList, threadGroupCountX, threadGroupCountY, 1);

    RHI::renderer->Barrier(commandList, RHI::Renderer::MakeBufferBarrier(outputBuffer, RHI::GPUResourceState::UnorderedAccess, RHI::GPUResourceState::Undefined));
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
