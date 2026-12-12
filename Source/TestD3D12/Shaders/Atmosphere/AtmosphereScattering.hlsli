#ifndef __ATMOSPHERE_SCATTERING_HLSLI__
#define __ATMOSPHERE_SCATTERING_HLSLI__

#include "../PhaseFunctions.hlsli"
#include "TransmittanceLUT.hlsli"
#include "MultipleScatteringLUT.hlsli"

// 대기 내부의 관측점에서 첫 지표면/대기 상단 경계까지 scattering response (L_sky / E_sun) 를 적분한다.
// 시선이 지표면에 도달해도 그 앞의 산란광은 누적한다.
// 각 구간의 중점에서 매질과 태양광 투과율을 평가하고, 구간 내부의 지수 감쇠는 해석적으로 적분한다.
float3 IntegrateAtmosphereScattering(Texture2D<float4> transmittanceLUT, Texture2D<float4> multipleScatteringLUT, SamplerState linearClamp, AtmosphereSkyViewParams params, float mu, float nu, bool hitsGround) {
    const AtmosphereCommonParams atmosphere = params.atmosphere;
    const float r = params.viewRadius;
    const float distance = hitsGround ? AtmosphereDistanceToGround(atmosphere, r, mu) : AtmosphereDistanceToTop(atmosphere, r, mu);
    if (distance <= 0.0f) {
        return 0.0f;
    }

    const float stepLength = distance * params.skyViewLUT.sampleCountRcp;
    const float phaseR = RayleighPhase(nu);
    const float phaseM = CornetteShanksPhase(nu, params.miePhaseG);

    const float rMuS = r * params.sunZenithCosine;

    // 카메라 위치에서 현재 구간의 시작점까지의 누적 투과율
    float3 transmittanceToSegment = 1.0f;

    // 대표 파장별 단일·다중 산란 response (L_sky / E_sun) 누적값
    float3 response = 0.0f;

    [loop]
    for (uint i = 0; i < params.skyViewLUT.sampleCount; ++i) {
        const float s = (float(i) + 0.5f) * stepLength;
        const float h = AtmosphereAltitudeAlongRay(atmosphere, r, mu, s);

        // 샘플 위치의 Rayleigh, Mie 산란 계수와 Rayleigh, Mie, Ozone 을 합산한 소멸 계수를 구한다.
        const AtmosphereMedium medium = AtmosphereSampleMedium(atmosphere, params.mieBaseScatteringCoeff, h);

        // 샘플 위치에서 태양까지의 투과율을 구한다.
        const float sampleRadius = min(atmosphere.groundRadius + h, atmosphere.topRadius);
        const float sampleSunCosine = clamp((rMuS + s * nu) / sampleRadius, -1.0f, 1.0f);
        const float3 transmittanceToSun = SampleTransmittanceToTop(transmittanceLUT, linearClamp, atmosphere, params.transmittanceLUT, sampleRadius, sampleSunCosine);

        // 현재 구간 전체의 투과율 (transmittance) 와 구간 길이 * 각 위치에서 구간 시작점까지의 평균 투과율 (weight) 를 구한다.
        const AtmosphereSegmentFactors segment = AtmosphereComputeSegmentFactors(medium.extinction, stepLength);

        // 입사광의 투과율을 적용한 후 산란을 통해 카메라 방향으로 기여하는 단일 산란 광원 항을 구한다.
        float3 source = transmittanceToSun * (medium.rayleighScattering * phaseR + medium.mieScattering * phaseM);
        [branch]
        if (params.multipleScatteringEnabled != 0) {
            const float3 multipleScatteringResponse = SampleMultipleScatteringResponse(multipleScatteringLUT, linearClamp, atmosphere, params.multipleScatteringLutSizeRcp, sampleRadius, sampleSunCosine);
            source += (medium.rayleighScattering + medium.mieScattering) * multipleScatteringResponse;
        }
        response += transmittanceToSegment * source * segment.weight;

        // 이미 계산한 구간 투과율을 재사용하여 다음 구간의 시작점까지 누적 투과율을 갱신한다.
        transmittanceToSegment *= segment.transmittance;
    }

    return response;
}

#endif
