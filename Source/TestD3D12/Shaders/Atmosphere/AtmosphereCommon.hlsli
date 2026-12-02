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

#ifndef __ATMOSPHERE_COMMON_HLSLI__
#define __ATMOSPHERE_COMMON_HLSLI__

#include "AtmosphereInterop.h"

// r 지점에서 행성 바깥쪽 수직 방향과 지표면 방향 사이 각도의 코사인.
float AtmosphereHorizonCosine(AtmosphereParams atmosphere, float r) {
    const float groundDelta = (r - atmosphere.groundRadius) * (r + atmosphere.groundRadius);
    return -sqrt(max(groundDelta, 0.0f)) / r;
}

// r 지점에서 mu 가 나타내는 방향이 행성 지표면과 교차하는지 여부.
bool AtmosphereRayIntersectsGround(AtmosphereParams atmosphere, float r, float mu) {
    return mu < 0.0f && mu <= AtmosphereHorizonCosine(atmosphere, r);
}

// r 지점에서 mu 가 나타내는 방향으로 행성 대기권 바깥쪽까지의 거리.
float AtmosphereDistanceToTop(AtmosphereParams atmosphere, float r, float mu) {
    const float b = r * mu;
    const float topDelta = max((atmosphere.topRadius - r) * (atmosphere.topRadius + r), 0.0f);
    const float root = sqrt(b * b + topDelta);

    // Rationalize the outward root to avoid cancellation near the top boundary.
    if (b >= 0.0f) {
        const float denominator = root + b;
        return denominator > 0.0f ? topDelta / denominator : 0.0f;
    }
    return root - b;
}

// r 지점에서 mu 가 나타내는 방향 (지표면 방향이라고 가정) 으로 지표면에 도달하는 가까운 교차점까지의 거리.
// mu 가 지표면 방향이 아닌 경우 잘못된 결과를 반환한다.
float AtmosphereDistanceToGround(AtmosphereParams atmosphere, float r, float mu) {
    const float groundDelta = max((r - atmosphere.groundRadius) * (r + atmosphere.groundRadius), 0.0f);
    const float b = r * mu;
    const float root = sqrt(max(b * b - groundDelta, 0.0f));
    const float denominator = -b + root;
    return denominator > 0.0f ? groundDelta / denominator : 0.0f;
}

// r 지점에서 mu 가 나타내는 방향으로 distance 거리에서의 높이를 계산한다.
float AtmosphereAltitudeAlongRay(AtmosphereParams atmosphere, float r, float mu, float distance) {
    const float groundRadius = atmosphere.groundRadius;
    const float groundDelta = (r - groundRadius) * (r + groundRadius);
    const float sampleDelta = max(mad(distance, 2.0f * r * mu + distance, groundDelta), 0.0f);

    // Rationalized length(x) - groundRadius preserves low altitudes at planetary scales.
    return sampleDelta / (sqrt(groundRadius * groundRadius + sampleDelta) + groundRadius);
}

#endif
