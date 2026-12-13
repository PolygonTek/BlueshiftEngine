#ifndef __COMMON_HLSLI__
#define __COMMON_HLSLI__

#define FLT_EPSILON     1.192092896e-07 // Smallest positive number, such that 1.0 + FLT_EPSILON != 1.0
#define FLT_MIN         1.175494351e-38 // Minimum representable positive floating-point number
#define FLT_MAX         3.402823466e+38 // Maximum representable floating-point number
#define HALF_MAX        65504.0 // (2 - 2^-10) * 2^15
#define HALF_MAX_MINUS1 65472.0 // (2 - 2^-9) * 2^15

#define HALF_PI         1.5707963267948966192313216916398
#define PI              3.1415926535897932384626433832795
#define TWO_PI          6.283185307179586476925286766559
#define FOUR_PI         12.566370614359172953850573533118
#define INV_HALF_PI     0.63661977236758134307553505349004
#define INV_PI          0.31830988618379067153776752674503
#define INV_TWO_PI      0.15915494309189533576888376337251
#define INV_FOUR_PI     0.07957747154594766788444188168626
#define LN2             0.69314718056
#define SQRT2           1.41421356237309504880
#define INV_SQRT2       0.70710678118654752440
#define GOLDEN_RATIO    1.6180339887

#ifndef half
#define half min16float
#define half2 min16float2
#define half3 min16float3
#define half4 min16float4
#define half3x3 min16float3x3
#define half3x4 min16float3x4
#define half4x4 min16float4x4
#endif

// value^4
inline float Pow4(float value) {
    const float valueSquared = value * value;
    return valueSquared * valueSquared;
}

// value^5
inline float Pow5(float value) {
    const float valueSquared = value * value;
    return valueSquared * valueSquared * value;
}

// exp(x)-1 loses precision near zero.
inline float Expm1(float x) {
    return abs(x) < 0.05f ? x * (1.0f + x * (0.5f + x * (1.0f / 6.0f + x * (1.0f / 24.0f + x / 120.0f)))) : exp(x) - 1.0f;
}

inline float2 ComplexMul(float2 a, float2 b) {
    return float2(a.x * b.x - a.y * b.y, a.x * b.y + a.y * b.x);
}

inline float2 ComplexConj(float2 a) {
    return float2(a.x, -a.y);
}

#define ROOT_SIGNATURE_COMMON_STATIC_SAMPLERS "StaticSampler(s100, addressU = TEXTURE_ADDRESS_CLAMP, addressV = TEXTURE_ADDRESS_CLAMP, addressW = TEXTURE_ADDRESS_CLAMP, filter = FILTER_MIN_MAG_MIP_LINEAR)," \
    "StaticSampler(s101, addressU = TEXTURE_ADDRESS_WRAP, addressV = TEXTURE_ADDRESS_WRAP, addressW = TEXTURE_ADDRESS_WRAP, filter = FILTER_MIN_MAG_MIP_LINEAR)," \
    "StaticSampler(s102, addressU = TEXTURE_ADDRESS_MIRROR, addressV = TEXTURE_ADDRESS_MIRROR, addressW = TEXTURE_ADDRESS_MIRROR, filter = FILTER_MIN_MAG_MIP_LINEAR)," \
    "StaticSampler(s103, addressU = TEXTURE_ADDRESS_CLAMP, addressV = TEXTURE_ADDRESS_CLAMP, addressW = TEXTURE_ADDRESS_CLAMP, filter = FILTER_MIN_MAG_MIP_POINT)," \
    "StaticSampler(s104, addressU = TEXTURE_ADDRESS_WRAP, addressV = TEXTURE_ADDRESS_WRAP, addressW = TEXTURE_ADDRESS_WRAP, filter = FILTER_MIN_MAG_MIP_POINT)," \
    "StaticSampler(s105, addressU = TEXTURE_ADDRESS_MIRROR, addressV = TEXTURE_ADDRESS_MIRROR, addressW = TEXTURE_ADDRESS_MIRROR, filter = FILTER_MIN_MAG_MIP_POINT)," \
    "StaticSampler(s106, addressU = TEXTURE_ADDRESS_CLAMP, addressV = TEXTURE_ADDRESS_CLAMP, addressW = TEXTURE_ADDRESS_CLAMP, filter = FILTER_ANISOTROPIC, maxAnisotropy = 16)," \
    "StaticSampler(s107, addressU = TEXTURE_ADDRESS_WRAP, addressV = TEXTURE_ADDRESS_WRAP, addressW = TEXTURE_ADDRESS_WRAP, filter = FILTER_ANISOTROPIC, maxAnisotropy = 16)," \
    "StaticSampler(s108, addressU = TEXTURE_ADDRESS_MIRROR, addressV = TEXTURE_ADDRESS_MIRROR, addressW = TEXTURE_ADDRESS_MIRROR, filter = FILTER_ANISOTROPIC, maxAnisotropy = 16)," \
    "StaticSampler(s109, addressU = TEXTURE_ADDRESS_CLAMP, addressV = TEXTURE_ADDRESS_CLAMP, addressW = TEXTURE_ADDRESS_CLAMP, filter = FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT, comparisonFunc = COMPARISON_LESS_EQUAL)," \
    "StaticSampler(s110, addressU = TEXTURE_ADDRESS_CLAMP, addressV = TEXTURE_ADDRESS_CLAMP, addressW = TEXTURE_ADDRESS_CLAMP, filter = FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT, comparisonFunc = COMPARISON_GREATER_EQUAL)"

