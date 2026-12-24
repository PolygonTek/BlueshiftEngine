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

#ifndef __ATMOSPHERE_INTEROP_H__
#define __ATMOSPHERE_INTEROP_H__

#include "../ShaderTypes.h"

// 행성의 크기와 대기 매질의 광학 특성 설정.
struct AtmosphereCommonParams {
    float groundRadius;                 // 행성 반지름
    float topRadius;                    // 대기를 포함한 반지름
    float atmosphereHeightRcp;          // 대기 높이 (두께) 의 역수
    float topHorizonDistance;           // 대기 최상단에서 지표면의 접점까지의 거리.

    float rayleighScaleHeightRcp;       // 1 / Rayleigh scale height.
    float3 rayleighBaseExtinctionCoeff; // 대표 파장별 지표면 (h = 0) 에서의 Rayleigh 기준 소멸 계수

    float mieScaleHeightRcp;            // 1 / Mie scale height.
    float3 mieBaseExtinctionCoeff;      // 대표 파장별 지표면 (h = 0) 에서의 Mie 기준 소멸 계수

    float ozoneLayerCenterHeight;       // 오존 최대 밀도 높이
    float3 ozoneBaseAbsorptionCoeff;    // 대표 파장별 오존층 중심의 최대 상대 밀도(1)에서의 기준 흡수 계수

    float ozoneLayerHalfWidthRcp;       // 오존 반두께 역수
    float3 mieBaseScatteringCoeff;      // 지표면 (h = 0) 에서의 Mie 기준 산란 계수. 소멸 계수와 구분한다.
};

// 대기 투과율 LUT 의 해상도와 적분 설정.
struct TransmittanceLUTParams {
    uint2 size;
    float2 sizeRcp;
    float2 texelIndexScale;             // 1 / (size - 1), endpoints lie at texel centers.
    uint sampleCount;
    float sampleCountRcp;
};

// 대기 투과율 LUT 생성에 필요한 상수.
struct TransmittanceParams {
    AtmosphereCommonParams atmosphere;
    TransmittanceLUTParams lut;
};

// 다중 산란 LUT 의 해상도와 적분 설정.
struct MultipleScatteringLUTParams {
    uint2 size;
    float2 texelIndexScale;             // 1 / (size - 1), endpoints lie at texel centers.
    uint sampleCount;                   // 주변 광선 하나의 경로 적분 구간 수. 구면 방향 샘플 수와 구분한다.
    float sampleCountRcp;
};

// 다중 산란 LUT 생성에 필요한 상수.
struct MultipleScatteringParams {
    AtmosphereCommonParams atmosphere;
    float3 groundAlbedo;                // 대표 파장별 Lambertian 지표 반사율, 각 성분 [0, 1].
    float padding;

    MultipleScatteringLUTParams lut;
    float2 transmittanceLutSizeRcp;     // 투과율 조회에는 LUT 크기의 역수만 필요하다.
};

// 광원 방향의 대기 투과율 조회에 필요한 상수.
struct LightTransmittanceParams {
    float3 planetCenter;                // 행성의 중심 월드 좌표.
    float kmPerUnit;
    float groundRadius;                 // 행성 반지름 (km)
    float topRadius;                    // 대기 경계 반지름 (km)
    float topHorizonDistance;           // 대기 경계에서 지평선까지의 거리 (km)
    uint transmittanceLutTextureIndex;  // 0 이면 surface/fog 광원의 대기 투과율 보정과 LUT 조회를 생략한다.
    float2 transmittanceLutSizeRcp;
    float2 padding;
};

// SkyView LUT 의 해상도와 적분 설정.
struct SkyViewLUTParams {
    uint2 size;
    float2 sizeRcp;
    float2 texelIndexScale;             // 1 / (width - 1), 1 / (height / 2 - 1).
    uint sampleCountMin;
    uint sampleCountMax;
};

// 광원별 SkyView LUT 생성에 필요한 상수.
struct SkyViewParams {
    AtmosphereCommonParams atmosphere;
    float2 transmittanceLutSizeRcp;     // 투과율 조회에는 LUT 크기의 역수만 필요하다.
    float miePhaseG;
    float distanceToSampleCountMaxRcp;  // 적분 구간 길이를 샘플 수로 변환할 때 사용 (1/km).

    SkyViewLUTParams skyViewLUT;

    float viewRadius;                   // 관측 위치에서 행성 중심까지의 거리 (km).
    float lightZenithCosine;            // 카메라 위치의 수평면에 대한 광원 방향 벡터의 수직 성분 (mu_s).
    float lightZenithSine;              // 카메라 위치의 수평면에 투영한 광원 방향 벡터의 길이 (sqrt(1 - mu_s^2)).
    float horizonCosine;                // 적분 시작점 (관측점 또는 대기 진입점) 에서의 지평선까지의 천정각 코사인.
    float horizonAngle;                 // acos(horizonCosine)
    float skyAngleRcp;
    float groundAngle;                  // 적분 시작점에서 지평선 방향부터 행성 중심까지의 각도: pi - horizonAngle
    float groundAngleRcp;

