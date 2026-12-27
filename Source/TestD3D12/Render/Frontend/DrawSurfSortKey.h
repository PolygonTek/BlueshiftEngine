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

#pragma once

#include <cstdint>
#include <cstring>
#include "Render/RenderInternal.h"

class DrawSurfSortKey {
public:
    DrawSurfSortKey() = delete;

    static uint64_t     BuildOpaque(const FrameSurf *frameSurf, const RHI::PipelineState *pso);
    static uint64_t     BuildShadow(const FrameSurf *frameSurf, const RHI::PipelineState *pso);
    static uint64_t     BuildDepth(const FrameSurf *frameSurf, const RHI::PipelineState *pso);
    static uint64_t     BuildTransparent(const FrameSurf *frameSurf);

private:
                        // float 값을 작은 수에서 큰 수 순으로 정렬할 수 있도록 uint32_t 값을 계산한다.
    static uint32_t     FloatToAscendingSortKey(float value);

                        // float 값을 큰 수에서 작은 수 순으로 정렬할 수 있도록 uint32_t 값을 계산한다.
    static uint32_t     FloatToDescendingSortKey(float value);
};

BE_INLINE uint32_t DrawSurfSortKey::FloatToAscendingSortKey(float value) {
    uint32_t bits;
    memcpy(&bits, &value, sizeof(bits));
    return (bits & 0x80000000u) ? ~bits : (bits ^ 0x80000000u);
}

BE_INLINE uint32_t DrawSurfSortKey::FloatToDescendingSortKey(float value) {
    return FloatToAscendingSortKey(value) ^ 0xFFFFFFFFu;
}

BE_INLINE uint64_t DrawSurfSortKey::BuildOpaque(const FrameSurf *frameSurf, const RHI::PipelineState *pso) {
    //--------------------------------------------------------------
    // 0xFFFF000000000000 (16비트, 0~65535)  : PSO sort ID
    // 0x0000FFFF00000000 (16비트, 0~65535)  : subMesh index
    // 0x00000000F0000000 ( 4비트, 0~15)     : LOD level
    // 0x000000000FFFF000 (16비트, 0~65535)  : shader material index
    // 0x0000000000000FFF (12비트, 0~4095)   : rough view depth
    //--------------------------------------------------------------
    const uint64_t psoSortId = pso ? (pso->sortId & 0xFFFF) : 0;
    const uint64_t subMeshIndex = frameSurf->subMesh ? (frameSurf->subMesh->GetID() & 0xFFFF) : 0;
    const uint64_t lodLevel = frameSurf->lodLevel & 0xF;
    const uint64_t shaderMaterialIndex = frameSurf->shaderMaterialIndex & 0xFFFF;
    const uint64_t roughDepth = (FloatToDescendingSortKey(frameSurf->viewZ) >> 20) & 0xFFF;

    return (psoSortId << 48) | (subMeshIndex << 32) | (lodLevel << 28) | (shaderMaterialIndex << 12) | roughDepth;
}

BE_INLINE uint64_t DrawSurfSortKey::BuildShadow(const FrameSurf *frameSurf, const RHI::PipelineState *pso) {
    // PSO (24) | SubMesh (32) | LOD (8)
    const uint64_t psoSortId = pso ? (pso->sortId & 0xFFFFFFu) : 0;
    const uint64_t subMeshIndex = frameSurf->subMesh ? static_cast<uint32_t>(frameSurf->subMesh->GetID()) : 0;

    return (psoSortId << 40) | (subMeshIndex << 8) | frameSurf->lodLevel;
}

BE_INLINE uint64_t DrawSurfSortKey::BuildDepth(const FrameSurf *frameSurf, const RHI::PipelineState *pso) {
    const uint64_t depthKey = FloatToDescendingSortKey(frameSurf->viewZ);
    const uint32_t flags = frameSurf->baseFeatureSet.flags;

    if (flags & ShaderFeatureSet::AlphaTestMask) {
        // Alpha-test bucket (1 bit), shader material index (31 bits), near-to-far depth (32 bits).
        const uint64_t shaderMaterialIndex = frameSurf->shaderMaterialIndex & 0x7FFFFFFFu;
        return (1ull << 63) | (shaderMaterialIndex << 32) | depthKey;
    }

    // 깊이 상위 12비트로 front-to-back 순서를 유지하고, 버킷 안에서 인스턴싱 가능한 표면을 모은다.
    // Alpha test (1) | Depth bucket (12) | PSO (13) | SubMesh (11) | LOD (7) | Fine depth (20)
    static_assert(SubMesh::MaxLODLevel <= 0x7F);
    const uint64_t depthBucket = depthKey >> 20;
    const uint64_t psoSortId = pso ? (pso->sortId & 0x1FFFu) : 0;
    const uint64_t subMeshIndex = frameSurf->subMesh->GetID() & 0x7FFu;
    const uint64_t lodLevel = frameSurf->lodLevel;
    const uint64_t fineDepth = depthKey & 0xFFFFFu;
    return (depthBucket << 51) | (psoSortId << 38) | (subMeshIndex << 27) | (lodLevel << 20) | fineDepth;
}

BE_INLINE uint64_t DrawSurfSortKey::BuildTransparent(const FrameSurf *frameSurf) {
    // viewZ 는 전방이 음수를 나타내므로, 먼 물체에서 가까운 물체 순으로 정렬하도록 한다.
    return FloatToAscendingSortKey(frameSurf->viewZ);
}