#define DECLARE_COMMON_STATIC_SAMPLERS \
    SamplerState linearClampSampler : register(s100); \
    SamplerState linearWrapSampler : register(s101); \
    SamplerState linearMirrorSampler : register(s102); \
    SamplerState pointClampSampler : register(s103); \
    SamplerState pointWrapSampler : register(s104); \
    SamplerState pointMirrorSampler : register(s105); \
    SamplerState anisoClampSampler : register(s106); \
    SamplerState anisoWrapSampler : register(s107); \
    SamplerState anisoMirrorSampler : register(s108); \
    SamplerComparisonState shadowComparisonLSampler : register(s109); \
    SamplerComparisonState shadowComparisonGSampler : register(s110);

// Interleaved gradient function from Jimenez 2014
// http://www.iryoku.com/next-generation-post-processing-in-call-of-duty-advanced-warfare
float InterleavedGradientNoise(uint2 pixelCoord) {
    float f = dot(float2(0.06711056, 0.00583715), pixelCoord);
    return frac(52.9829189 * frac(f));
}

// from https://github.com/GPUOpen-Effects/FidelityFX-Denoiser/blob/master/ffx-shadows-dnsr/ffx_denoiser_shadows_util.h
//  LANE TO 8x8 MAPPING
//  ===================
//  00 01 08 09 10 11 18 19 
//  02 03 0a 0b 12 13 1a 1b
//  04 05 0c 0d 14 15 1c 1d
//  06 07 0e 0f 16 17 1e 1f 
//  20 21 28 29 30 31 38 39 
//  22 23 2a 2b 32 33 3a 3b
//  24 25 2c 2d 34 35 3c 3d
//  26 27 2e 2f 36 37 3e 3f 
inline uint BitfieldExtract(uint src, uint off, uint bits) { uint mask = (1u << bits) - 1u; return (src >> off) & mask; } // ABfe
inline uint BitfieldInsert(uint src, uint ins, uint bits) { uint mask = (1u << bits) - 1u; return (ins & mask) | (src & (~mask)); } // ABfiM
inline uint2 RemapLane8x8(uint lane) {
    return uint2(BitfieldInsert(BitfieldExtract(lane, 2u, 3u), lane, 1u),
        BitfieldInsert(BitfieldExtract(lane, 3u, 3u),
        BitfieldExtract(lane, 1u, 2u), 2u));
}

inline float ComputeTextureLod(in uint2 textureSize, in float2 dFdx_uv, in float2 dFdy_uv, uint anisotropy = 0) {
    // Isotropic:
    if (anisotropy == 0) {
        return log2(max(length(dFdx_uv * textureSize), length(dFdy_uv * textureSize)));
    }

    // Anisotropic:
    dFdx_uv *= textureSize;
    dFdy_uv *= textureSize;
    float squaredLengthX = dot(dFdx_uv, dFdx_uv);
    float squaredLengthY = dot(dFdy_uv, dFdy_uv);
    float determinant = abs(dFdx_uv.x * dFdy_uv.y - dFdx_uv.y * dFdy_uv.x);
    float squaredLengthMajor = squaredLengthX > squaredLengthY ? squaredLengthX : squaredLengthY;
    float lengthMajor = sqrt(squaredLengthMajor);
    float ratioOfAnisotropy = squaredLengthMajor / determinant;
    float lengthMinor = 0;
    if (ratioOfAnisotropy > anisotropy) {
        // ratio is clamped - LOD is based on ratio (preserves area)
        lengthMinor = lengthMajor / anisotropy;
    } else {
        // ratio not clamped - LOD is based on area
        lengthMinor = determinant / lengthMajor;
    }
    return log2(lengthMinor);
}