    float2 msLutSizeRcp;                // 조회에 필요한 크기 역수만 전달한다.
    uint msEnabled;                     // 0 이면 MS 조회와 기여를 생략한다. 단일 산란 경로는 MS LUT 에 의존하지 않는다.
    float skyAngle;                     // 바깥쪽 반구를 압축한 후 SkyView 상단 절반에 할당한 각도.
    float3 groundAlbedo;                // 대표 파장별 Lambertian 지표 반사율, 각 성분 [0, 1].
    float outwardAngleScale;            // 카메라 고도에 따른 천정각 0..pi/2 구간의 배율. 대기 바깥에서는 0.
};

namespace AtmosphereLightIndex {
    static const uint Sun = 0;
    static const uint Moon = 1;
}

static const uint AtmosphereMaxLights = 2;

// 카메라별 AP 시작 거리와 LUT 조회 정보.
struct AerialPerspectiveSamplingParams {
    uint textureIndex;                  // 현재 카메라에서 사용할 LUT 가 없으면 0.
    uint sliceCount;                    // Aerial Perspective LUT 의 구간 수.
    float sliceDistanceScaleRcp;        // 첫 구간 길이의 역수 (1/월드 단위).
    float startDistance;                // 카메라 기준 AP 시작 거리 (월드 단위). 직접 적분 시 가장 가까운 대기 경계까지의 거리 이상.
};

// AP 적분에 사용하는 광원별 방향, 조도 및 산란 설정.
struct AerialPerspectiveLight {
    float3 direction;                   // 관측점에서 광원을 향하는 월드 공간 단위 방향.
    float rMuS;                         // viewRadius * dot(planetUp, direction).
    float3 illuminance;                 // 대기 밖 법선 RGB 조도 (lux).
    uint msEnabled;
};

// AP LUT 생성과 직접 적분에서 공유하는 대기, 관측점 및 광원 정보.
struct AerialPerspectiveCommonParams {
    AtmosphereCommonParams atmosphere;
    float miePhaseG;
    float3 padding;
    float2 transmittanceLutSizeRcp;
    float2 msLutSizeRcp;

    float3 planetUp;
    float viewRadius;                   // 관측 위치에서 행성 중심까지의 거리 (km).
    AerialPerspectiveLight lights[AtmosphereMaxLights];
};

// AP LUT의 해상도와 슬라이스별 적분 설정.
struct AerialPerspectiveLUTParams {
    uint packedSize;                    // 생성 상수를 256 바이트로 유지하기 위해 너비와 높이를 하위/상위 16 비트에 저장한다.
    float sliceDistanceScale;           // 시작점에서 경계 i 까지의 거리 (km) = i^2 * sliceDistanceScale.
    uint sliceCount;                    // 텍스처 깊이는 시작 경계를 포함해 sliceCount + 1.
    uint samplesPerSlice;
};

// 카메라별 AP LUT 생성에 필요한 상수.
struct AerialPerspectiveParams {
    AerialPerspectiveCommonParams common;

    float3 rayDir00;                    // jitter 를 제외한 첫 texel 중심의 월드 공간 시선. 정규화 전의 값이다.
    float horizonDistance;              // 관측점에서 지평선 접점까지의 거리 (km).
    float3 rayStepX;                    // 오른쪽으로 한 texel 이동할 때의 시선 변화량.
    float startDistanceKm;              // 카메라 기준 AP 시작 거리 (km).
    float3 rayStepY;                    // 아래쪽으로 한 texel 이동할 때의 시선 변화량.
    uint lightMask;

    AerialPerspectiveLUTParams lut;
};

// 프레임의 ByteAddressBuffer 에서 카메라별로 읽는 직접 적분 상수.
struct AerialPerspectiveRayMarchingParams {
    AerialPerspectiveCommonParams common;

    uint lightMask;
    float startDistanceKm;
    uint transmittanceLutTextureIndex;
    uint msLutTextureIndex;
    float kmPerUnit;
    uint sampleCountMin;
    uint sampleCountMax;
    float distanceToSampleCountMaxRcp;  // 적분 구간 길이를 샘플 수로 변환할 때 사용 (1/km).
};

static const uint AerialPerspectiveInvalidOffset = 0xffffffffu;

