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

#include "Math/AABB.h"

BE_NAMESPACE_BEGIN

/// Accumulates bounds over a sequence of points without storing the points.
class AABBAccumulator {
public:
    AABBAccumulator() { Clear(); }

    void                Clear();
    void                AddPoint(const Vec3 &point);

                        /// Returns a cleared AABB if no points have been added.
    AABB                ToAABB() const;

private:
#if defined(ENABLE_SIMD4_INTRIN)
    simd4f              mins;
    simd4f              maxs;
#else
    AABB                bounds;
#endif
};

BE_FORCE_INLINE void AABBAccumulator::Clear() {
#if defined(ENABLE_SIMD4_INTRIN)
    mins = set1_ps(Math::BigNumber);
    maxs = set1_ps(-Math::BigNumber);
#else
    bounds.Clear();
#endif
}

BE_FORCE_INLINE void AABBAccumulator::AddPoint(const Vec3 &point) {
#if defined(ENABLE_SIMD4_INTRIN)
    const simd4f p = set_ps(point.x, point.y, point.z, 0.0f);
#if defined(HAVE_X86_SSE_INTRIN)
    // SSE keeps the second operand on equal or unordered comparisons, matching AABB::AddPoint.
    mins = min_ps(p, mins);
    maxs = max_ps(p, maxs);
#else
    mins = select_ps(mins, p, p < mins);
    maxs = select_ps(maxs, p, p > maxs);
#endif
#else
    bounds.AddPoint(point);
#endif
}

BE_FORCE_INLINE AABB AABBAccumulator::ToAABB() const {
#if defined(ENABLE_SIMD4_INTRIN)
    return AABB(Vec3(x_ps(mins), y_ps(mins), z_ps(mins)),
                Vec3(x_ps(maxs), y_ps(maxs), z_ps(maxs)));
#else
    return bounds;
#endif
}

BE_NAMESPACE_END
