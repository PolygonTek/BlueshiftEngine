#include "BloomInterop.h"
#include "BloomCommon.hlsli"

#define COMMON_ROOT_SIGNATURE "RootFlags(0), " \
    "DescriptorTable(SRV(t0), UAV(u0)), " \
    "RootConstants(num32BitConstants=6, b0)"

cbuffer BloomCB : register(b0) {
    ConvolutionBloomPrefilterParams bloomParams;
}

Texture2D<float4> inputTexture : register(t0);
RWTexture2D<float4> outputTexture : register(u0);

// 작은 광원이 주변과 섞여 threshold 아래로 떨어지기 전에 원본 texel 별로 빛을 추출한다.
float3 ExtractTexel(float3 color) {
    return ExtractBloomColor(max(color, 0.0), bloomParams.threshold, bloomParams.softThreshold);
}

float3 PrefilterBox2x2(uint2 src) {
    const float3 c00 = inputTexture.Load(int3(src, 0)).rgb;
    const float3 c10 = inputTexture.Load(int3(src, 0), int2(1, 0)).rgb;
    const float3 c01 = inputTexture.Load(int3(src, 0), int2(0, 1)).rgb;
    const float3 c11 = inputTexture.Load(int3(src, 0), int2(1, 1)).rgb;

    const float3 top = ExtractTexel(c00) + ExtractTexel(c10);
    const float3 bottom = ExtractTexel(c01) + ExtractTexel(c11);
    return (top + bottom) * 0.25;
}

float3 BoxWeights(uint coord, uint inputSize, uint outputSize) {
    if (inputSize == 1) {
        return float3(1.0, 0.0, 0.0);
    }
    if (inputSize == 2 * outputSize) {
        return float3(0.5, 0.5, 0.0);
    }

    // 입력이 2N+1 이면 출력 i 가 덮는 구간은 [2i + i/N, 2i + 2 + (i+1)/N] 이다.
    // 세 texel 과 겹치는 길이를 구간의 폭으로 나눠 마지막 행과 열까지 반영한다.
    return float3(outputSize - coord, outputSize, coord + 1) / float(inputSize);
}

[RootSignature(COMMON_ROOT_SIGNATURE)]
[numthreads(BloomBlockSizeX, BloomBlockSizeY, 1)]
void CSMain(uint3 dispatchThreadId : SV_DispatchThreadID) {
    const uint2 pixelCoord = dispatchThreadId.xy;
    if (any(pixelCoord >= bloomParams.outputSize)) {
        return;
    }

    const uint2 src = pixelCoord * 2;
    float3 color;
    // 각 축에서 출력 texel 하나가 걸치는 원본 texel 수는 1, 2 또는 3 이다.
    const uint2 tapCount = bloomParams.inputSize - (bloomParams.outputSize - 1) * 2;
    if (all(tapCount == 2)) {
        color = PrefilterBox2x2(src);
    } else {
        const float3 wx = BoxWeights(pixelCoord.x, bloomParams.inputSize.x, bloomParams.outputSize.x);
        const float3 wy = BoxWeights(pixelCoord.y, bloomParams.inputSize.y, bloomParams.outputSize.y);

        // 가중치 합의 반올림 오차가 R11G11B10_FLOAT 에 저장될 때마다 누적되지 않도록
        // 기준 texel 과의 차이만 더한다. 균일한 영역은 여러 mip 을 거쳐도 값이 유지된다.
        const uint2 centerOffset = min(tapCount - 1, 1u);
        const float3 center = ExtractTexel(inputTexture.Load(int3(src + centerOffset, 0)).rgb);
        color = center;

        [unroll(3)]
        for (uint y = 0; y < tapCount.y; ++y) {
            [unroll(3)]
            for (uint x = 0; x < tapCount.x; ++x) {
                if (all(uint2(x, y) == centerOffset)) {
                    continue;
                }
                const float3 texel = inputTexture.Load(int3(src + uint2(x, y), 0)).rgb;
                color += (ExtractTexel(texel) - center) * (wx[x] * wy[y]);
            }
        }
    }

    outputTexture[pixelCoord] = float4(color, 1.0);
}