// Image::DirectionToEquirectangularUV 와 같은 +Z 기준 파노라마 좌표. 극점의 방위각은 0 으로 둔다.
inline float2 DirectionToEquirectangularUVGrad(float3 dir, out float2 uvDx, out float2 uvDy) {
    const float phi = atan2(dir.y, all(dir.xy == 0.0f) ? 1.0f : dir.x);
    const float2 uv = float2(frac(0.125f - phi * INV_TWO_PI), acos(clamp(dir.z, -1.0f, 1.0f)) * INV_PI);

    // U 이음새에서는 짧은 쪽의 차이로 mip 을 선택한다.
    uvDx = ddx(uv);
    uvDy = ddy(uv);
    uvDx.x -= round(uvDx.x);
    uvDy.x -= round(uvDy.x);
    return uv;
}

inline float3 ReconstructPerspectiveViewPosition(float2 uv, float linearDepth, float4 uvToViewScaleBiasXY) {
    const float2 viewXY = uv * uvToViewScaleBiasXY.xy + uvToViewScaleBiasXY.zw;
    return float3(viewXY * linearDepth, -linearDepth);
}

inline float3 ReconstructOrthogonalViewPosition(float2 uv, float linearDepth, float4 uvToViewScaleBiasXY) {
    const float2 viewXY = uv * uvToViewScaleBiasXY.xy + uvToViewScaleBiasXY.zw;
    return float3(viewXY, -linearDepth);
}

// 좌상단 원점의 UV [0, 1] 과 linear depth 로 view-space position 을 복원한다.
// 뷰 공간에서 카메라 앞쪽의 z 값은 음수이므로, 양의 선형 깊이는 -view.z 로 표현한다.
inline float3 ReconstructViewPosition(float2 uv, float linearDepth, float4 uvToViewScaleBiasXY, bool orthogonal) {
    if (orthogonal) {
        return ReconstructOrthogonalViewPosition(uv, linearDepth, uvToViewScaleBiasXY);
    }
    return ReconstructPerspectiveViewPosition(uv, linearDepth, uvToViewScaleBiasXY);
}

inline float4 ProjectPerspectiveViewPosition(float3 viewPos, float4 projectionScaleBiasXY, float2 projectionScaleBiasZ) {
    const float clipW = -viewPos.z;
    return float4(viewPos.xy * projectionScaleBiasXY.xy + clipW * projectionScaleBiasXY.zw, projectionScaleBiasZ.x * viewPos.z + projectionScaleBiasZ.y, clipW);
}

inline float4 ProjectOrthogonalViewPosition(float3 viewPos, float4 projectionScaleBiasXY, float2 projectionScaleBiasZ) {
    return float4(viewPos.xy * projectionScaleBiasXY.xy + projectionScaleBiasXY.zw, projectionScaleBiasZ.x * viewPos.z + projectionScaleBiasZ.y, 1.0f);
}

// view-space position 을 perspective divide 전의 clip-space position 으로 변환한다.
// clip.z = view.z * projectionScaleBiasZ.x + projectionScaleBiasZ.y
inline float4 ProjectViewPosition(float3 viewPos, float4 projectionScaleBiasXY, float2 projectionScaleBiasZ, bool orthogonal) {
    if (orthogonal) {
        return ProjectOrthogonalViewPosition(viewPos, projectionScaleBiasXY, projectionScaleBiasZ);
    }
    return ProjectPerspectiveViewPosition(viewPos, projectionScaleBiasXY, projectionScaleBiasZ);
}

// clip-space position 을 좌상단 원점의 UV [0, 1] 와 device depth 로 변환한다.
inline float3 ClipPositionToScreenPosition(float4 clipPos) {
    const float3 ndc = clipPos.xyz / clipPos.w;
    const float2 uv = ndc.xy * float2(0.5f, -0.5f) + 0.5f;
    return float3(uv, ndc.z);
}

// Reconstructs world-space position from depth (ndcZ)
inline float3 ReconstructWorldPosition(float2 uv, float ndcZ, float4x4 invViewProjMatrix) {
    const float2 ndcXY = uv * float2(2.0, -2.0) + float2(-1.0, 1.0);
    const float4 ndc = float4(ndcXY, ndcZ, 1.0);
    float4 worldPos = mul(invViewProjMatrix, ndc);
    return worldPos.xyz / worldPos.w;
}

