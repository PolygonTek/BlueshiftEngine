#ifndef __AERIAL_PERSPECTIVE_HLSLI__
#define __AERIAL_PERSPECTIVE_HLSLI__

#include "AtmosphereScattering.hlsli"

static const float4 AerialPerspectiveIdentity = float4(0, 0, 0, 1);

// 광선 원점은 카메라가 대기 밖에 있을 때만 대기 진입점으로 옮긴다. 거리는 모두 km 단위이다.
struct AerialPerspectiveRay {
    float r;             // 광선 원점에서 행성 중심까지의 거리.
    float mu;            // 광선 원점의 Up 벡터와 시선 방향의 내적.
    float entryDistance; // 카메라에서 광선 원점까지의 거리.
    float startDistance; // 광선 원점 기준 적분 시작 거리.
    float endDistance;   // 광선 원점 기준 적분 끝 거리. 시작 거리 이하이면 빈 구간이다.
};

// 카메라 기준 AP 시작점부터 슬라이스 경계 또는 표면까지 대기 안에 있는 구간만 남긴다.
AerialPerspectiveRay MakeAerialPerspectiveRay(AerialPerspectiveCommonParams common, float mu, float startDistanceKm, float distanceKm, bool clipToGround) {
    float r = common.viewRadius;
    float entryDistance = 0.0f;
    float endDistance = 0.0f;

    [branch]
    if (r > common.atmosphere.topRadius) {
        const float closestDistance = -r * mu;
        const float minDistanceToCenter = r * sqrt(saturate(1.0f - mu * mu));

        if (AtmosphereMoveToEntry(common.atmosphere.topRadius, minDistanceToCenter, r, mu)) {
            const float halfChord = -r * mu;

            // 대기 경계 근처에서 closestDistance - halfChord 의 상쇄 오차를 줄인다.
            entryDistance = (common.viewRadius - r) * (common.viewRadius + r) / (closestDistance + halfChord);
            endDistance = min(distanceKm - entryDistance, 2.0f * halfChord);
        }
    } else {
        endDistance = min(distanceKm, AtmosphereDistanceToTop(common.atmosphere.topRadius, r, mu));
    }

    // 대기 밖에서 출발한 광선은 진입점까지의 거리를 시작 거리와 끝 거리에서 한 번씩만 뺀다.
    const float startDistance = max(startDistanceKm - entryDistance, 0.0f);

    // 실제 표면으로 향하는 시선은 방향을 유지하고 첫 지표 교차점에서 적분을 끝낸다.
    if (clipToGround && AtmosphereRayIntersectsGround(common.atmosphere.groundRadius, r, mu)) {
        endDistance = min(endDistance, AtmosphereDistanceToGround(common.atmosphere.groundRadius, r, mu));
    }

    const AerialPerspectiveRay ray = { r, mu, entryDistance, startDistance, endDistance };
    return ray;
}

// 카메라 또는 대기 진입점을 원점으로 [startDistance, endDistance] 구간의 산란광과 투과율을 계산한다.
// 호출부에서 빈 구간을 걸러낸 후 양수인 샘플 수를 전달한다.
float4 IntegrateAerialPerspective(Texture2D<float4> transmittanceLUT, Texture2D<float4> multipleScatteringLUT, SamplerState linearClamp, AerialPerspectiveCommonParams common, uint lightMask, float3 viewDir, AerialPerspectiveRay apRay, uint sampleCount) {
    AtmosphereScatteringParams params = (AtmosphereScatteringParams)0;
    params.atmosphere = common.atmosphere;
    params.mieBaseScatteringCoeff = common.mieBaseScatteringCoeff;
    params.transmittanceLUT.sizeRcp = common.transmittanceLutSizeRcp;
    params.msLutSizeRcp = common.msLutSizeRcp;
    params.sampleCount = sampleCount;
    params.sampleCountRcp = rcp(float(sampleCount));

    // 적분에 사용할 시선으로 광원별 위상함수를 한 번씩 계산한다.
    AtmosphereScatteringLight lights[AtmosphereMaxLights];
    [unroll]
    for (uint i = 0; i < AtmosphereMaxLights; ++i) {
        if (lightMask & (1u << i)) {
            const AerialPerspectiveLight light = common.lights[i];
            const float nu = clamp(dot(viewDir, light.direction), -1.0f, 1.0f);

            // 광원 방향으로의 투영 거리도 샘플 위치를 계산하는 광선 원점에 맞춘다.
            const float rMuS = light.rMuS + apRay.entryDistance * nu;
            lights[i] = MakeAtmosphereScatteringLight(rMuS, nu, common.miePhaseG, light.msEnabled != 0);
        }
    }

    float3 luminance = 0.0f;
    float3 transmittance = 1.0f;
    AtmosphereScatteringRay ray = MakeAtmosphereScatteringRay(apRay.r, apRay.mu, apRay.startDistance, apRay.endDistance, params.sampleCountRcp);

    [loop]
    for (uint j = 0; j < params.sampleCount; ++j) {
        const AtmosphereScatteringSegment segment = SampleAtmosphereScatteringSegment(params, ray, j);
        float3 source = 0.0f;

        [unroll]
        for (uint i = 0; i < AtmosphereMaxLights; ++i) {
            [branch]
            if (lightMask & (1u << i)) {
                const float3 response = ComputeAtmosphereScatteringSource(transmittanceLUT, multipleScatteringLUT, linearClamp, params, lights[i], segment.medium, segment.radius, segment.s);
                source += response * common.lights[i].illuminance;
            }
        }
        luminance += transmittance * source * segment.factors.weight;
        transmittance *= segment.factors.transmittance;
    }

    // 지표 반사광은 포함하지 않는다. RGB 투과율은 결과를 반환할 때만 평균한다.
    return float4(min(luminance, HALF_MAX), saturate(dot(transmittance, 1.0f / 3.0f)));
}

#endif
