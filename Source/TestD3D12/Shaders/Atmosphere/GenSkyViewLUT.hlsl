#include "SkyViewLUT.hlsli"
#include "AtmosphereScattering.hlsli"

#define SKY_VIEW_ROOT_SIGNATURE "RootFlags(0), " \
    "DescriptorTable(SRV(t0, numDescriptors=2), UAV(u0)), " \
    "CBV(b0), " \
    "StaticSampler(s0, addressU=TEXTURE_ADDRESS_CLAMP, addressV=TEXTURE_ADDRESS_CLAMP, addressW=TEXTURE_ADDRESS_CLAMP, filter=FILTER_MIN_MAG_MIP_LINEAR)"

cbuffer AtmosphereSkyViewCB : register(b0) {
    AtmosphereSkyViewParams skyViewParams;
}

Texture2D<float4> transmittanceLUT : register(t0);
Texture2D<float4> multipleScatteringLUT : register(t1);
RWTexture2D<float4> outputSkyView : register(u0);
SamplerState linearClamp : register(s0);

[RootSignature(SKY_VIEW_ROOT_SIGNATURE)]
[numthreads(AtmosphereSkyViewBlockSize, AtmosphereSkyViewBlockSize, 1)]
void CSMain(uint3 dispatchThreadId : SV_DispatchThreadID) {
    const uint2 texelCoord = dispatchThreadId.xy;
    if (any(texelCoord >= skyViewParams.skyViewLUT.size)) {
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

    // 대기 산란광과 지표 직접 반사광의 단위 조도당 응답을 저장한다. 각 광원의 실제 조도는 하늘을 그릴 때 적용한다.
    const float3 response = IntegrateAtmosphereScattering(transmittanceLUT, multipleScatteringLUT, linearClamp, skyViewParams, mu, clamp(nu, -1.0f, 1.0f), clamp(startLightCosine, -1.0f, 1.0f), hitsGround);
    outputSkyView[texelCoord] = float4(response, 1.0f);
}
