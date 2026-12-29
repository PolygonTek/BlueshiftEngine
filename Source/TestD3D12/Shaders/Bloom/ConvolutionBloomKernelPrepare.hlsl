#include "BloomInterop.h"

#define COMMON_ROOT_SIGNATURE "RootFlags(0), " \
    "DescriptorTable(SRV(t0), UAV(u0)), " \
    "RootConstants(num32BitConstants=11, b0), " \
    "StaticSampler(s100, addressU = TEXTURE_ADDRESS_CLAMP, addressV = TEXTURE_ADDRESS_CLAMP, addressW = TEXTURE_ADDRESS_CLAMP, filter = FILTER_MIN_MAG_MIP_LINEAR)"

SamplerState linearClampSampler : register(s100);

cbuffer BloomCB : register(b0) {
    ConvolutionBloomKernelPrepareParams bloomParams;
}

// 커널 소스 이미지
Texture2D<float4> kernelSourceTexture : register(t0);

// 커널 스펙트럼 버퍼
RWStructuredBuffer<float2> kernelSpectrumBuffer : register(u0);

[RootSignature(COMMON_ROOT_SIGNATURE)]
[numthreads(BloomBlockSizeX, BloomBlockSizeY, 1)]
void CSMain(uint3 dispatchThreadId : SV_DispatchThreadID) {
    uint2 outputCoord = dispatchThreadId.xy;
    if (outputCoord.x >= bloomParams.outputSize.x || outputCoord.y >= bloomParams.outputSize.y) {
        return;
    }

    uint outputPixelCount = bloomParams.outputSize.x * bloomParams.outputSize.y;
    uint outputIndex = outputCoord.y * bloomParams.outputSize.x + outputCoord.x;

    // 출력 버퍼 시작이 커널 center 가 되도록 circular shift 된 좌표
    uint2 shiftedCoord = (outputCoord + bloomParams.outputSize / 2) % bloomParams.outputSize;

    // 축별 content 축소율을 보정한 뒤 커널 중심 기준으로 역회전해 resolve 후의 화면상 반경을 유지한다.
    float2 centeredCoord = float2(shiftedCoord) + 0.5 - float2(bloomParams.outputSize) * 0.5;
    float2 uv = centeredCoord.x * bloomParams.kernelUvStepX + centeredCoord.y * bloomParams.kernelUvStepY + 0.5;

    // 역회전된 좌표가 원본 커널 안에 있을 때만 샘플링하고 나머지는 0 으로 채운다.
    float3 color = float3(0.0, 0.0, 0.0);
    [branch]
    if (all(uv >= 0.0) && all(uv < bloomParams.kernelUvLimit)) {
        color = max(kernelSourceTexture.SampleLevel(linearClampSampler, uv, bloomParams.kernelMipLevel).rgb, float3(0.0, 0.0, 0.0));
    }

    // 회전과 커널 UV 경계에 영향을 받지 않도록 FFT texel 좌표에서 원형 Glow 를 계산한다.
    float glow = 0.0;
    [branch]
    if (bloomParams.radialGlowInvSigmaSq > 0.0) {
        float r2 = dot(centeredCoord, centeredCoord) * bloomParams.radialGlowInvSigmaSq;
        [branch]
        if (r2 < 16.0) {
            // 4 sigma 에서 자른다. 안쪽 Gaussian 은 sigma 가 절반이므로 같은 에너지를 갖도록 높이를 4배로 한다.
            float q = exp(-0.5 * r2);
            float q2 = q * q;
            glow = (4.0 * q2 * q2 + q) * bloomParams.radialGlowAmplitude;
        }
    }

    // Dual-real FFT 의 두 입력을 (R, G), (B, Glow) 로 패킹한다.
    kernelSpectrumBuffer[outputIndex] = color.rg;
    kernelSpectrumBuffer[outputPixelCount + outputIndex] = float2(color.b, glow);
}
