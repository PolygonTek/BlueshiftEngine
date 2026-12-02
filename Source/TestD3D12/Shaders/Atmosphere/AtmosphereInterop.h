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

struct AtmosphereParams {
    float groundRadius;             // 지표면 반지름
    float topRadius;                // 대기를 포함한 반지름
    float atmosphereHeightRcp;      // 대기 높이 (두께) 의 역수
    float topHorizonDistance;       // 대기 경계끝에서 지표면 접점까지의 거리.

    float rayleighScaleHeightRcp;   // 1 / Rayleigh scale height.
    float3 rayleighExtinctionCoeff; // Rayleigh extinction coefficient == scattering coefficient.

    float mieScaleHeightRcp;        // 1 / Mie scale height.
    float3 mieExtinctionCoeff;      // Mie scattering coefficient / single scattering albedo.
};

struct TransmittanceLUTParams {
    uint2 size;
    float2 sizeRcp;
    float2 texelIndexScale;         // 1 / (size - 1), endpoints lie at texel centers.
    uint sampleCount;
    float sampleCountRcp;
};

struct AtmosphereTransmittanceParams {
    AtmosphereParams atmosphere;
    TransmittanceLUTParams lut;
};

struct SkyViewLUTParams {
    uint2 size;
    float2 sizeRcp;
    float2 texelIndexScale;         // 1 / (width - 1), 1 / (height / 2 - 1).
    uint sampleCount;
    float sampleCountRcp;
};

struct SkyViewParams {
    float radius;                   // 관측 위치에서 행성 중심까지의 거리.
    float sunZenithCosine;          // mu_s
    float sunZenithSine;            // sqrt(1 - mu_s^2)
    float horizonCosine;            // 관측 위치에서 지평선의 천정각의 코사인: mu_h
    float horizonAngle;             // 관측 위치에서 지평선의 천정각: acos(mu_h)
    float horizonAngleRcp;
    float groundAngle;              // 관측 위치에서 지평선 방향부터 행성 중심까지의 각도: pi - horizonAngle
    float groundAngleRcp;
};

struct AtmosphereSkyViewParams {
    AtmosphereTransmittanceParams transmittance;
    SkyViewLUTParams lut;
    SkyViewParams view;
    float3 mieScatteringCoeff;      // 기준 지표면에서의 Mie 산란 계수. 소멸 계수와 구분한다.
    float miePhaseG;
};

static const uint AtmosphereTransmittanceBlockSize = 8;
static const uint AtmosphereSkyViewBlockSize = 8;

#ifdef __cplusplus
static_assert(sizeof(AtmosphereParams) == 48, "Atmosphere constants must match HLSL");
static_assert(sizeof(TransmittanceLUTParams) == 32, "LUT constants must match HLSL");
static_assert(sizeof(AtmosphereTransmittanceParams) == 80, "Generation root constants must match HLSL");
static_assert(sizeof(SkyViewLUTParams) == 32, "SkyView LUT constants must match HLSL");
static_assert(sizeof(SkyViewParams) == 32, "SkyView observer constants must match HLSL");
static_assert(sizeof(AtmosphereSkyViewParams) == 160, "SkyView generation uses 40 root constants");
#endif

#endif
