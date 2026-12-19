#ifndef __TRANSMITTANCE_LUT_HLSLI__
#define __TRANSMITTANCE_LUT_HLSLI__

#include "AtmosphereCommon.hlsli"

// r, mu 를 선형 매핑의 transmittance LUT 좌표로 변환한다.
// r = [R_g, R_a], mu = [mu_h(r), 1]
// U 는 지평선 방향에서 행성 바깥방향으로 갈수록 증가한다.
// V 는 지표면 위치에서 대기 상단 경계로 갈수록 증가한다.
float2 TransmittanceLUTUVLinear(AtmosphereCommonParams atmosphere, TransmittanceLUTParams lut, float r, float mu) {
    const float mu_h = AtmosphereHorizonCosine(atmosphere.groundRadius, r);
    const float u = (mu - mu_h) / (1.0f - mu_h);
    const float v = (r - atmosphere.groundRadius) * atmosphere.atmosphereHeightRcp;
    const float2 uv = saturate(float2(u, v));

    // 양 끝값이 첫 번째와 마지막 texel 의 중심에 대응하도록 좌표를 조정한다.
    return 0.5f * lut.sizeRcp + uv * (1.0f - lut.sizeRcp);
}

// 선형 매핑의 texel x, y 정수 좌표를 r, mu 로 변환한다.
float2 TransmittanceLUTRMuLinear(AtmosphereCommonParams atmosphere, TransmittanceLUTParams lut, uint2 texelCoord) {
    const float2 uv = float2(texelCoord) * lut.texelIndexScale;
    const float r = lerp(atmosphere.groundRadius, atmosphere.topRadius, uv.y);
    const float mu_h = AtmosphereHorizonCosine(atmosphere.groundRadius, r);
    return float2(r, lerp(mu_h, 1.0f, uv.x));
}

// Bruneton (2017) 의 거리 기반 비선형 매핑.
// https://ebruneton.github.io/precomputed_atmospheric_scattering/atmosphere/functions.glsl.html
// r = [R_g, R_a], mu = [mu_h(r), 1].
// U 는 행성 바깥방향에서 지평선 방향으로 갈수록 증가한다. 지평선 방향으로 갈수록 촘촘하게 매핑된다.
// V 는 관측 위치에서 지표면 접점까지의 접선 거리에 비례해 증가한다. 지표면과 가까울 수록 촘촘하게 매핑된다.
float2 TransmittanceLUTUV(AtmosphereCommonParams atmosphere, TransmittanceLUTParams lut, float r, float mu, float horizonDistance) {
    // 관측 위치에서 mu 방향으로 대기 상단까지의 거리
    const float distance = AtmosphereDistanceToTop(atmosphere.topRadius, r, mu);

    // 관측 위치에서 대기 상단까지의 거리
    const float minDistance = atmosphere.topRadius - r;

    // 관측 위치에서 지표면 접점까지의 거리 + 지표면 접점에서 대기 상단까지의 거리
    const float maxDistance = horizonDistance + atmosphere.topHorizonDistance;

    const float u = (distance - minDistance) / (maxDistance - minDistance);
    const float v = horizonDistance / atmosphere.topHorizonDistance;
    const float2 uv = saturate(float2(u, v));

    // 양 끝값이 첫 번째와 마지막 texel 의 중심에 대응하도록 좌표를 조정한다.
    return 0.5f * lut.sizeRcp + uv * (1.0f - lut.sizeRcp);
}

