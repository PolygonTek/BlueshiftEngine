#ifndef __ATMOSPHERE_SCATTERING_HLSLI__
#define __ATMOSPHERE_SCATTERING_HLSLI__

#include "../PhaseFunctions.hlsli"
#include "TransmittanceLUT.hlsli"
#include "MultipleScatteringLUT.hlsli"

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

// 대기 내부의 관측점에서 첫 지표면/대기 상단 경계까지 산란광을 적분하고, 지표에 닿으면 직접 반사광도 포함한다.
// 각 구간의 시작점에서 30% 지점에 있는 매질과 태양광 투과율을 평가하고, 구간 내부의 지수 감쇠는 해석적으로 적분한다.
float3 IntegrateAtmosphereScattering(Texture2D<float4> transmittanceLUT, Texture2D<float4> multipleScatteringLUT, SamplerState linearClamp, AtmosphereSkyViewParams params, float mu, float nu, bool hitsGround) {
    const AtmosphereCommonParams atmosphere = params.atmosphere;
    const float r = params.viewRadius;
    const float distance = hitsGround ? AtmosphereDistanceToGround(atmosphere, r, mu) : AtmosphereDistanceToTop(atmosphere, r, mu);
    const float rMuS = r * params.sunZenithCosine;

    // 카메라 위치에서 현재 구간의 시작점까지의 누적 투과율
    float3 transmittanceToSegment = 1.0f;

    // 대표 파장별 단일·다중 산란 response (L_sky / E_sun) 누적값
    float3 response = 0.0f;

    // 카메라 위치에서 지표면 또는 대기 상단까지의 단일/다중 산란광에 관측점까지의 투과율을 적용하여 누적한다.
    if (distance > 0.0f) {
        // 관측점에 가까울수록 촘촘하게 샘플링하도록 구간 경계를 s_i = distance * (i / N)^2 로 배치한다.
        const float stepScale = distance * params.skyViewLUT.sampleCountRcp * params.skyViewLUT.sampleCountRcp;
        const float phaseR = RayleighPhase(nu);
        const float phaseM = CornetteShanksPhase(nu, params.miePhaseG);

        [loop]
        for (uint i = 0; i < params.skyViewLUT.sampleCount; ++i) {
            // (i + 1)^2 - i^2 = 2i + 1 이므로 두 경계의 거리를 따로 계산할 필요가 없다.
            const float sampleIndex = float(i);
            const float stepLength = (2.0f * sampleIndex + 1.0f) * stepScale;
            const float s = sampleIndex * sampleIndex * stepScale + 0.3f * stepLength;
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
    }

    // 지표면에서 반사된 직사광에 관측점까지의 투과율을 적용하여 누적한다.
    if (hitsGround) {
        response += ComputeDirectGroundResponse(transmittanceLUT, linearClamp, atmosphere, params.transmittanceLUT, params.groundAlbedo, transmittanceToSegment, rMuS, distance, nu);
    }

    return response;
}

#endif
