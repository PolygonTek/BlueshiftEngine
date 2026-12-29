#include "BloomInterop.h"
#include "../Colors.hlsli"

#define COMMON_ROOT_SIGNATURE "RootFlags(0), " \
    "DescriptorTable(SRV(t0), UAV(u0)), " \
    "RootConstants(num32BitConstants=1, b0)"

cbuffer BloomCB : register(b0) {
    ConvolutionBloomNormalizeKernelSpectrumParams bloomParams;
}

StructuredBuffer<float2> inputSpectrum : register(t0);
RWStructuredBuffer<float2> normalizedSpectrum : register(u0);

[RootSignature(COMMON_ROOT_SIGNATURE)]
[numthreads(ConvolutionBloomNormalizeKernelSpectrumBlockSize, 1, 1)]
void CSMain(uint3 dispatchThreadId : SV_DispatchThreadID) {
    const uint index = dispatchThreadId.x;
    const uint channelSize = bloomParams.channelElementCount;
    if (index >= channelSize) {
        return;
    }

    // 전치된 dual-real 스펙트럼은 R, G, B, 0 순서로 채널마다 W*H/2 개의 float2 를 사용한다.
    // 각 채널의 첫 실수부는 정변환 전 커널 샘플의 합이며, 허수부에는 Nyquist 성분이 들어 있다.
    const float3 kernelSum = float3(inputSpectrum[0].x, inputSpectrum[channelSize].x, inputSpectrum[2 * channelSize].x);
    const float energy = GetLuma(kernelSum);

    float2 r = 0.0;
    float2 g = 0.0;
    float2 b = 0.0;

    if (isfinite(energy) && energy > 1.0e-6f) {
        // 커널의 색을 유지하도록 모든 채널에 같은 휘도 정규화 계수를 적용한다.
        const float normalizationScale = rcp(energy);
        r = inputSpectrum[index] * normalizationScale;
        g = inputSpectrum[channelSize + index] * normalizationScale;
        b = inputSpectrum[2 * channelSize + index] * normalizationScale;
    }

    normalizedSpectrum[index] = r;
    normalizedSpectrum[channelSize + index] = g;
    normalizedSpectrum[2 * channelSize + index] = b;
    normalizedSpectrum[3 * channelSize + index] = 0.0;
}
