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

struct AtmosphereCommonParams {
    float groundRadius;                 // 지표면 반지름
    float topRadius;                    // 대기를 포함한 반지름
    float atmosphereHeightRcp;          // 대기 높이 (두께) 의 역수
    float topHorizonDistance;           // 대기 경계끝에서 지평선 접점까지의 거리.

    float rayleighScaleHeightRcp;       // 1 / Rayleigh scale height.
    float3 rayleighBaseExtinctionCoeff; // 대표 파장별 지표면 (h = 0) 에서의 Rayleigh 기준 소멸 계수

    float mieScaleHeightRcp;            // 1 / Mie scale height.
    float3 mieBaseExtinctionCoeff;      // 대표 파장별 지표면 (h = 0) 에서의 Mie 기준 소멸 계수

    float ozoneLayerCenterHeight;       // 오존 최대 밀도 높이
    float3 ozoneBaseAbsorptionCoeff;    // 대표 파장별 오존층 중심의 최대 상대 밀도(1)에서의 기준 흡수 계수

    float ozoneLayerHalfWidthRcp;       // 오존 반두께 역수
    float3 padding;
};

struct TransmittanceLUTParams {
    uint2 size;
    float2 sizeRcp;
    float2 texelIndexScale;             // 1 / (size - 1), endpoints lie at texel centers.
    uint sampleCount;
    float sampleCountRcp;
};

struct AtmosphereTransmittanceParams {
    AtmosphereCommonParams atmosphere;
    TransmittanceLUTParams lut;
};

struct MultipleScatteringLUTParams {
    uint2 size;
    float2 sizeRcp;
    float2 texelIndexScale;             // 1 / (size - 1), endpoints lie at texel centers.
    uint sampleCount;                   // 주변 광선 하나의 경로 적분 구간 수. 구면 방향 샘플 수와 구분한다.
    float sampleCountRcp;
};

struct AtmosphereMultipleScatteringParams {
    AtmosphereCommonParams atmosphere;
    float3 mieBaseScatteringCoeff;      // 지표면 (h = 0) 에서의 Mie 기준 산란 계수. 소멸 계수와 구분한다.
    float padding0;
    float3 groundAlbedo;                // 대표 파장별 Lambertian 지표 반사율, 각 성분 [0, 1].
    float padding1;

    TransmittanceLUTParams transmittanceLUT;
    MultipleScatteringLUTParams lut;
};

struct AtmosphereLightParams {
    float3 planetCenter;                // 월드 좌표.
    float kmPerUnit;                    // 월드 단위 하나에 해당하는 km.
    float groundRadius;                 // 대기 계산의 거리는 km 단위.
    float topRadius;
    float topHorizonDistance;
    uint transmittanceLutTextureIndex;  // 0 이면 surface/fog 광원의 대기 투과율 보정과 LUT 조회를 생략한다.
    float2 transmittanceLutSizeRcp;
    float2 padding;
};

struct SkyViewLUTParams {
    uint2 size;
    float2 sizeRcp;
    float2 texelIndexScale;             // 1 / (width - 1), 1 / (height / 2 - 1).
    uint sampleCount;
    float sampleCountRcp;
};

struct AtmosphereSkyViewParams {
    AtmosphereCommonParams atmosphere;
    float3 mieBaseScatteringCoeff;      // 지표면 (h = 0) 에서의 Mie 기준 산란 계수. 소멸 계수와 구분한다.
    float miePhaseG;

    TransmittanceLUTParams transmittanceLUT;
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

static const uint AtmosphereSunIndex = 0;
static const uint AtmosphereMoonIndex = 1;
static const uint AtmosphereMaxLights = 2;

struct AtmosphereDiskLight {
    float3 direction;                   // 관측점에서 광원을 향하는 월드 공간 단위 방향.
    float chordRadius;                  // 단위 구에서 원반 각반경에 대응하는 현 길이.
    float3 illuminance;                 // 대기 밖 법선 RGB 조도 (lux).
    float luminanceScale;               // 2^diskExposureEV / (pi * sin(radius)^2). 원반을 생략하면 0.
};

struct AtmosphereSkyRenderParams {
    AtmosphereCommonParams atmosphere;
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

#ifdef __cplusplus
#include <cstddef>

static_assert(sizeof(AtmosphereCommonParams) == 80, "Atmosphere constants must match HLSL");
static_assert(sizeof(TransmittanceLUTParams) == 32, "LUT constants must match HLSL");
static_assert(sizeof(AtmosphereTransmittanceParams) == 112, "Generation uses 28 root constants");
static_assert(sizeof(MultipleScatteringLUTParams) == 32, "Multiple scattering LUT constants must match HLSL");
static_assert(sizeof(AtmosphereMultipleScatteringParams) == 176, "Multiple scattering constants must match HLSL");
static_assert(sizeof(AtmosphereLightParams) == 48, "Atmosphere light constants must match HLSL");
static_assert(sizeof(SkyViewLUTParams) == 32, "SkyView LUT constants must match HLSL");
static_assert(sizeof(AtmosphereSkyViewParams) == 224, "SkyView constants must match HLSL");
static_assert(sizeof(AtmosphereSkyRenderParams) == 256, "Sky drawing constants must fit one 256-byte allocation");
#endif

#endif
