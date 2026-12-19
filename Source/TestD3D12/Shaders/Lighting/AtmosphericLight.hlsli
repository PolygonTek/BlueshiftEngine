#ifndef __ATMOSPHERIC_LIGHT_HLSLI__
#define __ATMOSPHERIC_LIGHT_HLSLI__

#include "../Atmosphere/TransmittanceLUT.hlsli"
#include "../BindlessResources.hlsli"

// worldPos 에서 광원 방향의 대기 투과율에 지평선 위로 보이는 원반의 면적 비율을 근사하여 반영한다.
float3 GetAtmosphericLightTransmittance(float3 worldPos, float3 lightDir, float halfWidth) {
    const LightTransmittanceParams params = cameraConstants.atmosphereLightTransmittance;
    [branch]
    if (params.transmittanceLutTextureIndex == 0u) {
        return 1.0f;
    }

    const float3 planetPos = (worldPos - params.planetCenter) * params.kmPerUnit;
    float r = length(planetPos);
    if (r <= 0.0f) {
        return 0.0f;
    }

    float mu = clamp(dot(planetPos, lightDir) / r, -1.0f, 1.0f);

    // SkyAtmosphere::GetView 와 같이 지표면 아래에서도 최소 고도 0.01 km 로 보정한다.
    r = max(r, params.groundRadius + 0.01f);

    AtmosphereCommonParams atmosphere = (AtmosphereCommonParams)0;
    atmosphere.groundRadius = params.groundRadius;
    atmosphere.topRadius = params.topRadius;
    atmosphere.topHorizonDistance = params.topHorizonDistance;

    float horizonDistance = AtmosphereHorizonDistance(params.groundRadius, r);

    // 단위 구에서의 offset 은 (r * mu + horizonDistance) / groundRadius 이다.
    // 지평선 기준 광원 중심의 고도각을 theta 라 하면, 지평선 근처에서 이 값은 sin(theta) 에 근사할 수 있다.
    // sinAngularRadius 와 비교할 때 양변에 groundRadius 를 곱하여 나눗셈을 생략한다.
    const float offset = r * mu + horizonDistance;
    [branch]
    if (offset <= -halfWidth) {
        return 0.0f;
    }
    const float visibility = smoothstep(-halfWidth, halfWidth, offset);

    // 관측 위치가 대기 밖이고 광선이 대기와 교차하면 r, mu, horizonDistance 를 대기 진입점으로 옮긴다.
    if (r > params.topRadius) {
        const float minDistanceToCenter = length(cross(planetPos, lightDir));
        if (!AtmosphereMoveToEntry(params.topRadius, minDistanceToCenter, r, mu)) {
            return visibility;
        }
        horizonDistance = params.topHorizonDistance;
    }

    TransmittanceLUTParams lut = (TransmittanceLUTParams)0;
    lut.sizeRcp = params.transmittanceLutSizeRcp;

    // 원반 중심이 지평선 아래에 있으면 아직 보이는 부분의 투과율을 접선 방향으로 근사한다.
    const float sampleMu = max(mu, -horizonDistance / r);
    return visibility * SampleUnoccludedTransmittanceToTop(GetTexture2D(params.transmittanceLutTextureIndex), linearClampSampler, atmosphere, lut, r, sampleMu, horizonDistance);
}

float3 GetDirectionalLightIlluminance(ShaderDirectionalLight light, float3 worldPos) {
    [branch]
    if (light.atmosphereHorizonHalfWidth > 0.0f) {
        return light.intensityRGB * GetAtmosphericLightTransmittance(worldPos, -light.direction, light.atmosphereHorizonHalfWidth);
    }
    return light.intensityRGB;
}

#endif
