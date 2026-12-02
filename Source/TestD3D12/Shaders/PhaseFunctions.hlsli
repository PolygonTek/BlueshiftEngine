// Copyright(c) 2017 POLYGONTEK
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
// http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.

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

// Cornette-Shanks 위상함수. g = 0 이면 Rayleigh 와 같은 형태가 된다.
float CornetteShanksPhase(float cosTheta, float g) {
    const float absG = abs(g);
    const float oneMinusG = 1.0f - absG;

    // 1 + g^2 - 2*g*cosTheta 의 동치식. |g| 와 |cosTheta| 가 1 에 가까울 때의 상쇄를 줄인다.
    const float peakDistance = g >= 0.0f ? 1.0f - cosTheta : 1.0f + cosTheta;
    const float denominator = oneMinusG * oneMinusG + 2.0f * absG * peakDistance;
    const float normalization = (3.0f / (8.0f * PI)) * oneMinusG * (1.0f + absG) / (2.0f + g * g);
    return normalization * (1.0f + cosTheta * cosTheta) / (denominator * sqrt(denominator));
}

#endif // __PHASE_FUNCTIONS_HLSLI__
