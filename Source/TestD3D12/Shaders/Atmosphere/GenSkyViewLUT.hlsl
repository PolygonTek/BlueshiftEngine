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

#include "SkyViewLUT.hlsli"
#include "AtmosphereScattering.hlsli"

#define SKY_VIEW_ROOT_SIGNATURE "RootFlags(0), " \
    "DescriptorTable(SRV(t0), UAV(u0)), " \
    "RootConstants(num32BitConstants=40, b0), " \
    "StaticSampler(s0, addressU=TEXTURE_ADDRESS_CLAMP, addressV=TEXTURE_ADDRESS_CLAMP, " \
    "addressW=TEXTURE_ADDRESS_CLAMP, filter=FILTER_MIN_MAG_MIP_LINEAR)"

cbuffer AtmosphereSkyViewCB : register(b0) {
    AtmosphereSkyViewParams skyViewParams;
}

Texture2D<float4> transmittanceLUT : register(t0);
RWTexture2D<float4> outputSkyView : register(u0);
SamplerState linearClamp : register(s0);

[RootSignature(SKY_VIEW_ROOT_SIGNATURE)]
[numthreads(AtmosphereSkyViewBlockSize, AtmosphereSkyViewBlockSize, 1)]
void CSMain(uint3 dispatchThreadId : SV_DispatchThreadID) {
    const uint2 texelCoord = dispatchThreadId.xy;
    if (any(texelCoord >= skyViewParams.lut.size)) {
        return;
    }

    // texelCoord 로 mu = [-1, 1], cosPhi = [-1, 1], hitsGround 를 구한다.
    bool hitsGround;
    const float2 muCosPhi = SkyViewLUTMuCosPhi(skyViewParams, texelCoord, hitsGround);

    // nu 를 계산한다.
    const float mu = muCosPhi.x;
    const float cosPhi = muCosPhi.y;
    const float sinAlpha = sqrt(max(1.0f - mu * mu, 0.0f));
    const float nu = clamp(mu * skyViewParams.view.sunZenithCosine + sinAlpha * skyViewParams.view.sunZenithSine * cosPhi, -1.0f, 1.0f);

    // single scattering response (radiance / E_sun) 를 계산한다.
    const float3 response = IntegrateAtmosphereSingleScattering(transmittanceLUT, linearClamp, skyViewParams, mu, nu, hitsGround);
    outputSkyView[texelCoord] = float4(response, 1.0f);
}
