#include "../ShaderInterop.h"
#include "IBLIntegration.hlsli"
#include "../Cubemap.hlsli"

#define COMMON_ROOT_SIGNATURE "RootFlags(0), " \
    "DescriptorTable(SRV(t0), UAV(u0)), " \
    "RootConstants(num32BitConstants=4, b0), " \
    "StaticSampler(s0, FILTER = FILTER_MIN_MAG_MIP_LINEAR, ADDRESSU = TEXTURE_ADDRESS_CLAMP, ADDRESSV = TEXTURE_ADDRESS_CLAMP, ADDRESSW = TEXTURE_ADDRESS_CLAMP)"

cbuffer GenLDSumGGXCB : register(b0) {
    GenLDSumGGXParams genLDSumGGXParams;
}

TextureCube<float4> radianceCubeMap : register(t0);
RWTexture2DArray<float4> outputLD : register(u0);
SamplerState linearClampSampler : register(s0);

float3 GetOutputDirection(uint3 outputCoord, uint2 outputSize) {
    const float2 uv = (float2(outputCoord.xy) + 0.5f) / float2(outputSize);
    return normalize(CubeMapFaceToDirection(outputCoord.z, uv));
}

float4 AccumulateGGXSamples(float3 N, uint firstSample, uint sampleStride) {
    const float linearRoughness = genLDSumGGXParams.roughness * genLDSumGGXParams.roughness;
    return AccumulateLD(N, linearRoughness, radianceCubeMap, linearClampSampler, (float)genLDSumGGXParams.radianceCubeMapSize, genLDSumGGXParams.minRadianceMipLevel, genLDSumGGXParams.sampleCount, firstSample, sampleStride);
}

[RootSignature(COMMON_ROOT_SIGNATURE)]
[numthreads(IBLIntegrationBlockSizeX, IBLIntegrationBlockSizeY, 1)]
void CSMain(uint3 outputCoord : SV_DispatchThreadID) {
    uint outputWidth;
    uint outputHeight;
    uint outputFaceCount;
    outputLD.GetDimensions(outputWidth, outputHeight, outputFaceCount);

    if (outputCoord.x >= outputWidth || outputCoord.y >= outputHeight || outputCoord.z >= min(outputFaceCount, 6u)) {
        return;
    }

    const float3 N = GetOutputDirection(outputCoord, uint2(outputWidth, outputHeight));
    float3 integratedLD;
    if (genLDSumGGXParams.roughness == 0.0f) {
        // Roughness 0 에서 LD 는 N 방향의 source radiance 와 같다. 출력 해상도가 더 낮을 때
        // mip 0 을 직접 sampling 하면 aliasing 이 발생하므로, 출력 texel footprint 이상을
        // 덮는 source mip 을 사용한다. 입출력 해상도가 같으면 mip 0 이 선택된다.
        // 한 번만 sampling 하므로 roughness 0 에서 특이점이 되는 GGX PDF 계산도 피할 수 있다.
        integratedLD = radianceCubeMap.SampleLevel(linearClampSampler, N, genLDSumGGXParams.minRadianceMipLevel).rgb;
    } else {
        const float4 sum = AccumulateGGXSamples(N, 0u, 1u);
        integratedLD = sum.rgb / sum.a;
    }

    outputLD[outputCoord] = float4(integratedLD, 1.0f);
}

static const uint GGXGroupSize = 64u;
groupshared float4 partialLD[GGXGroupSize];

[RootSignature(COMMON_ROOT_SIGNATURE)]
[numthreads(GGXGroupSize, 1, 1)]
void CSMainWave(uint3 outputCoord : SV_GroupID, uint groupIndex : SV_GroupIndex) {
    uint outputWidth;
    uint outputHeight;
    uint outputFaceCount;
    outputLD.GetDimensions(outputWidth, outputHeight, outputFaceCount);

    const float3 N = GetOutputDirection(outputCoord, uint2(outputWidth, outputHeight));
    float4 sum = AccumulateGGXSamples(N, groupIndex, GGXGroupSize);

    // 스레드 그룹이 여러 웨이브로 나뉘면 0번 스레드가 속한 웨이브에 각 스레드의 부분합을 모은다.
    const uint waveSize = WaveGetLaneCount();
    if (waveSize < GGXGroupSize) {
        partialLD[groupIndex] = sum;
        GroupMemoryBarrierWithGroupSync();

        if (!WaveActiveAnyTrue(groupIndex == 0u)) {
            return;
        }

        sum = 0.0f;
        for (uint i = WaveGetLaneIndex(); i < GGXGroupSize; i += waveSize) {
            sum += partialLD[i];
        }
    }

    sum = WaveActiveSum(sum);
    if (groupIndex == 0u) {
        outputLD[outputCoord] = float4(sum.rgb / sum.a, 1.0f);
    }
}
