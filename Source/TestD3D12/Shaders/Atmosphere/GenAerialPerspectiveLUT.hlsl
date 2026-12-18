#include "AerialPerspectiveLUT.hlsli"
#include "AerialPerspective.hlsli"

#define AERIAL_PERSPECTIVE_ROOT_SIGNATURE "RootFlags(0), " \
    "DescriptorTable(SRV(t0, numDescriptors=2), UAV(u0)), " \
    "CBV(b0), " \
    "StaticSampler(s0, addressU=TEXTURE_ADDRESS_CLAMP, addressV=TEXTURE_ADDRESS_CLAMP, addressW=TEXTURE_ADDRESS_CLAMP, filter=FILTER_MIN_MAG_MIP_LINEAR)"

cbuffer AtmosphereAerialPerspectiveCB : register(b0) {
    AerialPerspectiveParams apParams;
}

Texture2D<float4> transmittanceLUT : register(t0);
Texture2D<float4> multipleScatteringLUT : register(t1);
RWTexture3D<float4> outputAerialPerspective : register(u0);
SamplerState linearClamp : register(s0);

// 지표에서 적분을 일찍 끊으면 지평선 부근의 보간에 짧은 광선이 섞인다.
// 접점 전에는 끝점이 지표에 놓이도록, 접점 이후에는 지평선에 접하도록 시선을 들어 올린다.
void AdjustRayForGround(float distanceKm, inout float3 viewDir, inout float mu) {
    const float horizon = apParams.horizonDistance;
    const float minMu = distanceKm < horizon
        ? -(horizon * horizon + distanceKm * distanceKm) / (2.0f * apParams.common.viewRadius * distanceKm)
        : -horizon / apParams.common.viewRadius;

    if (mu < minMu) {
        // 방위각은 유지한다. 수직으로 내려다볼 때만 임의의 접선 방향을 선택한다.
        float3 horizontal = viewDir - mu * apParams.common.planetUp;
        if (dot(horizontal, horizontal) < 1.0e-12f) {
            const float3 axis = abs(apParams.common.planetUp.z) < 0.9f ? float3(0, 0, 1) : float3(1, 0, 0);
            horizontal = cross(apParams.common.planetUp, axis);
        }
        mu = minMu;
        viewDir = normalize(horizontal) * sqrt(saturate(1.0f - mu * mu)) + mu * apParams.common.planetUp;
    }
}

[RootSignature(AERIAL_PERSPECTIVE_ROOT_SIGNATURE)]
[numthreads(AtmosphereAerialPerspectiveBlockSize, AtmosphereAerialPerspectiveBlockSize, AtmosphereAerialPerspectiveBlockSize)]
void CSMain(uint3 id : SV_DispatchThreadID) {
    const uint2 size = uint2(apParams.lut.packedSize & 0xffffu, apParams.lut.packedSize >> 16);
    if (any(id.xy >= size) || id.z >= apParams.lut.sliceCount) {
        return;
    }

    // 각 스레드는 한 경계까지 독립적으로 적분하며, 첫 스레드가 AP 시작 경계도 기록한다.
    if (id.z == 0) {
        outputAerialPerspective[id] = AerialPerspectiveIdentity;
    }

    const uint slice = id.z + 1;
    const float distanceKm = AerialPerspectiveSliceDistance(slice, apParams.startDistanceKm, apParams.lut.sliceDistanceScale);
    float3 viewDir = normalize(apParams.rayDir00 + float(id.x) * apParams.rayStepX + float(id.y) * apParams.rayStepY);
    float mu = clamp(dot(apParams.common.planetUp, viewDir), -1.0f, 1.0f);
    AdjustRayForGround(distanceKm, viewDir, mu);

    // 이미 지표에 맞춰 시선을 보정했으므로 접점에서 다시 자르지 않는다.
    const AerialPerspectiveRay ray = MakeAerialPerspectiveRay(apParams.common, mu, apParams.startDistanceKm, distanceKm, false);
    float4 result = AerialPerspectiveIdentity;
    if (ray.endDistance > ray.startDistance) {
        result = IntegrateAerialPerspective(transmittanceLUT, multipleScatteringLUT, linearClamp, apParams.common, apParams.lightMask, viewDir, ray, slice * apParams.lut.samplesPerSlice);
    }
    outputAerialPerspective[uint3(id.xy, slice)] = result;
}
