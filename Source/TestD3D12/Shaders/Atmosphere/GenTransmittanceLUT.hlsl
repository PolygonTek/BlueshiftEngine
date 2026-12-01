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

#include "TransmittanceLUT.hlsli"

#define COMMON_ROOT_SIGNATURE "RootFlags(0), " \
    "DescriptorTable(UAV(u0)), " \
    "RootConstants(num32BitConstants=20, b0)"

cbuffer AtmosphereTransmittanceCB : register(b0) {
    AtmosphereTransmittanceParams transmittanceParams;
}

RWTexture2D<float4> outputTransmittance : register(u0);

[RootSignature(COMMON_ROOT_SIGNATURE)]
[numthreads(AtmosphereTransmittanceBlockSize, AtmosphereTransmittanceBlockSize, 1)]
void CSMain(uint3 dispatchThreadId : SV_DispatchThreadID) {
    const uint2 texelCoord = dispatchThreadId.xy;
    if (any(texelCoord >= transmittanceParams.lut.size)) {
        return;
    }

    const AtmosphereParams atmosphere = transmittanceParams.atmosphere;

    // texelCoord 로 r = [R_g, R_a], mu = [mu_h, 1] 를 구한다.
    const float2 rMu = TransmittanceLUTRMu(transmittanceParams, texelCoord);

    // r, mu 로 대기 바깥 경계까지의 거리를 구한다.
    const float distance = AtmosphereDistanceToTop(atmosphere, rMu.x, rMu.y);

    // 적분할 간격
    const float stepLength = distance * transmittanceParams.lut.sampleCountRcp;

    // (Rayleigh 1/scaleHeight, Mie 1/scaleHeight)
    const float2 scaleHeightRcp = float2(atmosphere.rayleighScaleHeightRcp, atmosphere.mieScaleHeightRcp);

    // 공기 분자 (Rayleigh) 와 에어로졸 (Mie) 의 상대 밀도를 각각 x, y 에 누적한다.
    float2 densitySum = 0.0f;
    [loop]
    for (uint i = 0; i < transmittanceParams.lut.sampleCount; ++i) {
        const float s = (float(i) + 0.5f) * stepLength;
        const float h = AtmosphereAltitudeAlongRay(atmosphere, rMu.x, rMu.y, s);
        densitySum += exp(-h * scaleHeightRcp);
    }

    const float2 opticalLength = densitySum * stepLength;
    const float3 opticalDepth = atmosphere.rayleighExtinctionCoeff * opticalLength.x + atmosphere.mieExtinctionCoeff * opticalLength.y;
    outputTransmittance[texelCoord] = float4(exp(-opticalDepth), 1.0f);
}
