#ifndef __ATMOSPHERE_SCATTERING_HLSLI__
#define __ATMOSPHERE_SCATTERING_HLSLI__

#include "../PhaseFunctions.hlsli"
#include "TransmittanceLUT.hlsli"
#include "MultipleScatteringLUT.hlsli"

struct AtmosphereScatteringLight {
    float rMuS; // 적분 시작점에서 r * dot(up, lightDir).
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

struct AtmosphereScatteringResult {
    float3 response; // 대표 파장별 단일/다중 산란광의 단위 조도당 응답 (L / E_light).
    float3 transmittance; // 적분한 구간 전체의 대표 파장별 투과율.
};

// 관측점 또는 대기 진입점에서 거리 D (km) 까지 한 광원에 대한 산란광과 RGB 투과율을 적분한다.
// 호출부에서 D 를 첫 지표면/대기 상단 경계 이내로 제한하고 지표 직접 반사광은 별도로 더해야 한다.
AtmosphereScatteringResult IntegrateAtmosphereScattering(Texture2D<float4> transmittanceLUT, Texture2D<float4> multipleScatteringLUT, SamplerState linearClamp,
    AtmosphereScatteringParams params, AtmosphereScatteringLight light, float r, float mu, float D) {
    const AtmosphereCommonParams atmosphere = params.atmosphere;
    AtmosphereScatteringResult result;
    result.response = 0.0f;
    result.transmittance = 1.0f;

    // 각 구간의 단일/다중 산란광에 관측점까지의 투과율을 적용하여 누적한다.
    if (D > 0.0f) {
        // 광선에서 고도가 가장 낮은 지점 양쪽에 구간 경계를 이차 분포로 배치한다.
        const float closestOffset = clamp(-r * mu, 0.0f, D); // [0, D] 중에 가장 가까운 지점의 광선 거리
        const float rootStart = sqrt(closestOffset);
        const float rootStep = (rootStart + sqrt(D - closestOffset)) * params.sampleCountRcp;
        float segmentStart = 0.0f;

        // 각 구간의 시작점에서 30% 지점에 있는 매질과 광원 방향의 투과율을 평가하고, 구간 내부의 지수 감쇠는 해석적으로 적분한다.
        [loop]
        for (uint i = 0; i < params.sampleCount; ++i) {
            const float x = float(i + 1) * rootStep - rootStart;
            const float segmentEnd = closestOffset + x * abs(x);
            const float stepLength = segmentEnd - segmentStart;
            const float s = segmentStart + 0.3f * stepLength;
            segmentStart = segmentEnd;
            const float h = AtmosphereAltitudeAlongRay(atmosphere, r, mu, s);

            // 샘플 위치의 Rayleigh, Mie 산란 계수와 Rayleigh, Mie, Ozone 을 합산한 소멸 계수를 구한다.
            const AtmosphereMedium medium = AtmosphereSampleMedium(atmosphere, params.mieBaseScatteringCoeff, h);

            // 현재 구간 전체의 투과율 (transmittance) 와 구간 길이 * 각 위치에서 구간 시작점까지의 평균 투과율 (weight) 를 구한다.
            const AtmosphereSegmentFactors segment = AtmosphereComputeSegmentFactors(medium.extinction, stepLength);

            const float sampleRadius = min(atmosphere.groundRadius + h, atmosphere.topRadius);
            const float3 source = ComputeAtmosphereScatteringSource(transmittanceLUT, multipleScatteringLUT, linearClamp, params, light, medium, sampleRadius, s);
            result.response += result.transmittance * source * segment.weight;

            // 이미 계산한 구간 투과율을 재사용하여 다음 구간의 시작점까지 누적 투과율을 갱신한다.
            result.transmittance *= segment.transmittance;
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