// 현재 UV 와 depth (ndcZ) 로 복원한 표면을 이전 프레임 카메라로 재투영해 depth 를 구한다.
inline float ReprojectDepthToPrevFrame(float2 uv, float ndcZ, float4x4 invViewProjMatrix, float4x4 prevViewProjMatrix) {
    const float3 worldPos = ReconstructWorldPosition(uv, ndcZ, invViewProjMatrix);
    const float4 prevClipPos = mul(prevViewProjMatrix, float4(worldPos, 1.0));
    return prevClipPos.z / prevClipPos.w;
}

// Perspective depth 를 linear depth 로 변환한다.
// projDepthA: projection matrix [2][2]
// projDepthB: projection matrix [2][3]
inline float LinearizePerspectiveDepth(float depth, float projDepthA, float projDepthB) {
    // depth = (A * viewZ + B) / (-viewZ)
    // viewZ = -B / (depth + A)
    // 오른손 뷰 공간에서 카메라 전방은 음의 Z 축이므로, -viewZ 를 양의 선형 깊이로 사용한다.
    // viewDistance = -viewZ = B / (depth + A)
    return projDepthB / (depth + projDepthA);
}

// Orthogonal depth 를 linear depth 로 변환한다.
// projDepthA: projection matrix [2][2]
// projDepthB: projection matrix [2][3]
inline float LinearizeOrthogonalDepth(float depth, float projDepthA, float projDepthB) {
    // depth = (A * viewZ + B) / 1
    // viewZ = (depth - B) / A
    // 오른손 뷰 공간에서 카메라 전방은 음의 Z 축이므로, -viewZ 를 양의 선형 깊이로 사용한다.
    // viewDistance = -viewZ = (B - depth) / A
    return (projDepthB - depth) / projDepthA;
}

// device depth 를 카메라 전방 축을 따르는 양의 linear view depth 로 변환한다.
// 작은 분모도 유효한 원거리 표면을 나타낼 수 있으므로 분모의 최솟값을 제한하지 않는다.
// 무한 원거리 투영의 배경은 무한 깊이가 될 수 있다. 호출부는 배경을 제외하거나,
// 위치 복원과 깊이 차이 계산 전에 무한 깊이를 별도로 처리해야 한다.
inline float ToLinearDepth(float depth, float2 projectionScaleBiasZ, bool orthogonal) {
    return orthogonal ?
        LinearizeOrthogonalDepth(depth, projectionScaleBiasZ.x, projectionScaleBiasZ.y) :
        LinearizePerspectiveDepth(depth, projectionScaleBiasZ.x, projectionScaleBiasZ.y);
}

// Returns a uniformly sampled direction on the unit sphere.
// xi must be in [0, 1)^2. PDF with respect to solid angle is 1 / (4 * PI).
inline float3 SampleSphereUniform(float2 xi) {
    const float cosTheta = 1.0f - 2.0f * xi.x;
    const float sinTheta = sqrt(1.0f - cosTheta * cosTheta);
    const float phi = TWO_PI * xi.y;

    float sinPhi;
    float cosPhi;
    sincos(phi, sinPhi, cosPhi);
    return float3(sinTheta * cosPhi, sinTheta * sinPhi, cosTheta);
}

// Returns a uniformly sampled direction on the unit hemisphere about local +Z.
// xi must be in [0, 1)^2. PDF with respect to solid angle is 1 / (2 * PI).
inline float3 SampleHemisphereUniform(float2 xi) {
    const float cosTheta = 1.0f - xi.x;
    const float sinTheta = sqrt(1.0f - cosTheta * cosTheta);
    const float phi = TWO_PI * xi.y;

    float sinPhi;
    float cosPhi;
    sincos(phi, sinPhi, cosPhi);
    return float3(sinTheta * cosPhi, sinTheta * sinPhi, cosTheta);
}

// Returns a cosine-weighted direction on the unit hemisphere about local +Z.
// xi must be in [0, 1)^2. PDF with respect to solid angle is cosTheta / PI.
inline float3 SampleHemisphereCosine(float2 xi) {
    const float cosTheta = sqrt(1.0f - xi.x);
    const float sinTheta = sqrt(xi.x);
    const float phi = TWO_PI * xi.y;

    float sinPhi;
    float cosPhi;
    sincos(phi, sinPhi, cosPhi);
    return float3(sinTheta * cosPhi, sinTheta * sinPhi, cosTheta);
}

#endif // __COMMON_HLSLI__
