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

#ifndef __ATMOSPHERE_SCATTERING_HLSLI__
#define __ATMOSPHERE_SCATTERING_HLSLI__

#include "../PhaseFunctions.hlsli"
#include "TransmittanceLUT.hlsli"

// 대기 내부의 관측점에서 첫 지표면/대기 상단 경계까지 single scattering response (L / E_sun) 을 적분한다.
// 시선이 지표면에 도달해도 그 앞의 산란광은 누적한다.
float3 IntegrateAtmosphereSingleScattering(Texture2D<float4> transmittanceLUT, SamplerState linearClamp, AtmosphereSkyViewParams params, float mu, float nu, bool hitsGround) {
    const AtmosphereParams atmosphere = params.transmittance.atmosphere;
    const float r = params.view.radius;
    const float distance = hitsGround ? AtmosphereDistanceToGround(atmosphere, r, mu) : AtmosphereDistanceToTop(atmosphere, r, mu);
    if (distance <= 0.0f) {
        return 0.0f;
    }

    const float stepLength = distance * params.lut.sampleCountRcp;
    const float phaseR = RayleighPhase(nu);
    const float phaseM = CornetteShanksPhase(nu, params.miePhaseG);

    const float rMuS = r * params.view.sunZenithCosine;
    const float2 scaleHeightRcp = float2(atmosphere.rayleighScaleHeightRcp, atmosphere.mieScaleHeightRcp);

    // 카메라 위치에서 현재 구간의 시작점까지의 누적 투과율
    float3 transmittanceToSegment = 1.0f;

    // 누적 single scattering radiance / E_sun
    float3 response = 0.0f;

    [loop]
    for (uint i = 0; i < params.lut.sampleCount; ++i) {
        const float s = (float(i) + 0.5f) * stepLength;
        const float h = AtmosphereAltitudeAlongRay(atmosphere, r, mu, s);
        const float2 density = exp(-h * scaleHeightRcp);

        const float3 rayleighScattering = atmosphere.rayleighExtinctionCoeff * density.x;
        const float3 mieScattering = params.mieScatteringCoeff * density.y;
        const float3 extinction = rayleighScattering + atmosphere.mieExtinctionCoeff * density.y;

        const float sampleRadius = min(atmosphere.groundRadius + h, atmosphere.topRadius);
        const float sampleSunCosine = clamp((rMuS + s * nu) / sampleRadius, -1.0f, 1.0f);
        const float3 transmittanceToSun = SampleTransmittanceToSun(transmittanceLUT, linearClamp, params.transmittance, sampleRadius, sampleSunCosine);

        // 현재 구간의 시작점에서 중점까지의 투과율을 구한다.
        const float3 halfSegmentTransmittance = exp(-extinction * stepLength * 0.5f);

        // 현재 샘플에 대한 single scattering radiance / E_sun 을 계산해 누적한다.
        response += transmittanceToSegment * halfSegmentTransmittance * transmittanceToSun * (rayleighScattering * phaseR + mieScattering * phaseM) * stepLength;

        // 반 구간의 투과율을 제곱하면 현재 구간의 투과율이 되므로, 추가 지수 함수 계산없이 다음 구간의 시작점까지 누적 투과율을 갱신한다.
        transmittanceToSegment *= halfSegmentTransmittance * halfSegmentTransmittance;
    }

    return response;
}

#endif
