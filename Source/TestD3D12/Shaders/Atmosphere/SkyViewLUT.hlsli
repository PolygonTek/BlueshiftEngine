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

#ifndef __SKY_VIEW_LUT_HLSLI__
#define __SKY_VIEW_LUT_HLSLI__

#include "AtmosphereCommon.hlsli"

// Hillaire 의 각도 기반 비선형 매핑. 세로 절반마다 양 끝값을 texel 중심에 대응시킨다.
// https://github.com/sebh/UnrealEngineSkyAtmosphere/blob/master/Resources/RenderSkyCommon.hlsl
// mu = cos(alpha) 는 시선 천정각의 코사인, cosPhi = cos(phi) 는 시선과 태양의 방위각 차이의 코사인이다.
// hitsGround == false) mu = 1 → mu_h(r) 
// hitsGround == true ) mu = mu_h(r) → -1
// cosPhi = [-1, 1]
// U 는 태양과 같은 방위각에서 반대 방위각으로 갈수록 증가한다.
// V 는 천정 방향에서 지평선을 거쳐 행성 중심 방향으로 갈수록 증가한다.
// hitsGround 가 false 면 V 의 위쪽 절반, true 면 아래쪽 절반을 사용한다.
float2 SkyViewLUTUV(AtmosphereSkyViewParams params, float mu, float cosPhi, bool hitsGround) {
    const float alpha = acos(clamp(mu, -1.0f, 1.0f));
    const float qX = sqrt(saturate((1.0f - cosPhi) * 0.5f));
    float qY = hitsGround
        ? sqrt(saturate((alpha - params.view.horizonAngle) * params.view.groundAngleRcp))
        : 1.0f - sqrt(saturate(1.0f - alpha * params.view.horizonAngleRcp));

    // mu 가 지평선 코사인과 같으면, 반올림 오차로 조회 위치가 어긋나지 않도록
    // 위쪽 절반에서는 qY 를 1 로, 아래쪽 절반에서는 0 으로 고정한다.
    if (mu == params.view.horizonCosine) {
        qY = hitsGround ? 0.0f : 1.0f;
    }

    // 양 끝값이 첫 번째와 마지막 texel 의 중심에 대응하도록 좌표를 조정한다.
    const float u = 0.5f * params.lut.sizeRcp.x + qX * (1.0f - params.lut.sizeRcp.x);

    // hitsGround == false 면, 윗쪽 절반, true 면, 아래쪽 절반 영역을 사용하도록 v 를 계산한다.
    const float vMin = (hitsGround ? 0.5f : 0.0f) + 0.5f * params.lut.sizeRcp.y;
    const float vMax = (hitsGround ? 1.0f : 0.5f) - 0.5f * params.lut.sizeRcp.y;
    const float v = clamp(lerp(vMin, vMax, qY), vMin, vMax);

    return float2(u, v);
}

// 비선형 매핑의 texel x, y 정수 좌표를 mu, cosPhi 로 변환한다.
// 지평선 양쪽의 적분 끝점은 hitsGround 로 구분한다.
float2 SkyViewLUTMuCosPhi(AtmosphereSkyViewParams params, uint2 texelCoord, out bool hitsGround) {
    const uint halfHeight = params.lut.size.y / 2;
    hitsGround = texelCoord.y >= halfHeight;
    const uint indexY = hitsGround ? texelCoord.y - halfHeight : texelCoord.y;
    const float2 q = float2(texelCoord.x, indexY) * params.lut.texelIndexScale;
    const float alpha = hitsGround
        ? params.view.horizonAngle + params.view.groundAngle * q.y * q.y
        : params.view.horizonAngle * (1.0f - (1.0f - q.y) * (1.0f - q.y));
    float mu = cos(alpha);
    if (hitsGround) {
        mu = indexY == 0 ? params.view.horizonCosine : (indexY == halfHeight - 1 ? -1.0f : clamp(mu, -1.0f, params.view.horizonCosine));
    } else {
        mu = indexY == halfHeight - 1 ? params.view.horizonCosine : (indexY == 0 ? 1.0f : clamp(mu, params.view.horizonCosine, 1.0f));
    }
    const float cosPhi = texelCoord.x == params.lut.size.x - 1 ? -1.0f : 1.0f - 2.0f * q.x * q.x;
    return float2(mu, cosPhi);
}

// mu, cosPhi, hitsGround 로 태양 irradiance 를 분리한 세 파장의 respose (L / E_sun) (단위: 1/sr) 을 LUT 에서 조회한다.
float3 SampleSkyViewResponse(Texture2D<float4> skyViewLUT, SamplerState linearClamp, AtmosphereSkyViewParams params, float mu, float cosPhi, bool hitsGround) {
    const float2 uv = SkyViewLUTUV(params, mu, cosPhi, hitsGround);
    return skyViewLUT.SampleLevel(linearClamp, uv, 0.0f).rgb;
}

// cameraPos, viewDir, sunDir 조건에서 single scattering radiance 를 파장별로 LUT 에서 조회한다.
// sunIrradiance 는 680/550/440 nm 의 값이며, 리턴값도 같은 파장의 spectral radiance 이다.
float3 SampleSkyViewRadiance(Texture2D<float4> skyViewLUT, SamplerState linearClamp, AtmosphereSkyViewParams params, float3 cameraPos, float3 viewDir, float3 sunDir, float3 sunIrradiance) {
    const float3 n = cameraPos / params.view.radius;
    const float mu = clamp(dot(n, viewDir), -1.0f, 1.0f);
    const float mu_s = clamp(dot(n, sunDir), -1.0f, 1.0f);
    const float3 viewHorizontal = viewDir - mu * n; // viewDir 의 수평 성분
    const float3 sunHorizontal = sunDir - mu_s * n; // sunDir 의 수평 성분
    const float lengthProduct2 = dot(viewHorizontal, viewHorizontal) * dot(sunHorizontal, sunHorizontal);

    // viewDir 이나 sunDir 이 수직 방향이라면, 방위각이 결과에 영향을 주지 않으므로 아무값이나 선택해도 된다. 여기서는 LUT u = 0 이 되는 cosPhi = 1 을 선택한다.
    const float cosPhi = lengthProduct2 > 0.0f ? clamp(dot(viewHorizontal, sunHorizontal) * rsqrt(lengthProduct2), -1.0f, 1.0f) : 1.0f;
    const bool hitsGround = mu < 0.0f && mu <= params.view.horizonCosine;
    return sunIrradiance * SampleSkyViewResponse(skyViewLUT, linearClamp, params, mu, cosPhi, hitsGround);
}

#endif
