#ifndef __MULTIPLE_SCATTERING_LUT_HLSLI__
#define __MULTIPLE_SCATTERING_LUT_HLSLI__

#include "AtmosphereCommon.hlsli"

// r, mu_s 을 선형 매핑의 multiple scattering LUT 좌표로 변환한다.
// r = [R_g, R_a], mu_s = [-1, 1]
// U 는 지평선 방향에서 행성 바깥 방향으로 갈 수록 증가한다.
// V 는 지표면 위치에서 대기 상단 경계로 갈 수록 증가한다.
float2 MultipleScatteringLUTUV(AtmosphereCommonParams atmosphere, float2 sizeRcp, float r, float mu_s) {
    const float2 uv = saturate(float2(0.5f * mu_s + 0.5f, (r - atmosphere.groundRadius) * atmosphere.atmosphereHeightRcp));
    
    // 양 끝값이 첫 번째와 마지막 texel 의 중심에 대응하도록 좌표를 조정한다.
    return 0.5f * sizeRcp + uv * (1.0f - sizeRcp);
}

// 선형 매핑의 texel x, y 정수 좌표를 r, mu_s 으로 변환한다.
float2 MultipleScatteringLUTRMu(AtmosphereCommonParams atmosphere, MultipleScatteringLUTParams lut, uint2 texelCoord) {
    const float2 uv = float2(texelCoord) * lut.texelIndexScale;
    const float r = texelCoord.y == lut.size.y - 1 ? atmosphere.topRadius : lerp(atmosphere.groundRadius, atmosphere.topRadius, uv.y);
    const float mu_s = texelCoord.x == lut.size.x - 1 ? 1.0f : 2.0f * uv.x - 1.0f;
    return float2(r, mu_s);
}

// r 지점에서 mu_s 이 나타내는 방향으로 다중 산란용 등방성 응답을 조회한다.
float3 SampleMultipleScatteringResponse(Texture2D<float4> multipleScatteringLUT, SamplerState linearClamp, AtmosphereCommonParams atmosphere, float2 sizeRcp, float r, float mu_s) {
    const float2 uv = MultipleScatteringLUTUV(atmosphere, sizeRcp, r, mu_s);
    return multipleScatteringLUT.SampleLevel(linearClamp, uv, 0.0f).rgb;
}

#endif