// 비선형 매핑의 texel x, y 정수 좌표를 r, mu 로 변환한다.
float2 TransmittanceLUTRMu(AtmosphereCommonParams atmosphere, TransmittanceLUTParams lut, uint2 texelCoord) {
    const float2 uv = float2(texelCoord) * lut.texelIndexScale;
    const float mappedHorizonDistance = atmosphere.topHorizonDistance * uv.y;
    const float groundDelta = mappedHorizonDistance * mappedHorizonDistance;

    // 고도를 먼저 복원해 행성 반지름 규모의 제곱근에서 발생하는 오차를 줄인다.
    const float h = groundDelta / (sqrt(atmosphere.groundRadius * atmosphere.groundRadius + groundDelta) + atmosphere.groundRadius);
    float r = min(atmosphere.groundRadius + h, atmosphere.topRadius);

    // 제곱근의 반올림과 무관하게 마지막 행은 정확히 대기 상단을 나타낸다.
    if (texelCoord.y == lut.size.y - 1) {
        r = atmosphere.topRadius;
    }

    // 수직 방향의 끝값을 고정하고, 대기 상단의 길이 0 인 경로에서 나눗셈을 피한다.
    if (texelCoord.x == 0) {
        return float2(r, 1.0f);
    }

    // 저장 가능한 float 반지름을 기준으로 거리를 다시 구해 생성과 조회의 경계를 맞춘다.
    const float horizonDistance = AtmosphereHorizonDistance(atmosphere.groundRadius, r);
    const float mu_h = -horizonDistance / r;
    if (texelCoord.x == lut.size.x - 1) {
        return float2(r, mu_h);
    }

    const float minDistance = atmosphere.topRadius - r;
    const float maxDistance = horizonDistance + atmosphere.topHorizonDistance;
    const float distance = lerp(minDistance, maxDistance, uv.x);
    const float topDelta = (atmosphere.topRadius - r) * (atmosphere.topRadius + r);
    const float mu = (topDelta - distance * distance) / (2.0f * r * distance);
    return float2(r, clamp(mu, mu_h, 1.0f));
}

// 지표면 차폐를 이미 처리한 광선의 투과율을 조회한다. 지평선 접선 (mu_h) 도 유효한 LUT 좌표이다.
// r = [R_g, R_a], mu = [mu_h(r), 1]
float3 SampleUnoccludedTransmittanceToTop(Texture2D<float4> transmittanceLUT, SamplerState linearClamp, AtmosphereCommonParams atmosphere, TransmittanceLUTParams lut, float r, float mu, float horizonDistance) {
    // 대기 바깥 경계 이상의 위치에서 그 접선 방향 또는 바깥쪽을 향한다면, 대기 내 경로 길이가 0 이므로 투과율은 1 이다.
    // LUT 보간 오차를 피하기 위해 이 경계값은 직접 리턴한다.
    if (r >= atmosphere.topRadius && mu >= 0.0f) {
        return 1.0f;
    }
    const float2 uv = TransmittanceLUTUV(atmosphere, lut, r, mu, horizonDistance);
    return transmittanceLUT.SampleLevel(linearClamp, uv, 0.0f).rgb;
}

// r, mu 로 대기 바깥 경계까지의 각 대표 파장별 투과율을 LUT 에서 조회한다.
// r = [R_g, R_a], mu = [-1, 1]
float3 SampleTransmittanceToTop(Texture2D<float4> transmittanceLUT, SamplerState linearClamp, AtmosphereCommonParams atmosphere, TransmittanceLUTParams lut, float r, float mu) {
    if (AtmosphereRayIntersectsGround(atmosphere.groundRadius, r, mu)) {
        // 광선이 지표면에 차폐되면 0 을 리턴한다.
        return 0.0f;
    }
    return SampleUnoccludedTransmittanceToTop(transmittanceLUT, linearClamp, atmosphere, lut, r, mu, AtmosphereHorizonDistance(atmosphere.groundRadius, r));
}

// pos 에서 정규화된 dir 방향으로 대기 바깥 경계까지의 각 대표 파장별 투과율을 LUT 에서 조회한다.
// 광선이 지표면에 차폐된다면 0 을 리턴한다.
float3 SampleTransmittanceToTop(Texture2D<float4> transmittanceLUT, SamplerState linearClamp, AtmosphereCommonParams atmosphere, TransmittanceLUTParams lut, float3 pos, float3 dir) {
    const float r = length(pos);
    const float mu = clamp(dot(pos, dir) / r, -1.0f, 1.0f);
    return SampleTransmittanceToTop(transmittanceLUT, linearClamp, atmosphere, lut, r, mu);
}

#endif
