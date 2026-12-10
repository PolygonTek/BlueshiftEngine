#ifndef __BLOOM_COMMON_HLSLI__
#define __BLOOM_COMMON_HLSLI__

#include "../Colors.hlsli"

// RGB 중 가장 큰 값으로 블룸에 기여할 밝기 (contribution) 를 구하고, RGB 를 같은 비율로 줄여 색상을 유지한다.
float3 ExtractBloomColor(float3 color, float threshold, float softThreshold) {
    if (threshold <= float(0.0)) {
        return color;
    }

    float maxRGB = max(color.r, max(color.g, color.b));
    float contribution = max(maxRGB - threshold, float(0.0));
    if (softThreshold > float(0.0)) {
        float soft = clamp(maxRGB - threshold + softThreshold, float(0.0), float(2.0) * softThreshold);
        contribution = max(contribution, soft * soft / max(float(4.0) * softThreshold, float(0.0001)));
    }

    return color * (contribution / max(maxRGB, float(0.0001)));
}

#endif // __BLOOM_COMMON_HLSLI__
