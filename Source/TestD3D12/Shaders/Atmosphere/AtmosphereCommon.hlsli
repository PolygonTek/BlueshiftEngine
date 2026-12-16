#ifndef __ATMOSPHERE_COMMON_HLSLI__
#define __ATMOSPHERE_COMMON_HLSLI__

#include "AtmosphereInterop.h"

// 지표면 기준 높이에서의 오존의 상대 밀도.
float AtmosphereOzoneDensity(AtmosphereCommonParams atmosphere, float height) {
    return saturate(1.0f - abs(height - atmosphere.ozoneLayerCenterHeight) * atmosphere.ozoneLayerHalfWidthRcp);
}

// 특정 고도에서의 대표 파장별 매질 계수 (단위: 1/km).
struct AtmosphereMedium {
    float3 rayleighScattering;
    float3 mieScattering;
    float3 extinction;
};

// height 높이에서의 산란 계수 (Rayleigh, Mie) 와 소멸 계수 (Rayleigh + Mie + Ozone) 를 구한다.
AtmosphereMedium AtmosphereSampleMedium(AtmosphereCommonParams atmosphere, float3 mieBaseScatteringCoeff, float height) {
    const float2 density = exp(-height * float2(atmosphere.rayleighScaleHeightRcp, atmosphere.mieScaleHeightRcp));
    const float ozoneDensity = AtmosphereOzoneDensity(atmosphere, height);

    AtmosphereMedium medium;
    medium.rayleighScattering = atmosphere.rayleighBaseExtinctionCoeff * density.x;
    medium.mieScattering = mieBaseScatteringCoeff * density.y;
    medium.extinction = medium.rayleighScattering + atmosphere.mieBaseExtinctionCoeff * density.y + atmosphere.ozoneBaseAbsorptionCoeff * ozoneDensity;
    return medium;
}

struct AtmosphereSegmentFactors {
    float3 transmittance;       // 구간 전체의 투과율.
    float3 weight;              // 구간내의 평균 투과율 * 구간 길이.
};

// 구간 (segment) 에 대한 투과율과 구간내의 평균 투과율 * 구간 길이를 계산한다.
AtmosphereSegmentFactors AtmosphereComputeSegmentFactors(float3 extinction, float stepLength) {
    const float3 tau = extinction * stepLength;
    AtmosphereSegmentFactors segment;
    segment.transmittance = exp(-tau);

    // 작은 tau 에서는 (1 - exp(-tau)) / tau 를 테일러 전개하여 상쇄 오차를 줄인다.
    // 사용하지 않는 전개식도 큰 tau 에서 overflow 하지 않도록 입력을 제한한다.
    const float smallTauThreshold = 1.0e-3f;
    const bool3 smallTau = tau < smallTauThreshold;
    const float3 taylorTau = min(tau, smallTauThreshold);
    const float3 taylorWeight = stepLength * (1.0f - taylorTau * (0.5f - taylorTau * (1.0f / 6.0f)));

    // 파장별로 분모를 보호하여 진공/길이 0 인 구간에서도 0/0 을 계산하지 않는다.
    // 나머지 성분은 이미 계산한 투과율을 재사용하여 (1 - T) / extinction 을 구한다.
    const float3 safeExtinction = float3(smallTau.x ? 1.0f : extinction.x, smallTau.y ? 1.0f : extinction.y, smallTau.z ? 1.0f : extinction.z);
    const float3 analyticWeight = (1.0f - segment.transmittance) / safeExtinction;
    segment.weight = float3(smallTau.x ? taylorWeight.x : analyticWeight.x, smallTau.y ? taylorWeight.y : analyticWeight.y, smallTau.z ? taylorWeight.z : analyticWeight.z);
    return segment;
}

// r 지점에서 행성 바깥쪽 수직 방향과 지표면 방향 사이 각도의 코사인.
float AtmosphereHorizonCosine(AtmosphereCommonParams atmosphere, float r) {
    const float groundDelta = (r - atmosphere.groundRadius) * (r + atmosphere.groundRadius);
    return -sqrt(max(groundDelta, 0.0f)) / r;
}

// r 지점에서 mu 가 나타내는 방향이 행성 지표면과 교차하는지 여부.
bool AtmosphereRayIntersectsGround(AtmosphereCommonParams atmosphere, float r, float mu) {
    return mu < 0.0f && mu <= AtmosphereHorizonCosine(atmosphere, r);
}

// 대기 밖에서 출발한 광선이 대기와 교차하는지 검사하고, 교차한다면 r 과 mu 를 대기 진입점 기준으로 변환한다.
// minDistanceToCenter 는 행성 중심과 광선의 최소 거리이다.
bool AtmosphereMoveToEntry(float topRadius, float minDistanceToCenter, inout float r, inout float mu) {
    if (mu >= 0.0f || minDistanceToCenter >= topRadius) {
        return false;
    }
    r = topRadius;
    mu = -sqrt((topRadius - minDistanceToCenter) * (topRadius + minDistanceToCenter)) / topRadius;
    return true;
}

// r 지점에서 mu 가 나타내는 방향 (지표면 방향이라고 가정) 으로 지표면에 도달하는 가까운 교차점까지의 거리.
// mu 가 지표면 방향이 아닌 경우 잘못된 결과를 반환한다.
float AtmosphereDistanceToGround(AtmosphereCommonParams atmosphere, float r, float mu) {
    const float groundDelta = max((r - atmosphere.groundRadius) * (r + atmosphere.groundRadius), 0.0f);
    const float b = r * mu;
    const float root = sqrt(max(b * b - groundDelta, 0.0f));
    const float denominator = -b + root;
    return denominator > 0.0f ? groundDelta / denominator : 0.0f;
}

// r 지점에서 mu 가 나타내는 방향으로 행성 대기권 바깥쪽까지의 거리.
float AtmosphereDistanceToTop(AtmosphereCommonParams atmosphere, float r, float mu) {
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

// r 지점에서 mu 가 나타내는 방향으로 distance 거리에서의 높이를 계산한다.
float AtmosphereAltitudeAlongRay(AtmosphereCommonParams atmosphere, float r, float mu, float distance) {
    const float groundRadius = atmosphere.groundRadius;
    const float groundDelta = (r - groundRadius) * (r + groundRadius);
    const float sampleDelta = max(mad(distance, 2.0f * r * mu + distance, groundDelta), 0.0f);

    // |x| - R_g 를 (|x|^2 - R_g^2) / (|x| + R_g) 로 유리화한다.
    return sampleDelta / (sqrt(groundRadius * groundRadius + sampleDelta) + groundRadius);
}

#endif
