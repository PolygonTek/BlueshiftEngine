#ifndef __ATMOSPHERE_SCATTERING_HLSLI__
#define __ATMOSPHERE_SCATTERING_HLSLI__

#include "../PhaseFunctions.hlsli"
#include "TransmittanceLUT.hlsli"
#include "MultipleScatteringLUT.hlsli"

struct AtmosphereScatteringLight {
    float rMuS; // 광선 원점에서 r * dot(up, lightDir).
    float nu; // dot(rayDir, lightDir).
    float phaseR;
    float phaseM;
    bool msEnabled;
};

AtmosphereScatteringLight MakeAtmosphereScatteringLight(float rMuS, float nu, float miePhaseG, bool msEnabled) {
    AtmosphereScatteringLight light;
    light.rMuS = rMuS;
    light.nu = nu;
    light.phaseR = RayleighPhase(nu);
    light.phaseM = CornetteShanksPhase(nu, miePhaseG);
    light.msEnabled = msEnabled;
    return light;
}

struct AtmosphereScatteringParams {
    AtmosphereCommonParams atmosphere;
    float3 mieBaseScatteringCoeff;
    TransmittanceLUTParams transmittanceLUT;
    float2 msLutSizeRcp;
    uint sampleCount;
    float sampleCountRcp;
};

// 샘플 위치에서 한 광원의 단위 조도당 산란 광원 항을 구한다.
float3 ComputeAtmosphereScatteringSource(Texture2D<float4> transmittanceLUT, Texture2D<float4> multipleScatteringLUT, SamplerState linearClamp,
    AtmosphereScatteringParams params, AtmosphereScatteringLight light, AtmosphereMedium medium, float sampleRadius, float s) {
    // 샘플 위치에서 광원 방향으로 대기 상단까지의 투과율을 구한다.
    const float sampleLightCosine = clamp((light.rMuS + s * light.nu) / sampleRadius, -1.0f, 1.0f);
    const float3 transmittanceToLight = SampleTransmittanceToTop(transmittanceLUT, linearClamp, params.atmosphere, params.transmittanceLUT, sampleRadius, sampleLightCosine);

    // 입사광의 투과율을 적용한 후 산란을 통해 카메라 방향으로 기여하는 단일 산란 광원 항을 구한다.
    float3 source = transmittanceToLight * (medium.rayleighScattering * light.phaseR + medium.mieScattering * light.phaseM);
    [branch]
    if (light.msEnabled) {
        const float3 multipleScatteringResponse = SampleMultipleScatteringResponse(multipleScatteringLUT, linearClamp, params.atmosphere, params.msLutSizeRcp, sampleRadius, sampleLightCosine);
        source += (medium.rayleighScattering + medium.mieScattering) * multipleScatteringResponse;
    }
    return source;
}

struct AtmosphereScatteringRay {
    float r; // 광선 원점에서 행성 중심까지의 거리
    float mu; // 광선 원점의 Up 벡터와 광선 방향의 내적
    float closestOffset; // 적분 시작점에서 출발한 광선이 행성 중심에 가장 가까울 때의 광선 거리
    float rootStart; // 적분 시작점에서 최저 고도 지점까지의 거리의 제곱근
    float rootStep; // 제곱근 공간에서의 샘플 구간 간격
    float segmentStart; // 현재 적분 구간의 시작 거리
};

// 광선에서 고도가 가장 낮은 지점 양쪽에 구간 경계를 이차 분포로 배치한다.
AtmosphereScatteringRay MakeAtmosphereScatteringRay(float r, float mu, float startDistance, float endDistance, float sampleCountRcp) {
    AtmosphereScatteringRay ray;
    ray.r = r;
    ray.mu = mu;
    ray.closestOffset = clamp(-r * mu, startDistance, endDistance);
    ray.rootStart = sqrt(ray.closestOffset - startDistance);
    ray.rootStep = (ray.rootStart + sqrt(endDistance - ray.closestOffset)) * sampleCountRcp;
    ray.segmentStart = startDistance;
    return ray;
}

struct AtmosphereScatteringSegment {
    float s; // 광선 원점에서 샘플 위치까지의 거리
    float radius; // 샘플 위치에서 행성 중심까지의 거리
    AtmosphereMedium medium; // 샘플 위치의 산란 계수와 소멸 계수
    AtmosphereSegmentFactors factors; // 해당 구간의 투과율과 적분 가중치
};

