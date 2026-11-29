#ifndef __STBN_HLSLI__
#define __STBN_HLSLI__

// NVIDIA STBN Scalar: 128x128 픽셀, 64개 시간 슬라이스의 R8_UNORM [0, 1] 샘플. Void-and-cluster 로 생성한다.
float ReadSTBNScalar(Texture2DArray<float4> stbnTexture, uint2 pixelCoord, uint frameIndex) {
    const int4 coord = int4(pixelCoord & 127u, frameIndex & 63u, 0);
    return stbnTexture.Load(coord).r;
}

// NVIDIA STBN Vec1: 128x128 픽셀, 64개 시간 슬라이스의 R8_UNORM [0, 1] 샘플. Simulated annealing 으로 생성한다.
float ReadSTBNVec1(Texture2DArray<float4> stbnTexture, uint2 pixelCoord, uint frameIndex) {
    const int4 coord = int4(pixelCoord & 127u, frameIndex & 63u, 0);
    return stbnTexture.Load(coord).r;
}

// NVIDIA STBN Vec2: 128x128 픽셀, 64개 시간 슬라이스의 RG8_UNORM [0, 1]^2 샘플.
float2 ReadSTBNVec2(Texture2DArray<float4> stbnTexture, uint2 pixelCoord, uint frameIndex) {
    const int4 coord = int4(pixelCoord & 127u, frameIndex & 63u, 0);
    return stbnTexture.Load(coord).rg;
}

// NVIDIA STBN Vec3: 128x128 픽셀, 64개 시간 슬라이스의 RGBA8_UNORM [0, 1]^3 샘플. A 는 사용하지 않는다.
float3 ReadSTBNVec3(Texture2DArray<float4> stbnTexture, uint2 pixelCoord, uint frameIndex) {
    const int4 coord = int4(pixelCoord & 127u, frameIndex & 63u, 0);
    return stbnTexture.Load(coord).rgb;
}

// NVIDIA STBNUnitVec1: 128x128 픽셀, 64개 시간 슬라이스의 R8_UNORM 부호 샘플. -1 또는 +1 로 복원한다.
float ReadSTBNUnitVec1(Texture2DArray<float4> stbnTexture, uint2 pixelCoord, uint frameIndex) {
    const int4 coord = int4(pixelCoord & 127u, frameIndex & 63u, 0);
    return stbnTexture.Load(coord).r * 2.0f - 1.0f;
}

// NVIDIA STBNUnitVec2: 128x128 픽셀, 64개 시간 슬라이스의 RG8_UNORM 방향 샘플.
// 필터링 없이 읽고 8비트 양자화로 생긴 길이 오차를 보정해 (cos, sin) 을 복원한다.
float2 ReadSTBNUnitVec2(Texture2DArray<float4> stbnTexture, uint2 pixelCoord, uint frameIndex) {
    const int4 coord = int4(pixelCoord & 127u, frameIndex & 63u, 0);
    return normalize(stbnTexture.Load(coord).rg * 2.0f - 1.0f);
}

// NVIDIA STBNUnitVec3: 128x128 픽셀, 64개 시간 슬라이스의 RGBA8_UNORM 구면 방향 샘플. A 는 사용하지 않는다.
// 8비트 양자화로 생긴 길이 오차를 보정해 단위 방향을 복원한다.
float3 ReadSTBNUnitVec3(Texture2DArray<float4> stbnTexture, uint2 pixelCoord, uint frameIndex) {
    const int4 coord = int4(pixelCoord & 127u, frameIndex & 63u, 0);
    return normalize(stbnTexture.Load(coord).rgb * 2.0f - 1.0f);
}

// NVIDIA STBNUnitVec3Cosine: 128x128 픽셀, 64개 시간 슬라이스의 RGBA8_UNORM cosine-weighted +Z 반구 방향 샘플.
// 8비트 양자화의 길이 오차를 보정한 로컬 단위 방향을 반환한다. TBN 변환은 호출부에서 수행한다.
// A 의 인코딩된 PDF 는 사용하지 않는다. 입체각 PDF 는 복원한 로컬 방향의 max(z, 0) / PI 로 계산한다.
float3 ReadSTBNUnitVec3Cosine(Texture2DArray<float4> stbnTexture, uint2 pixelCoord, uint frameIndex) {
    const int4 coord = int4(pixelCoord & 127u, frameIndex & 63u, 0);
    return normalize(stbnTexture.Load(coord).rgb * 2.0f - 1.0f);
}

#endif // __STBN_HLSLI__