// 하늘에 그릴 천체 원반의 방향, 크기 및 밝기.
struct AtmosphereDiskLight {
    float3 direction;                   // 관측점에서 광원을 향하는 월드 공간 단위 방향.
    float chordRadius;                  // 단위 구에서 원반 각반경에 대응하는 현 길이.
    float3 illuminance;                 // 대기 밖 법선 RGB 조도 (lux).
    float illuminanceToLuminanceScale;  // 2^diskExposureEV / (pi * sin(radius)^2). 원반을 생략하면 0.
};

// 대기 산란광과 천체 원반, 밤하늘을 합성하는 데 필요한 상수.
struct SkyRenderParams {
    float groundRadius;
    float topRadius;
    float topHorizonDistance;
    float padding0;
    float2 skyHorizonFadeSin;           // 수평선 아래로 연장한 하늘의 페이드 시작/끝 사인값. (0, 0) 이면 비활성.
    float2 padding1;
    float2 transmittanceLutSizeRcp;     // 투과율 조회에는 LUT 크기의 역수만 필요하다.
    float nightSkyLuminanceScale;       // 0 이면 밤하늘을 생략한다.
    float outwardAngleScale;
    float2 skyViewSizeRcp;              // 두 천체의 SkyView 는 같은 해상도와 관측점을 사용한다.
    float horizonCosine;                // 적분 시작점에서의 지평선까지의 천정각 코사인.
    float horizonAngle;
    float skyAngleRcp;
    float groundAngleRcp;
    float viewRadius;                   // 관측 위치에서 행성 중심까지의 거리 (km).
    float maxSceneLuminance;
    float3 planetUp;                    // 관측 위치의 행성 바깥쪽 월드 공간 단위 방향.
    uint lightMask;
    AtmosphereDiskLight diskLights[AtmosphereMaxLights];
    row_major float3x4 nightSkyWorldToLocalMatrix;
};

static const uint AtmosphereTransmittanceBlockSize = 8;
static const uint AtmosphereMultipleScatteringDirectionGridSize = 8;
static const uint AtmosphereMultipleScatteringDirectionCount = AtmosphereMultipleScatteringDirectionGridSize * AtmosphereMultipleScatteringDirectionGridSize;
static const uint AtmosphereSkyViewBlockSize = 8;
static const uint AtmosphereAerialPerspectiveBlockSize = 4;

#ifdef __cplusplus
#include <cstddef>

static_assert(sizeof(AtmosphereCommonParams) == 80, "Atmosphere constants must match HLSL");
static_assert(offsetof(AtmosphereCommonParams, mieBaseScatteringCoeff) == 68, "Mie scattering must share the last register with ozoneLayerHalfWidthRcp");
static_assert(sizeof(TransmittanceLUTParams) == 32, "Transmittance LUT constants must match HLSL");
static_assert(sizeof(TransmittanceParams) == 112, "Transmittance LUT generation uses 28 root constants");
static_assert(sizeof(LightTransmittanceParams) == 48, "Atmosphere light transmittance constants must match HLSL");
static_assert(sizeof(MultipleScatteringLUTParams) == 24, "Multiple scattering LUT constants must match HLSL");
static_assert(sizeof(MultipleScatteringParams) == 128, "Multiple scattering constants must match HLSL");
static_assert(offsetof(MultipleScatteringParams, transmittanceLutSizeRcp) == 120, "Transmittance LUT size reciprocal must share the last register with the sampling parameters");
static_assert(sizeof(SkyViewLUTParams) == 32, "SkyView LUT constants must match HLSL");
static_assert(sizeof(SkyViewParams) == 192, "SkyView constants must match HLSL");
static_assert(offsetof(SkyViewParams, skyViewLUT) == 96, "SkyView LUT settings must start at register 6");
static_assert(sizeof(AerialPerspectiveSamplingParams) == 16, "Aerial perspective sampling constants must match HLSL");
static_assert(sizeof(AerialPerspectiveLight) == 32, "Aerial perspective light constants must match HLSL");
static_assert(sizeof(AerialPerspectiveCommonParams) == 192, "Shared aerial perspective constants must match HLSL");
static_assert(offsetof(AerialPerspectiveCommonParams, lights) == 128, "AP light array offset must match both the cbuffer and ByteAddressBuffer layouts");
static_assert(sizeof(AerialPerspectiveLUTParams) == 16, "Aerial perspective LUT settings must occupy one register");
static_assert(sizeof(AerialPerspectiveParams) == 256, "Aerial perspective LUT constants must fit one 256-byte allocation");
static_assert(sizeof(AerialPerspectiveRayMarchingParams) == 224, "Ray marching table stride must match HLSL");
static_assert(sizeof(AtmosphereDiskLight) == 32, "Sky disk light array stride must match HLSL");
static_assert(sizeof(SkyRenderParams) == 208, "Sky drawing constants must match HLSL and fit one 256-byte allocation");
#endif

#endif
