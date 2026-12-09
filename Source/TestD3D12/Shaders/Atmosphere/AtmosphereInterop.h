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

    TransmittanceLUTParams transmittanceLut;
    MultipleScatteringLUTParams lut;
};

struct AtmosphereLightParams {
    float3 planetCenter;                // 월드 좌표.
    float kmPerUnit;                    // 월드 단위 하나에 해당하는 km.
    float groundRadius;                 // 대기 계산의 거리는 km 단위.
    float topRadius;
    float topHorizonDistance;
    uint transmittanceLutTextureIndex;  // 0 이면 surface/fog 태양광 보정과 LUT 조회를 생략한다.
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

    TransmittanceLUTParams transmittanceLut;
    SkyViewLUTParams skyViewLut;

    float viewRadius;                   // 관측 위치에서 행성 중심까지의 거리 (km).
    float sunZenithCosine;              // mu_s
    float sunZenithSine;                // sqrt(1 - mu_s^2)
    float horizonCosine;                // 관측 위치에서 지평선의 천정각의 코사인: mu_h
    float horizonAngle;                 // 관측 위치에서 지평선의 천정각: acos(mu_h)
    float horizonAngleRcp;
    float groundAngle;                  // 관측 위치에서 지평선 방향부터 행성 중심까지의 각도: pi - horizonAngle
    float groundAngleRcp;

    float2 multipleScatteringLutSizeRcp; // 조회에 필요한 크기 역수만 전달한다.
    uint multipleScatteringEnabled;     // 0 이면 MS 조회와 기여를 생략한다. 비교용 설정이며 MS LUT 는 재사용한다.
    float padding;
};

struct AtmosphereSkyRenderParams {
    AtmosphereSkyViewParams skyView;
    float3 planetUp;                    // 관측 위치의 행성 바깥쪽 월드 공간 단위 방향.
    float sunChordRadius;               // 태양의 각반경을 단위 구의 현 길이로 변환한 값: 2 * sin(sunAngularRadius / 2).
    float3 sunDirection;                // 태양을 향하는 월드 공간 단위 방향.
    float sunLuminanceScale;            // 조도를 균일한 태양 원반의 휘도로 변환하는 계수: 1 / (pi * sin(sunAngularRadius)^2). 원반을 그리지 않으면 0.
    float3 sunIlluminance;              // luminance 로 정규화한 선형 RGB 색 * 대기 밖 법선 illuminance (lux).
    float maxSceneLuminance;
};

static const uint AtmosphereTransmittanceBlockSize = 8;
static const uint AtmosphereMultipleScatteringDirectionGridSize = 8;
static const uint AtmosphereMultipleScatteringDirectionCount = AtmosphereMultipleScatteringDirectionGridSize * AtmosphereMultipleScatteringDirectionGridSize;
static const uint AtmosphereSkyViewBlockSize = 8;

#ifdef __cplusplus
static_assert(sizeof(AtmosphereCommonParams) == 80, "Atmosphere constants must match HLSL");
static_assert(sizeof(TransmittanceLUTParams) == 32, "LUT constants must match HLSL");
static_assert(sizeof(AtmosphereTransmittanceParams) == 112, "Generation uses 28 root constants");
static_assert(sizeof(MultipleScatteringLUTParams) == 32, "Multiple scattering LUT constants must match HLSL");
static_assert(sizeof(AtmosphereMultipleScatteringParams) == 176, "Multiple scattering constants must match HLSL");
static_assert(sizeof(AtmosphereLightParams) == 48, "Atmosphere light constants must match HLSL");
static_assert(sizeof(SkyViewLUTParams) == 32, "SkyView LUT constants must match HLSL");
static_assert(sizeof(AtmosphereSkyViewParams) == 208, "SkyView constants must match HLSL");
static_assert(sizeof(AtmosphereSkyRenderParams) == 256, "Sky drawing constants must fit one 256-byte allocation");
#endif

#endif
