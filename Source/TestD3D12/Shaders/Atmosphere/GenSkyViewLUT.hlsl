#include "SkyViewLUT.hlsli"
#include "AtmosphereScattering.hlsli"

#define SKY_VIEW_ROOT_SIGNATURE "RootFlags(0), " \
    "DescriptorTable(SRV(t0, numDescriptors=2), UAV(u0)), " \
    "CBV(b0), " \
    "StaticSampler(s0, addressU=TEXTURE_ADDRESS_CLAMP, addressV=TEXTURE_ADDRESS_CLAMP, addressW=TEXTURE_ADDRESS_CLAMP, filter=FILTER_MIN_MAG_MIP_LINEAR)"

cbuffer AtmosphereSkyViewCB : register(b0) {
    SkyViewParams skyViewParams;
}

Texture2D<float4> transmittanceLUT : register(t0);
Texture2D<float4> multipleScatteringLUT : register(t1);
RWTexture2D<float4> outputSkyView : register(u0);
SamplerState linearClamp : register(s0);

[RootSignature(SKY_VIEW_ROOT_SIGNATURE)]
[numthreads(AtmosphereSkyViewBlockSize, AtmosphereSkyViewBlockSize, 1)]
void CSMain(uint3 dispatchThreadId : SV_DispatchThreadID) {
    const uint2 texelCoord = dispatchThreadId.xy;
    const SkyViewLUTParams lut = skyViewParams.skyViewLUT;
    if (any(texelCoord >= lut.size)) {
        return;
    }

    // texCoord 로 mu, cosPhi, hitsGround 를 구한다.
    // mu 는 대기 진입점 (적분 시작점) 의 천정각 코사인, cosPhi 는 카메라에서 본 광원과 시선의 방위각 차이의 코사인이다.
    bool hitsGround;
    const float2 muCosPhi = SkyViewLUTMuCosPhi(skyViewParams, texelCoord, hitsGround);

    // 카메라 위치가 적분 시작점과 같다고 가정하고 시선 방향과 광원 방향의 내적 (nu) 을 계산한다.
    const float mu = muCosPhi.x;
    const float sinAlpha = sqrt(saturate(1.0f - mu * mu));
    const float lightVertical = skyViewParams.lightZenithCosine; // 카메라 위치의 수평면에 대한 광원 방향 벡터의 수직 성분.
    const float lightHorizontal = skyViewParams.lightZenithSine * muCosPhi.y; // 카메라 위치의 수평면에 대한 광원 방향 벡터의 수평 성분을 시선의 수평 방향으로 투영한 값.
    float nu = mu * lightVertical + sinAlpha * lightHorizontal;

    // 카메라 위치 기준의 광원 천정각 코사인.
    float startLightCosine = lightVertical;

    if (skyViewParams.viewRadius > skyViewParams.atmosphere.topRadius) {
        // 카메라가 대기 밖에 있으면 적분 시작점 기준의 mu 를 카메라 기준으로 변환하여 nu 를 다시 계산한다.
        const float minDistToCenter = sinAlpha * skyViewParams.atmosphere.topRadius;
        const float viewSinAlpha = minDistToCenter / skyViewParams.viewRadius;
        const float viewMu = -sqrt(saturate(1.0f - viewSinAlpha * viewSinAlpha));
        nu = viewMu * lightVertical + viewSinAlpha * lightHorizontal;

        // 광원 방향 벡터를 시선에 수직인 방향으로 투영한 성분을 구한다.
        const float lightPerpendicular = viewSinAlpha * lightVertical - viewMu * lightHorizontal;

        // 광원 방향 벡터의 시선 방향 성분 (nu) 과 수직 성분 (lightPerpendicular) 을 이용해
        // 대기 진입점 기준의 광원 천정각 코사인을 구한다.
        startLightCosine = sinAlpha * lightPerpendicular + mu * nu;
    }

    // 관측점 또는 대기 진입점에서 첫 지표면 or 대기 상단 경계까지 적분하기 위해 파라미터를 준비한다.
    const AtmosphereCommonParams atmosphere = skyViewParams.atmosphere;
    const float r = min(skyViewParams.viewRadius, atmosphere.topRadius);
    const float D = hitsGround ? AtmosphereDistanceToGround(atmosphere.groundRadius, r, mu) : AtmosphereDistanceToTop(atmosphere.topRadius, r, mu);
    const float rMuS = r * clamp(startLightCosine, -1.0f, 1.0f);
    nu = clamp(nu, -1.0f, 1.0f);
    const AtmosphereScatteringLight light = MakeAtmosphereScatteringLight(rMuS, nu, skyViewParams.miePhaseG, skyViewParams.msEnabled != 0);

    // 대기 안에서 지표면 또는 대기 상단까지 적분하는 길이에 따라 샘플 수를 정한다.
    const float t = saturate(D * skyViewParams.distanceToSampleCountMaxRcp);
    const float sampleCount = ceil(lerp(float(lut.sampleCountMin), float(lut.sampleCountMax), t));

    AtmosphereScatteringParams params = (AtmosphereScatteringParams)0;
    params.atmosphere = atmosphere;
    params.transmittanceLutSizeRcp = skyViewParams.transmittanceLutSizeRcp;
    params.msLutSizeRcp = skyViewParams.msLutSizeRcp;
    params.sampleCount = uint(sampleCount);
    params.sampleCountRcp = rcp(sampleCount);

    AtmosphereScatteringResult result = IntegrateAtmosphereScattering(transmittanceLUT, multipleScatteringLUT, linearClamp, params, light, r, mu, D);

    // 지표면에서 반사된 직사광에 관측점까지의 투과율을 적용하여 누적한다.
    if (hitsGround) {
        result.response += ComputeDirectGroundResponse(transmittanceLUT, linearClamp, atmosphere, params.transmittanceLutSizeRcp, skyViewParams.groundAlbedo, result.transmittance, rMuS, D, nu);
    }

    // 대기 산란광과 지표 직접 반사광의 단위 조도당 응답을 저장한다.
    outputSkyView[texelCoord] = float4(result.response, 1.0f);
}
