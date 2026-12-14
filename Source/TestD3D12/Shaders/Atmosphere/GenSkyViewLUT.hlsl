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

    // texelCoord 로 mu = [-1, 1], cosPhi = [-1, 1], hitsGround 를 구한다.
    bool hitsGround;
    const float2 muCosPhi = SkyViewLUTMuCosPhi(skyViewParams, texelCoord, hitsGround);

    // nu 를 계산한다.
    const float mu = muCosPhi.x;
    const float cosPhi = muCosPhi.y;
    const float sinAlpha = sqrt(max(1.0f - mu * mu, 0.0f));
    const float nu = clamp(mu * skyViewParams.sunZenithCosine + sinAlpha * skyViewParams.sunZenithSine * cosPhi, -1.0f, 1.0f);

    // 대기 산란광과 지표 직접 반사광의 단위 조도당 응답을 저장한다. 태양과 달의 실제 조도는 하늘을 그릴 때 적용한다.
    const float3 response = IntegrateAtmosphereScattering(transmittanceLUT, multipleScatteringLUT, linearClamp, skyViewParams, mu, nu, hitsGround);
    outputSkyView[texelCoord] = float4(response, 1.0f);
}
