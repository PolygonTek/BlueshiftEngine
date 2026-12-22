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

#ifndef __MIP_GEN_INTEROP_H__
#define __MIP_GEN_INTEROP_H__

#include "../ShaderTypes.h"

static const uint GenMip2DBlockSizeX = 32;
static const uint GenMip2DBlockSizeY = 32;
static const uint GenMip3DBlockSizeX = 8;
static const uint GenMip3DBlockSizeY = 8;
static const uint GenMip3DBlockSizeZ = 8;

namespace MipGenFlag {
    static const uint PreserveCoverage = 1 << 0;
    static const uint SRGB = 1 << 1;
}

struct MipGenParams {
    uint3 dstSize;
    uint firstSlice;
    float3 dstSizeRcp;
    uint flags;
};

#endif // __MIP_GEN_INTEROP_H__