// 광선 적분 구간 하나에 대해 대기 매질의 특성과 구간 투과율, 적분 가중치를 계산한다.
AtmosphereScatteringSegment SampleAtmosphereScatteringSegment(AtmosphereScatteringParams params, inout AtmosphereScatteringRay ray, uint i) {
    // 최저 고도 부근을 촘촘하게 샘플링하기 위해 closestOffset 을 원점 (x = 0) 으로 두고 제곱근 공간에서 구간을 균등하게 나눈다.
    const float x = float(i + 1) * ray.rootStep - ray.rootStart;
    const float segmentEnd = ray.closestOffset + x * abs(x);
    const float stepLength = segmentEnd - ray.segmentStart;

    AtmosphereScatteringSegment segment;
    segment.s = ray.segmentStart + 0.3f * stepLength;
    ray.segmentStart = segmentEnd;
    const float h = AtmosphereAltitudeAlongRay(params.atmosphere.groundRadius, ray.r, ray.mu, segment.s);

    // 샘플 위치의 Rayleigh, Mie 산란 계수와 Rayleigh, Mie, Ozone 을 합산한 소멸 계수를 구한다.
    segment.medium = AtmosphereSampleMedium(params.atmosphere, params.mieBaseScatteringCoeff, h);

    // 현재 구간 전체의 투과율 (transmittance) 와 구간 길이 * 각 위치에서 구간 시작점까지의 평균 투과율 (weight) 를 구한다.
    segment.factors = AtmosphereComputeSegmentFactors(segment.medium.extinction, stepLength);
    segment.radius = min(params.atmosphere.groundRadius + h, params.atmosphere.topRadius);
    return segment;
}

struct AtmosphereScatteringResult {
    float3 response; // 대표 파장별 단일/다중 산란광의 단위 조도당 응답 (L / E_light).
    float3 transmittance; // 적분한 구간 전체의 대표 파장별 투과율.
};

// 관측점 또는 대기 진입점에서 거리 D (km) 까지 한 광원에 대한 산란광과 RGB 투과율을 적분한다.
// 호출부에서 D 를 첫 지표면/대기 상단 경계 이내로 제한하고 지표 직접 반사광은 별도로 더해야 한다.
AtmosphereScatteringResult IntegrateAtmosphereScattering(Texture2D<float4> transmittanceLUT, Texture2D<float4> multipleScatteringLUT, SamplerState linearClamp,
    AtmosphereScatteringParams params, AtmosphereScatteringLight light, float r, float mu, float D) {
    AtmosphereScatteringResult result;
    result.response = 0.0f;
    result.transmittance = 1.0f;

    // 각 구간의 단일/다중 산란광에 관측점까지의 투과율을 적용하여 누적한다.
    if (D > 0.0f) {
        AtmosphereScatteringRay ray = MakeAtmosphereScatteringRay(r, mu, 0.0f, D, params.sampleCountRcp);

        [loop]
        for (uint i = 0; i < params.sampleCount; ++i) {
            const AtmosphereScatteringSegment segment = SampleAtmosphereScatteringSegment(params, ray, i);
            const float3 source = ComputeAtmosphereScatteringSource(transmittanceLUT, multipleScatteringLUT, linearClamp, params, light, segment.medium, segment.radius, segment.s);
            result.response += result.transmittance * source * segment.factors.weight;

            // 이미 계산한 구간 투과율을 재사용하여 다음 구간의 시작점까지 누적 투과율을 갱신한다.
            result.transmittance *= segment.factors.transmittance;
        }
    }
    return result;
}

// 지표면에서 반사되어 관측점까지 도달한 직사광의 단위 조도당 응답을 구한다.
float3 ComputeDirectGroundResponse(Texture2D<float4> transmittanceLUT, SamplerState linearClamp, AtmosphereCommonParams atmosphere, TransmittanceLUTParams lut, float3 groundAlbedo, float3 transmittanceToGround, float rMuS, float D, float nu) {
    // rMuS = r * dot(up, lightDir)
    // nu = dot(rayDir, lightDir)
    // 시선 ray 지표 교차점의 법선 N = (r * up + D * rayDir) / groundRadius
    // dot(N, L) = (r * dot(up, lightDir) + D * dot(rayDir, lightDir)) / groundRadius 
    // = (rMuS + D * nu) / groundRadius
    const float groundLightCosine = saturate((rMuS + D * nu) / atmosphere.groundRadius);
    if (groundLightCosine <= 0.0f || !any(groundAlbedo > 0.0f)) {
        return 0.0f;
    }

    const float3 transmittanceToLight = SampleTransmittanceToTop(transmittanceLUT, linearClamp, atmosphere, lut, atmosphere.groundRadius, groundLightCosine);
    return transmittanceToGround * transmittanceToLight * groundLightCosine * groundAlbedo * INV_PI;
}

#endif
