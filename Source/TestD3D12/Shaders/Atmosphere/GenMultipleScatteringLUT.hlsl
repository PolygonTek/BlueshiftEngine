#include "../Common.hlsli"
#include "TransmittanceLUT.hlsli"
#include "MultipleScatteringLUT.hlsli"

#define MULTIPLE_SCATTERING_ROOT_SIGNATURE "RootFlags(0), " \
    "DescriptorTable(SRV(t0), UAV(u0)), " \
    "CBV(b0), " \
    "StaticSampler(s0, addressU=TEXTURE_ADDRESS_CLAMP, addressV=TEXTURE_ADDRESS_CLAMP, addressW=TEXTURE_ADDRESS_CLAMP, filter=FILTER_MIN_MAG_MIP_LINEAR)"

cbuffer AtmosphereMultipleScatteringCB : register(b0) {
    AtmosphereMultipleScatteringParams multipleScatteringParams;
}

Texture2D<float4> transmittanceLUT : register(t0);
RWTexture2D<float4> outputMultipleScattering : register(u0);
SamplerState linearClamp : register(s0);

struct MultipleScatteringIntegrals {
    float3 single;      // L_1st(x, dir) / E_sun
    float3 transfer;    // direction 방향 전달 비율: F(x, dir)
};

// 산란 지점 r 과 태양과의 천정각 mu_s 에서 주변의 한 방향 (direction) 으로 등방성 방향광을 적분한다.
MultipleScatteringIntegrals IntegrateMultipleScatteringDirection(AtmosphereMultipleScatteringParams params, float r, float mu_s, float3 direction) {
    const AtmosphereCommonParams atmosphere = params.atmosphere;
    const float mu = direction.z;
    const float nu = clamp(direction.x * sqrt(max(1.0f - mu_s * mu_s, 0.0f)) + mu * mu_s, -1.0f, 1.0f);
    const float rMuS = r * mu_s;
    const bool hitsGround = AtmosphereRayIntersectsGround(atmosphere, r, mu);
    const float D = hitsGround ? AtmosphereDistanceToGround(atmosphere, r, mu) : AtmosphereDistanceToTop(atmosphere, r, mu);
    const float stepLength = D * params.lut.sampleCountRcp;

    MultipleScatteringIntegrals result;
    result.single = 0.0f;
    result.transfer = 0.0f;
    float3 transmittanceToSegment = 1.0f;

    // direction 방향으로 D 거리만큼 등방성 방향광을 적분한다. (지표면에 닿으면 그 이후는 적분하지 않는다.)
    if (D > 0.0f) {
        [loop]
        for (uint i = 0; i < params.lut.sampleCount; ++i) {
            const float a = (float(i) + 0.5f) * stepLength;
            const float h = AtmosphereAltitudeAlongRay(atmosphere, r, mu, a);
            const AtmosphereMedium medium = AtmosphereSampleMedium(atmosphere, params.mieBaseScatteringCoeff, h);
            const AtmosphereSegmentFactors segment = AtmosphereComputeSegmentFactors(medium.extinction, stepLength);
            const float sampleRadius = min(atmosphere.groundRadius + h, atmosphere.topRadius);
            const float sampleSunCosine = clamp((rMuS + a * nu) / sampleRadius, -1.0f, 1.0f);
            const float3 transmittanceToSun = SampleTransmittanceToTop(transmittanceLUT, linearClamp, atmosphere, params.transmittanceLUT, sampleRadius, sampleSunCosine);

            const float3 weightedScattering = transmittanceToSegment * segment.weight * (medium.rayleighScattering + medium.mieScattering);
            result.single += weightedScattering * transmittanceToSun * INV_FOUR_PI;
            result.transfer += weightedScattering;
            transmittanceToSegment *= segment.transmittance;
        }
    }

    // 지표면에 닿는다면, 직접 태양광의 지표 반사만 single 에 더한다.
    if (hitsGround && any(params.groundAlbedo > 0.0f)) {
        const float groundSunCosine = clamp((rMuS + D * nu) / atmosphere.groundRadius, -1.0f, 1.0f);
        if (groundSunCosine > 0.0f) {
            const float3 transmittanceToSun = SampleTransmittanceToTop(transmittanceLUT, linearClamp, atmosphere, params.transmittanceLUT, atmosphere.groundRadius, groundSunCosine);
            result.single += transmittanceToSegment * transmittanceToSun * groundSunCosine * params.groundAlbedo * INV_PI;
        }
    }
    return result;
}

groupshared float3 sharedSingle[AtmosphereMultipleScatteringDirectionCount];
groupshared float3 sharedTransfer[AtmosphereMultipleScatteringDirectionCount];

[RootSignature(MULTIPLE_SCATTERING_ROOT_SIGNATURE)]
[numthreads(AtmosphereMultipleScatteringDirectionCount, 1, 1)]
void CSMain(uint3 groupId : SV_GroupID, uint groupIndex : SV_GroupIndex) {
    const uint2 texelCoord = groupId.xy;
    // 같은 group 의 모든 thread 가 함께 반환하므로 아래 동기화에 참여하는 thread 가 갈리지 않는다.
    if (any(texelCoord >= multipleScatteringParams.lut.size)) {
        return;
    }

    const float2 rMu = MultipleScatteringLUTRMu(multipleScatteringParams.atmosphere, multipleScatteringParams.lut, texelCoord);

    // cos(eta) 와 방위각 (psi) 을 각각 8 구간으로 나눈 셀 중심 방향을 구한다.
    // 모든 방향이 같은 입체각을 대표한다.
    const uint gridSize = AtmosphereMultipleScatteringDirectionGridSize;
    const float2 xi = (float2(groupIndex / gridSize, groupIndex % gridSize) + 0.5f) / float(gridSize);
    const float3 direction = SampleSphereUniform(xi);

    // rMu 에서 direction 방향으로 등방성 방향광을 적분한다.
    const MultipleScatteringIntegrals result = IntegrateMultipleScatteringDirection(multipleScatteringParams, rMu.x, rMu.y, direction);
    sharedSingle[groupIndex] = result.single;
    sharedTransfer[groupIndex] = result.transfer;

    GroupMemoryBarrierWithGroupSync();

    // 모든 방향에 대해 적분한 결과를 thread group 내에서 합산한다.
    [unroll]
    for (uint offset = AtmosphereMultipleScatteringDirectionCount / 2; offset > 0; offset >>= 1) {
        if (groupIndex < offset) {
            sharedSingle[groupIndex] += sharedSingle[groupIndex + offset];
            sharedTransfer[groupIndex] += sharedTransfer[groupIndex + offset];
        }

        GroupMemoryBarrierWithGroupSync();
    }

    // thread group 내에서 합산한 결과를 1개의 thread 가 최종적으로 LUT 에 기록한다.
    if (groupIndex == 0) {
        const float dirCountRcp = 1.0f / float(AtmosphereMultipleScatteringDirectionCount);
        const float3 J0 = sharedSingle[0] * dirCountRcp;
        const float3 f_ms = sharedTransfer[0] * dirCountRcp;

        const float3 response = J0 / max(1.0f - f_ms, 1.0e-4f);
        outputMultipleScattering[texelCoord] = float4(response, 1.0f);
    }
}
