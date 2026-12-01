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

static const uint AtmosphereTransmittanceBlockSize = 8;

#ifdef __cplusplus
#include <cstddef>
static_assert(sizeof(AtmosphereParams) == 48, "Atmosphere constants must match HLSL");
static_assert(offsetof(AtmosphereParams, rayleighExtinctionCoeff) == 20, "Rayleigh layout must match HLSL");
static_assert(offsetof(AtmosphereParams, mieExtinctionCoeff) == 36, "Mie layout must match HLSL");
static_assert(sizeof(TransmittanceLUTParams) == 32, "LUT constants must match HLSL");
static_assert(offsetof(TransmittanceLUTParams, sampleCount) == 24, "LUT integration layout must match HLSL");
static_assert(sizeof(AtmosphereTransmittanceParams) == 80, "Generation root constants must match HLSL");
#endif

#endif
