#include "BloomInterop.h"
#include "../Colors.hlsli"

#define COMMON_ROOT_SIGNATURE "RootFlags(0), " \
    "DescriptorTable(SRV(t0), UAV(u0)), " \
    "RootConstants(num32BitConstants=11, b0), " \
    "StaticSampler(s100, addressU = TEXTURE_ADDRESS_CLAMP, addressV = TEXTURE_ADDRESS_CLAMP, addressW = TEXTURE_ADDRESS_CLAMP, filter = FILTER_MIN_MAG_MIP_LINEAR)"

static const uint ConvolutionBloomDispersionMaxSampleCount = 128;
static const uint DispersionSubsampleCount = 4;

SamplerState linearClampSampler : register(s100);

cbuffer BloomCB : register(b0) {
    ConvolutionBloomApplyDispersionParams bloomParams;
}

Texture2D<float> diffractionPSFTexture : register(t0);
RWTexture2D<float4> outputTexture : register(u0);

float SampleDiffractionPSF(float2 uv) {
    if (any(uv < 0.0) || any(uv > 1.0)) {
        return 0.0;
    }
    return max(diffractionPSFTexture.SampleLevel(linearClampSampler, uv, 0), 0.0);
}

[RootSignature(COMMON_ROOT_SIGNATURE)]
[numthreads(BloomBlockSizeX, BloomBlockSizeY, 1)]
void CSMain(uint3 dispatchThreadId : SV_DispatchThreadID) {
    uint2 pixelCoord = dispatchThreadId.xy;
    if (pixelCoord.x >= bloomParams.outputSize.x || pixelCoord.y >= bloomParams.outputSize.y) {
        return;
    }

    float wavelengthRangeNm = bloomParams.maxWavelengthNm - bloomParams.minWavelengthNm;
    uint sampleCount = min((uint)max(bloomParams.sampleCount + 0.5, 1.0), ConvolutionBloomDispersionMaxSampleCount);

    // 레퍼런스 파장을 기준으로 파장이 더 작으면 더 적게 퍼지고, 더 크면 더 많이 퍼지도록 한다.
    float referenceWavelengthNm = max(bloomParams.referenceWavelengthNm, 0.0001);
    float deltaWavelengthNm = wavelengthRangeNm / float(sampleCount);
    const float dispersionAmount = saturate(bloomParams.dispersionAmount);
    const float scaleStep = dispersionAmount * deltaWavelengthNm / referenceWavelengthNm;

    // Circular shift 로 DC 가 놓인 texel 의 중심을 모든 파장의 스케일 기준으로 사용한다.
    const uint2 dcCoord = bloomParams.outputSize / 2;
    const float2 dcUv = (float2(dcCoord) + 0.5) * bloomParams.outputTexelSize;
    const float2 centeredUv = (float2(pixelCoord) - float2(dcCoord)) * bloomParams.outputTexelSize;

    float3 XYZ = float3(0.0, 0.0, 0.0);
    float3 whiteXYZ = float3(0.0, 0.0, 0.0);

    // 각 파장에 따른 회절 패턴을 radial 스케일해서 XYZ 에 누적한다.
    [loop]
    for (uint sampleIndex = 0; sampleIndex < sampleCount; sampleIndex++) {
        float wavelengthNm = bloomParams.minWavelengthNm + (float(sampleIndex) + 0.5) * deltaWavelengthNm;
        float3 cmf = SampleCIE1931CMF(wavelengthNm) * deltaWavelengthNm; // 모든 파장에 대한 적분식이므로 deltaWavelengthNm 를 곱한다.

        // amount 0 은 분산이 없고, amount 1 은 wavelength/reference 비율을 그대로 사용한다.
        float wavelengthScale = wavelengthNm / referenceWavelengthNm;
        float dispersionScale = lerp(1.0, wavelengthScale, dispersionAmount);

        // 커널 외곽에서 샘플 간격이 벌어지므로 구간 중심의 CMF 를 공유하고 각 하위 구간의 중점에서 PSF 를 읽는다.
        float intensity = 0.0;
        [unroll]
        for (uint subIndex = 0; subIndex < DispersionSubsampleCount; ++subIndex) {
            const float offset = (float(subIndex) + 0.5) / float(DispersionSubsampleCount) - 0.5;
            const float invScale = rcp(dispersionScale + offset * scaleStep);
            const float2 sourceUv = dcUv + centeredUv * invScale;

            // 2D radial scale 로 인해 변하는 면적을 보정해서 파장별 PSF 의 총 에너지를 일정하게 유지한다.
            intensity += SampleDiffractionPSF(sourceUv) * (invScale * invScale);
        }

        XYZ += cmf * (intensity / float(DispersionSubsampleCount));
        whiteXYZ += cmf;
    }

    // 최종적으로 RGB 로 변환
    float3 rgb = XYZToLinearRGB(XYZ);

    // 누적 결과의 색상 치우침이 없도록 white normalization
    float3 whiteRgb = max(XYZToLinearRGB(whiteXYZ), float3(0.0001, 0.0001, 0.0001));
    rgb = max(rgb / whiteRgb * bloomParams.intensityScale, 0.0);

    [branch]
    if (bloomParams.kernelContrastExponent != 1.0) {
        // 커널 전체에 공통인 배율은 FFT 정규화에서 상쇄된다. 회절 DC 를 기준으로 잡고
        // 대비를 높일 때는 분산으로 밝아진 채널이 R16F 범위를 넘지 않도록 여유를 둔다.
        float dc = diffractionPSFTexture.Load(int3(dcCoord, 0));
        float pivot = max(dc, 1.0e-6) * (bloomParams.kernelContrastExponent > 1.0 ? 2.0 : 1.0);

        // RGB 비율을 유지하도록 RMS 대비 곡선의 배율 (RMS / pivot)^(exponent - 1) 을 세 채널에 함께 적용한다.
        float relativeMeanSquare = dot(rgb, rgb) / (3.0 * pivot * pivot);
        rgb *= pow(max(relativeMeanSquare, 1.0e-30), 0.5 * (bloomParams.kernelContrastExponent - 1.0));
    }

    outputTexture[pixelCoord] = float4(rgb, 1.0);
}
