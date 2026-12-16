#ifndef __SKY_VIEW_LUT_HLSLI__
#define __SKY_VIEW_LUT_HLSLI__

#include "../Common.hlsli"
#include "AtmosphereCommon.hlsli"

// Hillaire 의 각도 기반 비선형 매핑. 세로 절반마다 양 끝값을 texel 중심에 대응시킨다.
// https://github.com/sebh/UnrealEngineSkyAtmosphere/blob/master/Resources/RenderSkyCommon.hlsl
// mu = cos(alpha) 는 적분 시작점에서의 시선 천정각 코사인이다. 방위각 차이 cosPhi 는 항상 카메라 기준이다.
// hitsGround == false) 대기 안에서 mu = 1 → mu_h(r), 대기 밖에서 mu = 0 → mu_h(R_a)
// hitsGround == true ) mu = mu_h(r) → -1
// cosPhi = [-1, 1]
// U 는 천체와 같은 방위각에서 반대 방위각으로 갈수록 증가한다.
// V 는 천정(대기 밖에서는 대기 외곽선)에서 지평선을 거쳐 행성 중심 방향으로 갈수록 증가한다.
// hitsGround 가 false 면 V 의 위쪽 절반, true 면 아래쪽 절반을 사용한다.
float SkyViewLUTCoordV(AtmosphereSkyRenderParams params, float mu, bool hitsGround) {
    const float alpha = acos(clamp(mu, -1.0f, 1.0f));
    // 수평 방향을 기준으로 바깥쪽 반구만 압축한다. 대기 경계에서 이 구간의 폭은 0 이 된다.
    const float skyAlpha = min(alpha, HALF_PI) * params.outwardAngleScale + max(alpha - HALF_PI, 0.0f);
    float qY = hitsGround
        ? sqrt(saturate((alpha - params.horizonAngle) * params.groundAngleRcp))
        : 1.0f - sqrt(saturate(1.0f - skyAlpha * params.skyAngleRcp));

    // mu 가 지평선 코사인과 같으면, 반올림 오차로 조회 위치가 어긋나지 않도록
    // 위쪽 절반에서는 qY 를 1 로, 아래쪽 절반에서는 0 으로 고정한다.
    if (mu == params.horizonCosine) {
        qY = hitsGround ? 0.0f : 1.0f;
    }

    // 양 끝값이 첫 번째와 마지막 texel 의 중심에 대응하도록 좌표를 조정한다.
    // hitsGround == false 면, 윗쪽 절반, true 면, 아래쪽 절반 영역을 사용하도록 v 를 계산한다.
    const float vMin = (hitsGround ? 0.5f : 0.0f) + 0.5f * params.skyViewSizeRcp.y;
    const float vMax = (hitsGround ? 1.0f : 0.5f) - 0.5f * params.skyViewSizeRcp.y;
    return clamp(lerp(vMin, vMax, qY), vMin, vMax);
}

// 비선형 매핑의 texel x, y 정수 좌표를 mu, cosPhi 로 변환한다.
// 지평선 양쪽의 적분 끝점은 hitsGround 로 구분한다.
float2 SkyViewLUTMuCosPhi(AtmosphereSkyViewParams params, uint2 texelCoord, out bool hitsGround) {
    const uint halfHeight = params.skyViewLUT.size.y / 2;
    hitsGround = texelCoord.y >= halfHeight;
    const uint indexY = hitsGround ? texelCoord.y - halfHeight : texelCoord.y;
    const float2 q = float2(texelCoord.x, indexY) * params.skyViewLUT.texelIndexScale;
    float mu;

    if (hitsGround) {
        const float alpha = params.horizonAngle + params.groundAngle * q.y * q.y;
        mu = indexY == 0 ? params.horizonCosine : (indexY == halfHeight - 1 ? -1.0f : clamp(cos(alpha), -1.0f, params.horizonCosine));
    } else {
        const float skyAlpha = params.skyAngle * (1.0f - (1.0f - q.y) * (1.0f - q.y));
        const float horizontal = HALF_PI * params.outwardAngleScale;
        const float alpha = skyAlpha < horizontal
            ? skyAlpha / max(params.outwardAngleScale, FLT_MIN)
            : HALF_PI + (skyAlpha - horizontal);
        const float firstMu = params.outwardAngleScale > 0.0f ? 1.0f : 0.0f;
        mu = indexY == halfHeight - 1 ? params.horizonCosine : (indexY == 0 ? firstMu : clamp(cos(alpha), params.horizonCosine, firstMu));
    }
    const float cosPhi = texelCoord.x == params.skyViewLUT.size.x - 1 ? -1.0f : 1.0f - 2.0f * q.x * q.x;
    return float2(mu, cosPhi);
}

// 같은 관측점에서 두 천체의 V 좌표는 같고, U 는 각 천체와의 방위각 차이로 결정된다.
float3 SampleSkyViewLuminance(Texture2D<float4> skyViewLUT, SamplerState linearClamp, AtmosphereSkyRenderParams params, AtmosphereDiskLight disk, float3 viewHorizontal, float v) {
    const float mu_s = clamp(dot(params.planetUp, disk.direction), -1.0f, 1.0f);
    const float3 lightHorizontal = disk.direction - mu_s * params.planetUp;
    const float lengthProduct2 = dot(viewHorizontal, viewHorizontal) * dot(lightHorizontal, lightHorizontal);

    // 시선이나 광원이 수직 방향이면 방위각이 결과에 영향을 주지 않으므로 cosPhi = 1 을 사용한다.
    const float cosPhi = lengthProduct2 > 0.0f ? clamp(dot(viewHorizontal, lightHorizontal) * rsqrt(lengthProduct2), -1.0f, 1.0f) : 1.0f;
    const float qX = sqrt(saturate((1.0f - cosPhi) * 0.5f));

    // 양 끝값이 첫 번째와 마지막 texel 의 중심에 대응하도록 좌표를 조정한다.
    const float u = 0.5f * params.skyViewSizeRcp.x + qX * (1.0f - params.skyViewSizeRcp.x);

    // 세 대표 파장의 단위 조도당 응답 (1/sr) 에 RGB 조도 (lux) 를 곱해 휘도 (cd/m^2) 로 변환한다.
    return disk.illuminance * skyViewLUT.SampleLevel(linearClamp, float2(u, v), 0.0f).rgb;
}

#endif
