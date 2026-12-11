#ifndef __ATMOSPHERIC_LIGHT_HLSLI__
#define __ATMOSPHERIC_LIGHT_HLSLI__

#include "../Atmosphere/TransmittanceLUT.hlsli"
#include "../BindlessResources.hlsli"

// worldPos 에서 광원 방향으로 광선이 대기를 통과할 때의 대기 투과율을 계산한다.
float3 GetAtmosphericLightTransmittance(float3 worldPos, float3 lightDir) {
    const AtmosphereLightParams params = cameraConstants.atmosphereLight;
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

    // 대기 밖에서는 광선을 대기 진입점으로 옮긴 뒤 LUT 의 유효 반지름으로 조회한다.
    if (r > params.topRadius) {
        const float b = r * mu;
        const float discriminant = b * b - (r - params.topRadius) * (r + params.topRadius);
        if (mu >= 0.0f || discriminant <= 0.0f) {
            return 1.0f;
        }
        r = params.topRadius;
        mu = -sqrt(discriminant) / r;
    }

    AtmosphereCommonParams atmosphere = (AtmosphereCommonParams)0;
    atmosphere.groundRadius = params.groundRadius;
    atmosphere.topRadius = params.topRadius;
    atmosphere.topHorizonDistance = params.topHorizonDistance;

    TransmittanceLUTParams lut = (TransmittanceLUTParams)0;
    lut.sizeRcp = params.transmittanceLutSizeRcp;

    return SampleTransmittanceToTop(GetTexture2D(params.transmittanceLutTextureIndex), linearClampSampler, atmosphere, lut, r, mu);
}

float3 GetDirectionalLightIlluminance(ShaderDirectionalLight light, float3 worldPos) {
    [branch]
    if (light.atmosphereLight != 0) {
        return light.intensityRGB * GetAtmosphericLightTransmittance(worldPos, -light.direction);
    }
    return light.intensityRGB;
}

#endif
