#include "BloomInterop.h"

#define COMMON_ROOT_SIGNATURE "RootFlags(0), " \
    "DescriptorTable(SRV(t0), UAV(u0)), " \
    "RootConstants(num32BitConstants=5, b0), " \
    "StaticSampler(s100, addressU = TEXTURE_ADDRESS_CLAMP, addressV = TEXTURE_ADDRESS_CLAMP, addressW = TEXTURE_ADDRESS_CLAMP, filter = FILTER_MIN_MAG_MIP_LINEAR)"

SamplerState linearClampSampler : register(s100);

cbuffer BloomCB : register(b0) {
    BloomDownsampleParams bloomParams;
}

Texture2D<float4> inputTexture : register(t0);
RWTexture2D<float4> outputTexture : register(u0);

// 중심에서 바깥쪽 순서로 정규화한 9-tab Gaussian weights.
static const float gaussianWeights[5] = {
    0.2270270270, 0.1945945946, 0.1216216216, 0.0540540541, 0.0162162162
};

float3 SampleBloomColor(float2 uv) {
    return inputTexture.SampleLevel(linearClampSampler, uv, 0).rgb;
}

[RootSignature(COMMON_ROOT_SIGNATURE)]
[numthreads(BloomBlockSizeX, BloomBlockSizeY, 1)]
void CSHorizontal(uint3 dispatchThreadId : SV_DispatchThreadID) {
    uint2 pixelCoord = dispatchThreadId.xy;
    if (any(pixelCoord >= bloomParams.outputSize)) {
        return;
    }

    // 입력 텍스처를 출력 텍셀 간격에 맞춰 가로로 9번 읽고, Gaussian 가중합으로 출력 텍셀의 색을 구한다.
    float2 uv = (float2(pixelCoord) + 0.5) * bloomParams.outputTexelSize;
    float2 stepUV = float2(bloomParams.sampleStepUV, 0.0);
    float3 color = SampleBloomColor(uv) * gaussianWeights[0];
    color += (SampleBloomColor(uv - stepUV) + SampleBloomColor(uv + stepUV)) * gaussianWeights[1];
    color += (SampleBloomColor(uv - 2.0 * stepUV) + SampleBloomColor(uv + 2.0 * stepUV)) * gaussianWeights[2];
    color += (SampleBloomColor(uv - 3.0 * stepUV) + SampleBloomColor(uv + 3.0 * stepUV)) * gaussianWeights[3];
    color += (SampleBloomColor(uv - 4.0 * stepUV) + SampleBloomColor(uv + 4.0 * stepUV)) * gaussianWeights[4];

    outputTexture[pixelCoord] = float4(max(color, 0.0), 1.0);
}

[RootSignature(COMMON_ROOT_SIGNATURE)]
[numthreads(BloomBlockSizeX, BloomBlockSizeY, 1)]
void CSVertical(uint3 dispatchThreadId : SV_DispatchThreadID) {
    uint2 pixelCoord = dispatchThreadId.xy;
    if (any(pixelCoord >= bloomParams.outputSize)) {
        return;
    }

    // 같은 해상도에서 인접한 탭을 bilinear 샘플로 묶어 5 번의 샘플링으로 세로 9-tab Gaussian 필터를 적용한다.
    float2 uv = (float2(pixelCoord) + 0.5) * bloomParams.outputTexelSize;
    float2 stepUV = float2(0.0, bloomParams.sampleStepUV);
    static const float innerPairWeight = gaussianWeights[1] + gaussianWeights[2];
    static const float outerPairWeight = gaussianWeights[3] + gaussianWeights[4];
    float3 color = SampleBloomColor(uv) * gaussianWeights[0];
    color += (SampleBloomColor(uv - 1.38461538 * stepUV) + SampleBloomColor(uv + 1.38461538 * stepUV)) * innerPairWeight;
    color += (SampleBloomColor(uv - 3.23076923 * stepUV) + SampleBloomColor(uv + 3.23076923 * stepUV)) * outerPairWeight;

    outputTexture[pixelCoord] = float4(max(color, 0.0), 1.0);
}
