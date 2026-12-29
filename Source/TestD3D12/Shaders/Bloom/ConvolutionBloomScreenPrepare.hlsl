#include "BloomInterop.h"
#include "../Common.hlsli"

#define COMMON_ROOT_SIGNATURE "RootFlags(0), " \
    "DescriptorTable(SRV(t0), UAV(u0)), " \
    "RootConstants(num32BitConstants=11, b0), " \
    "StaticSampler(s100, addressU = TEXTURE_ADDRESS_CLAMP, addressV = TEXTURE_ADDRESS_CLAMP, addressW = TEXTURE_ADDRESS_CLAMP, filter = FILTER_MIN_MAG_LINEAR_MIP_POINT)"

SamplerState linearClampSampler : register(s100);

cbuffer BloomCB : register(b0) {
    ConvolutionBloomScreenPrepareParams bloomParams;
}

Texture2D<float4> screenTexture : register(t0);
RWStructuredBuffer<float2> fftScreenBuffer : register(u0);

float3 SampleScreenArea(float2 srcMin, float2 srcMax) {
    // 선택한 mip 에서 각 축은 최대 4 texel 에 걸친다. 인접한 두 texel 의 겹친 길이를 합쳐
    // 가중치로 쓰고, 그 중 뒤쪽 texel 의 비율을 bilinear 보간 위치로 사용한다.
    const float2 base = floor(srcMin);
    const float2 end = srcMax - base;
    const float2 weight0 = min(end, 2.0) - (srcMin - base);
    const float2 weight1 = max(end - 2.0, 0.0);
    const float2 offset0 = saturate(end - 1.0) / weight0;
    // 두 번째 쌍이 한 texel 이하에만 걸치면 보간량은 0 이다. 빈 쌍도 0 으로 나누지 않는다.
    const float2 offset1 = max(weight1 - 1.0, 0.0) / max(weight1, 1.0);
    const float2 uv0 = (base + 0.5 + offset0) * bloomParams.inputTexelSize;
    const float2 uv1 = (base + 2.5 + offset1) * bloomParams.inputTexelSize;

    const float3 c00 = screenTexture.SampleLevel(linearClampSampler, uv0, 0).rgb;
    const float3 c10 = screenTexture.SampleLevel(linearClampSampler, float2(uv1.x, uv0.y), 0).rgb;
    const float3 c01 = screenTexture.SampleLevel(linearClampSampler, float2(uv0.x, uv1.y), 0).rgb;
    const float3 c11 = screenTexture.SampleLevel(linearClampSampler, uv1, 0).rgb;
    const float3 top = c00 * weight0.x + c10 * weight1.x;
    const float3 bottom = c01 * weight0.x + c11 * weight1.x;

    // content 밖은 검은색이므로 경계에서도 잘라내기 전의 전체 면적으로 나눈다.
    return (top * weight0.y + bottom * weight1.y) * bloomParams.invSampleArea;
}

[RootSignature(COMMON_ROOT_SIGNATURE)]
[numthreads(BloomBlockSizeX, BloomBlockSizeY, 1)]
void CSMain(uint3 dispatchThreadId : SV_DispatchThreadID) {
    uint2 pixelCoord = dispatchThreadId.xy;
    if (pixelCoord.x >= bloomParams.outputSize.x || pixelCoord.y >= bloomParams.outputSize.y) {
        return;
    }

    uint outputIndex = pixelCoord.y * bloomParams.outputSize.x + pixelCoord.x;
    uint outputPixelCount = bloomParams.outputSize.x * bloomParams.outputSize.y;

    // 출력 texel 의 양 끝을 입력 texel 경계 좌표로 옮겨 content 와 겹치는 구간만 남긴다.
    const float2 srcMin = max((float2(pixelCoord) - bloomParams.contentOffset) * bloomParams.inputTexelsPerOutputTexel, 0.0);
    const float2 srcMax = min((float2(pixelCoord) + 1.0 - bloomParams.contentOffset) * bloomParams.inputTexelsPerOutputTexel, bloomParams.inputSize);
    if (any(srcMax <= srcMin)) {
        fftScreenBuffer[outputIndex] = float2(0.0, 0.0);
        fftScreenBuffer[outputPixelCount + outputIndex] = float2(0.0, 0.0);
        return;
    }

    // FFT screen buffer 의 앞쪽에는 rg 배열만 담고, 이후에 b0 배열을 담는다. (패킹된 FFTDualReal 셰이더를 사용하기에 유리)
    const float3 outputColor = max(SampleScreenArea(srcMin, srcMax), 0.0);
    fftScreenBuffer[outputIndex] = outputColor.rg;
    fftScreenBuffer[outputPixelCount + outputIndex] = float2(outputColor.b, 0.0);
}
