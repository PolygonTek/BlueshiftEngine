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

#ifndef __TONE_MAPPING_INTEROP_H__
#define __TONE_MAPPING_INTEROP_H__

#include "../ShaderTypes.h"

namespace ToneMappingOperator {
    static const uint Linear = 0;
    static const uint Exponential = 1;
    static const uint Logarithmic = 2;
    static const uint DragoLogarithmic = 3;
    static const uint Reinhard = 4;
    static const uint ReinhardExtended = 5;
    static const uint FilmicALU = 6;
    static const uint FilmicACES = 7;
    static const uint FilmicUnreal3 = 8;
    static const uint FilmicUncharted2 = 9;
    static const uint FilmicGT = 10;
    static const uint GT7 = 11;
    static const uint PBRNeutral = 12;
    static const uint AgX = 13;
    static const uint AgXPunch = 14;
    static const uint ACESFitted = 15;
}

// GT7 원본이 SDR 흰색으로 가정한 휘도.
#define GT7_SDR_PAPER_WHITE_NITS 250.0f

struct GT7ToneMappingParams {
    float3 shoulder;               // Precomputed kA, kB, kC for the highlight curve.
    float linearEnd;
    float inputScale;              // Engine linear units to GT7's 100-nit units.
    float outputScale;             // GT7's 100-nit units to display-linear engine units.
    float peakIntensity;
    float inverseTargetIntensity;  // Reciprocal of the target's ICtCp intensity.
};

#ifdef __cplusplus
static_assert(sizeof(GT7ToneMappingParams) == 32, "GT7ToneMappingParams must match the HLSL constant-buffer layout");
#endif

#endif // __TONE_MAPPING_INTEROP_H__
