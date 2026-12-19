#include "TransmittanceLUT.hlsli"

#define COMMON_ROOT_SIGNATURE "RootFlags(0), " \
    "DescriptorTable(UAV(u0)), " \
    "RootConstants(num32BitConstants=28, b0)"

cbuffer AtmosphereTransmittanceCB : register(b0) {
    TransmittanceParams transmittanceParams;
}

RWTexture2D<float4> outputTransmittance : register(u0);

[RootSignature(COMMON_ROOT_SIGNATURE)]
[numthreads(AtmosphereTransmittanceBlockSize, AtmosphereTransmittanceBlockSize, 1)]
void CSMain(uint3 dispatchThreadId : SV_DispatchThreadID) {
    const uint2 texelCoord = dispatchThreadId.xy;
    if (any(texelCoord >= transmittanceParams.lut.size)) {
        return;
    }

    const AtmosphereCommonParams atmosphere = transmittanceParams.atmosphere;

    // texelCoord 로 r = [R_g, R_a], mu = [mu_h, 1] 를 구한다.
    const float2 rMu = TransmittanceLUTRMu(atmosphere, transmittanceParams.lut, texelCoord);

    // r, mu 로 대기 바깥 경계까지의 거리를 구한다.
    const float distance = AtmosphereDistanceToTop(atmosphere.topRadius, rMu.x, rMu.y);

    // 적분할 간격
    const float stepLength = distance * transmittanceParams.lut.sampleCountRcp;

    // (Rayleigh 1/scaleHeight, Mie 1/scaleHeight)
    const float2 scaleHeightRcp = float2(atmosphere.rayleighScaleHeightRcp, atmosphere.mieScaleHeightRcp);

    // 공기 분자 (Rayleigh), 에어로졸 (Mie), 오존의 상대 밀도를 각각 x, y, z 에 누적한다.
    float3 densitySum = 0.0f;
    [loop]
    for (uint i = 0; i < transmittanceParams.lut.sampleCount; ++i) {
        const float s = (float(i) + 0.5f) * stepLength;
        const float h = AtmosphereAltitudeAlongRay(atmosphere.groundRadius, rMu.x, rMu.y, s);

        densitySum.xy += exp(-h * scaleHeightRcp);
        densitySum.z += AtmosphereOzoneDensity(atmosphere, h);
    }

    const float3 opticalLength = densitySum * stepLength;
    const float3 opticalDepth = atmosphere.rayleighBaseExtinctionCoeff * opticalLength.x + atmosphere.mieBaseExtinctionCoeff * opticalLength.y + atmosphere.ozoneBaseAbsorptionCoeff * opticalLength.z;

    // 대표 파장별 투과율을 각각 r, g, b 채널에 저장한다.
    outputTransmittance[texelCoord] = float4(exp(-opticalDepth), 1.0f);
}
