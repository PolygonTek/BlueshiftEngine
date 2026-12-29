#include "BloomInterop.h"

#define COMMON_ROOT_SIGNATURE "RootFlags(0), " \
    "DescriptorTable(SRV(t0), UAV(u0)), " \
    "RootConstants(num32BitConstants=13, b0), " \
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

    // 화면상 반경을 유지하도록 축별 축소율을 반영한 UV step 으로 역회전한다.
    // 중심 UV 를 마지막에 더해 회전각과 관계없이 FFT 원점에서 커널의 중심 texel 을 읽는다.
    float2 centeredCoord = float2(shiftedCoord) - float2(bloomParams.outputSize / 2);
    float2 uv = centeredCoord.x * bloomParams.kernelUvStepX + centeredCoord.y * bloomParams.kernelUvStepY + bloomParams.kernelCenterUv;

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
        // Glow 는 CalcRadialGlowPadding 과 동일하게 각 축의 0.5, 1.5, ... 위치에서 평가한다.
        float2 glowCoord = centeredCoord + 0.5;
        float r2 = dot(glowCoord, glowCoord) * bloomParams.radialGlowInvSigmaSq;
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
