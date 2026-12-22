#include "LuminanceInterop.h"
#include "../Common.hlsli"

#define COMMON_ROOT_SIGNATURE "RootFlags(0), " \
    "DescriptorTable(UAV(u0)), " \
    "RootConstants(num32BitConstants=9, b1)"

cbuffer LuminancePass2CB : register(b1) {
    LuminancePass2Params luminancePass2Params;
}

RWByteAddressBuffer luminanceHistogram : register(u0);

// local histogram bin table
groupshared uint histogram[LuminanceHistogramBinCount];

[RootSignature(COMMON_ROOT_SIGNATURE)]
[numthreads(LuminanceBlockSize, LuminanceBlockSize, 1)]
void CSMain(uint binIndex : SV_GroupIndex) {
    // binIndex 가 곧 양자화된 histogram 값이니까 개수를 곱해서 histogram 의 bin 별 누적값을 구한다.
    float countForThisBin = (float)luminanceHistogram.Load(LuminanceBufferOffset::Histogram + binIndex * 4);
    histogram[binIndex] = countForThisBin * (float)binIndex;

    GroupMemoryBarrierWithGroupSync();

    // histogram 을 reduce 해서 histogram[0] 에 모든 합을 계산한다.
    [unroll]
    for (uint histogramSampleIndex = (LuminanceHistogramBinCount >> 1); histogramSampleIndex > 0; histogramSampleIndex >>= 1) {
        if (binIndex < histogramSampleIndex) {
            histogram[binIndex] += histogram[binIndex + histogramSampleIndex];
        }

        GroupMemoryBarrierWithGroupSync();
    }

    if (binIndex == 0) {
        // histogram[0] 를 제외한 luminance 의 log 평균값을 구한다.
        float weightedLogAverage = (histogram[0].x / max(luminancePass2Params.luminancePixelCount - countForThisBin, 1.0)) - 1.0;

        // luminance 평균값으로 변환한다.
        float weightedAverageLuminance = exp2(((weightedLogAverage / (LuminanceHistogramBinCount - 2)) * luminancePass2Params.luminanceLogRange) + luminancePass2Params.luminanceLogMin);
        
        // 이전 프레임의 luminance 값과 현재의 평균값을 exp smoothing 으로 보간한다.
        // luminance buffer 가 초기화된 첫 프레임에는 현재 평균값을 바로 사용하여 과도한 노출을 방지한다.
        float luminanceLastFrame = luminanceHistogram.Load<float>(LuminanceBufferOffset::Luminance);
        float adaptationFrameTime = max(luminancePass2Params.frameTime, 0.0);
        float adaptedLuminance = weightedAverageLuminance;
        if (luminanceLastFrame > 0.0) {
            adaptedLuminance = luminanceLastFrame + (weightedAverageLuminance - luminanceLastFrame) * (1 - exp(-adaptationFrameTime * luminancePass2Params.luminanceAdaptationRate));
        }

        // 보간된 luminance 값 저장 (다음 프레임에 사용)
        luminanceHistogram.Store<float>(LuminanceBufferOffset::Luminance, adaptedLuminance);

        // 자동 노출만 설정 범위로 제한한다. middleGray 가 0 이면 노출도 0 으로 유지한다.
        float autoExposure = luminancePass2Params.middleGray / max(adaptedLuminance, 0.0001);
        float clampedAutoExposure = autoExposure > 0.0 ? clamp(autoExposure, luminancePass2Params.minExposure, luminancePass2Params.maxExposure) : 0.0;

        // EV 단위의 사용자 노출 보정은 자동 노출 제한 이후에 적용하여 저장한다.
        float finalExposure = clampedAutoExposure * exp2(luminancePass2Params.exposureCompensation);
        luminanceHistogram.Store<float>(LuminanceBufferOffset::Exposure, finalExposure);
    }

    // clear histogram for next frame
    luminanceHistogram.Store(LuminanceBufferOffset::Histogram + binIndex * 4, 0);
}
