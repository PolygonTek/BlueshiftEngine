#ifndef __PHASE_FUNCTIONS_HLSLI__
#define __PHASE_FUNCTIONS_HLSLI__

#include "Common.hlsli"

// Rayleigh 위상함수.
float RayleighPhase(float cosTheta) {
    return (3.0f / (16.0f * PI)) * (1.0f + cosTheta * cosTheta);
}

// Henyey-Greenstein 비등방성 위상함수. g = 0 이면 등방성 산란이 된다.
float HenyeyGreensteinPhase(float cosTheta, float g) {
    const float g2 = g * g;
    const float denom = 1.0f + g2 - 2.0f * g * clamp(cosTheta, -1.0f, 1.0f);
    return (1.0f - g2) / (4.0f * PI * denom * sqrt(denom));
}

// Cornette-Shanks 비등방성 위상함수. g = 0 이면 Rayleigh 와 같은 형태가 된다.
float CornetteShanksPhase(float cosTheta, float g) {
    const float absG = abs(g);
    const float oneMinusG = 1.0f - absG;

    // 1 + g^2 - 2*g*cosTheta 의 동치식. |g| 와 |cosTheta| 가 1 에 가까울 때의 상쇄를 줄인다.
    const float peakDistance = g >= 0.0f ? 1.0f - cosTheta : 1.0f + cosTheta;
    const float denominator = oneMinusG * oneMinusG + 2.0f * absG * peakDistance;
    const float normalization = (3.0f / (8.0f * PI)) * oneMinusG * (1.0f + absG) / (2.0f + g * g);
    return normalization * (1.0f + cosTheta * cosTheta) / (denominator * sqrt(denominator));
}

// Cosine Power 산란 가중치. 정면의 최댓값을 1/(4π) 로 유지하므로 지수가 커질수록 전체 산란량이 줄어든다.
float CosinePowerInscattering(float cosTheta, float exponent) {
    return pow(saturate(cosTheta), exponent) * INV_FOUR_PI;
}

#endif // __PHASE_FUNCTIONS_HLSLI__
