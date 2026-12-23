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

#include "Precompiled.h"
#include "RenderInternal.h"
#include "RenderUtils.h"

void FrameCascadedShadow::PrepareCasterCulling(const RenderFrameSettings &settings, const float *filterRadii, float viewMargin) {
    assert(cascadeCount > 0 && cascadeCount <= RenderFrameSettings::CSMCascadeMaxCount);

    // 월드 원점을 유지하므로 view plane 의 법선만 광원 축으로 변환하고 offset 은 그대로 둔다.
    for (BE1::Plane &plane : lightSpaceViewPlanes) {
        plane.normal = lightAxis.TransposedMulVec(plane.normal);
    }

    if (cascadeCount == 1) {
        return;
    }

    // CalcShadowMapCoverageMargin 과 동일하게 XY 에서 border 를 빼고 XYZ 모두 전환 폭만큼 줄인다.
    const float usableWidth = 1.0f - 2.0f * shaderData.normalizedBorder;
    const float innerWidth = 1.0f - 2.0f * settings.csmBlendFraction;
    const float fixedRadius = settings.shadowMapQuality == 0 ? 0.0f : 1.0f;

    // 회전해도 같은 중심 길이를 사용하고, 인접한 두 쌍에서 같은 cascade 의 계산 결과를 재사용한다.
    const auto calcCascadeScale = [](const CSMCascade &cascade) {
        return cascade.lightSpaceCenter.Length() + 2.0f * cascade.lightSpaceExtents[EngineAxis::Left];
    };
    float cascadeScale = calcCascadeScale(cascades[0]);
    for (uint32_t i = 0; i + 1 < cascadeCount; ++i) {
        const BE1::Vec3 &center = cascades[i].lightSpaceCenter;
        const BE1::Vec3 &extents = cascades[i].lightSpaceExtents;
        const CSMCascade &nextCascade = cascades[i + 1];
        const float nextCascadeScale = calcCascadeScale(nextCascade);

        // 두 투영의 좌표 크기에 비례해 CPU 평면 검사와 GPU 행렬 연산의 반올림 오차만큼 여유를 둔다.
        const float positionScale = BE1::Max(cascadeScale, nextCascadeScale);
        const float margin = BE1::Max(ON_EPSILON, 32.0f * FLT_EPSILON * positionScale);

        // i+1 에서도 참조할 수 있는 texel 은 남긴다. Q1/Q2 의 축별 최대 반경은 1, bilinear 비교에 1 texel 을 더한다.
        const float radius = settings.shadowMapQuality == 3 ? filterRadii[i + 1] : fixedRadius;
        const float sampleMargin = (radius + settings.csmReceiverNormalBias + 1.0f) * nextCascade.worldUnitsPerTexel + margin;
        CascadeOverlap &overlap = overlaps[i];
        overlap.halfWidth = extents[EngineAxis::Left] * usableWidth * innerWidth - sampleMargin;

        const float centerZ = center[EngineAxis::Forward];
        const float halfDepth = extents[EngineAxis::Forward] * innerWidth - margin;

        // 평면식 n·P <= offset 에 Z 경계를 대입하고 샘플링 여유를 반영해 caster 별로 XY 만 검사한다.
        for (int p = 0; p < 6; ++p) {
            const BE1::Plane &plane = lightSpaceViewPlanes[p];
            const BE1::Vec3 &n = plane.normal;

            // 광원 진행 방향에 대한 법선의 부호로 near/far 중 이 평면이 제한할 수 있는 경계를 선택한다.
            const float z = n[EngineAxis::Forward] < 0.0f ? centerZ - halfDepth : centerZ + halfDepth;
            const float padding = (BE1::Math::Abs(n[EngineAxis::Left]) + BE1::Math::Abs(n[EngineAxis::Up])) * sampleMargin;
            overlap.planeOffsets[p] = plane.offset - n[EngineAxis::Forward] * z + padding + viewMargin + margin;
        }

        cascadeScale = nextCascadeScale;
    }
}

// 이 caster 의 그림자를 받을 수 있는 모든 receiver 가 현재 cascade 의 단독 사용 영역 (다음 cascade 와의 blend 영역을 제외한) 안에 있으면 true 를 반환한다.
bool FrameCascadedShadow::IsShadowFullyCovered(uint32_t cascadeIndex, const BE1::Vec3 &casterCenter, const BE1::Vec3 &casterExtents) const {
    const BE1::Vec3 &cascadeCenter = cascades[cascadeIndex].lightSpaceCenter;
    const CascadeOverlap &overlap = overlaps[cascadeIndex];
    const float x = casterCenter[EngineAxis::Left];
    const float y = casterCenter[EngineAxis::Up];
    const float rx = casterExtents[EngineAxis::Left];
    const float ry = casterExtents[EngineAxis::Up];

    if (BE1::Math::Abs(x - cascadeCenter[EngineAxis::Left]) + rx >= overlap.halfWidth ||
        BE1::Math::Abs(y - cascadeCenter[EngineAxis::Up]) + ry >= overlap.halfWidth) {
        return false;
    }

    // XY 직사각형의 최소 평면 거리가 양수면 해당 Z 경계부터 바깥쪽 반공간까지 receiver 가 없다.
    // 양쪽 모두 view volume 밖임을 확인해야 이전 cascade 의 Z 범위에 완전히 포함된다.
    bool nearOutside = false;
    bool farOutside = false;
    for (int p = 0; p < 6; ++p) {
        const BE1::Vec3 &n = lightSpaceViewPlanes[p].normal;
        const float minXY = n[EngineAxis::Left] * x + n[EngineAxis::Up] * y - BE1::Math::Abs(n[EngineAxis::Left] * rx) - BE1::Math::Abs(n[EngineAxis::Up] * ry);

        if (minXY > overlap.planeOffsets[p]) {
            nearOutside |= n[EngineAxis::Forward] < 0.0f;
            farOutside |= n[EngineAxis::Forward] > 0.0f;
            if (nearOutside && farOutside) {
                return true;
            }
        }
    }
    return false;
}

bool FrameCascadedShadow::CullCasterForCascade(uint32_t cascadeIndex, const BE1::Vec3 &casterCenter, const BE1::Vec3 &casterExtents) const {
    const CSMCascade &cascade = cascades[cascadeIndex];
    return CullShadowCaster(lightSpaceViewPlanes, cascade.lightSpaceCenter, cascade.lightSpaceExtents, casterCenter, casterExtents);
}

uint8_t FrameCascadedShadow::FilterCasterCascadeMask(const BE1::AABB &casterWorldBounds, uint8_t cascadeMask) const {
    if (cascadeMask == 0 || casterWorldBounds.IsCleared()) {
        return 0;
    }

    // 광원 공간의 caster center & extents 를 구한다.
    const BE1::Vec3 center = casterWorldBounds.Center();
    const BE1::Vec3 extents = casterWorldBounds[1] - center;
    const BE1::Vec3 casterCenter = lightAxis.TransposedMulVec(center);
    const BE1::Vec3 casterExtents(extents.AbsDot(lightAxis[0]), extents.AbsDot(lightAxis[1]), extents.AbsDot(lightAxis[2]));

    for (uint32_t cascadeIndex = 0; cascadeIndex < cascadeCount; ++cascadeIndex) {
        const uint8_t cascadeBit = static_cast<uint8_t>(BIT(cascadeIndex));
        if ((cascadeMask & cascadeBit) == 0) {
            continue;
        }

        if (CullCasterForCascade(cascadeIndex, casterCenter, casterExtents)) {
            cascadeMask &= ~cascadeBit;
        }
    }

    // 원래 mask 에서 인접한 쌍을 구한다. i 를 제거해도 i 와 i+1 의 포함 관계는 변하지 않는다.
    // i 가 단독 사용 영역이면 셰이더의 첫 번째/두 번째 유효 cascade 검색 모두 i+1 까지 진행하지 않는다.
    const uint8_t pairs = cascadeMask & (cascadeMask >> 1);
    if (pairs != 0) {
        for (uint32_t i = 0; i + 1 < cascadeCount; ++i) {
            if ((pairs & BIT(i)) && IsShadowFullyCovered(i, casterCenter, casterExtents)) {
                cascadeMask &= ~BIT(i + 1);
            }
        }
    }
    return cascadeMask;
}

// Spot shadow 의 view-projection 행렬과 frustum 컬링 영역을 계산한다.
// 전방 거리를 reverse-Z depth 로 변환하는 투영 계수 (depthScale, depthBias) 를 리턴한다.
BE1::Vec2 FrameLight::CalcSpotShadowProjection(FrameLocalShadowView &shadowView) const {
    assert(type == RenderLight::Type::Spot);

    const uint32_t resolution = static_cast<uint32_t>(shadowView.tileRect.w);
    const uint32_t borderTexels = shadowView.borderTexels;
    assert(resolution > 2 * borderTexels);
    const uint32_t usableResolution = resolution - 2 * borderTexels;
    const float borderScale = static_cast<float>(resolution) / usableResolution;

    // Outer cone 을 감싸는 정사각 shadow 투영. Near 는 shadow 정밀도만 제어하며 조명 범위와 독립적이다.
    const BE1::Vec2 depthRange = GetLocalShadowDepthRange();
    const float zNear = depthRange.x;
    const float zFar = depthRange.y;
    const float left = zFar * spotTanOuterCone * borderScale;
    const float up = left;

    // 타일 전체에 렌더링하면 원래 조명 영역은 border 안쪽에 들어간다. Caster 컬링에도 확장된 영역을 사용한다.
    shadowView.frustum.SetOrigin(origin);
    shadowView.frustum.SetAxis(axis);
    shadowView.frustum.SetSize(zNear, zFar, left, up);
    shadowView.frustum.ToPlanes(shadowView.frustumPlanes);

    // Local shadow 는 카메라 projection policy 와 무관하게 near = 1, far = 0 의 유한 reverse-Z 를 사용한다.
    const float depthScale = -zNear / (zFar - zNear);
    const float depthBias = -zFar * depthScale;
#if 0
    // 아래 직접 계산과 동등한 참조 구현. SetFrustumRH 는 near 평면의 반폭/반높이를 받는다.
    ALIGN_AS32 BE1::Mat4 viewMatrix;
    SetViewMatrixFromEngineAxis(axis, origin, viewMatrix);

    const float nearScale = zNear / zFar;
    const float nearLeft = left * nearScale;
    const float nearUp = up * nearScale;

    ALIGN_AS32 BE1::Mat4 projMatrix;
    projMatrix.SetFrustumRH(-nearLeft, nearLeft, -nearUp, nearUp, zNear, zFar, false, true, false);
    shadowView.viewProjMatrix = projMatrix * viewMatrix;
#else
    const float xScale = zFar / left;
    const float yScale = zFar / up;
    const float distLeft = axis[EngineAxis::Left].Dot(origin);
    const float distUp = axis[EngineAxis::Up].Dot(origin);
    const float distForward = axis[EngineAxis::Forward].Dot(origin);

    // viewProjMatrix 를 직접 구성하여 별도의 view/projection 행렬 구성과 행렬 곱을 생략한다.
    shadowView.viewProjMatrix[0] = BE1::Vec4(axis[EngineAxis::Left] * -xScale, distLeft * xScale);
    shadowView.viewProjMatrix[1] = BE1::Vec4(axis[EngineAxis::Up] * yScale, -distUp * yScale);
    shadowView.viewProjMatrix[2] = BE1::Vec4(axis[EngineAxis::Forward] * depthScale, depthBias - distForward * depthScale);
    shadowView.viewProjMatrix[3] = BE1::Vec4(axis[EngineAxis::Forward], -distForward);
#endif
    return BE1::Vec2(depthScale, depthBias);
}

BE1::Vec2 FrameLight::GetLocalShadowDepthRange() const {
    assert(type == RenderLight::Type::Point || type == RenderLight::Type::Spot);

    const float zFar = range;
    const float zNear = BE1::Min(BE1::Max(this->zNear, RenderLight::MinLightSize), zFar * 0.5f);
    return BE1::Vec2(zNear, zFar);
}

// Point shadow 6 면의 view-projection 행렬과 frustum 컬링 영역을 계산한다.
BE1::Vec2 FrameLight::CalcPointShadowProjections(FrameLocalShadowView shadowViews[6]) const {
    assert(type == RenderLight::Type::Point);

    const uint32_t resolution = static_cast<uint32_t>(shadowViews[0].tileRect.w);
    const uint32_t borderTexels = shadowViews[0].borderTexels;
    assert(resolution > 2 * borderTexels);
    const uint32_t usableResolution = resolution - 2 * borderTexels;
    const float xyScale = static_cast<float>(usableResolution) / resolution;

    const BE1::Vec2 depthRange = GetLocalShadowDepthRange();
    const float zNear = depthRange.x;
    const float zFar = depthRange.y;
    const float halfSize = zFar / xyScale;
    const float depthScale = -zNear / (zFar - zNear);
    const float depthBias = -zFar * depthScale;

    for (uint32_t faceIndex = 0; faceIndex < 6; ++faceIndex) {
        FrameLocalShadowView &shadowView = shadowViews[faceIndex];
        assert(shadowView.faceIndex == faceIndex);
        assert(static_cast<uint32_t>(shadowView.tileRect.w) == resolution && shadowView.borderTexels == borderTexels);

        // 광원 회전과 무관하게 +X, -X, +Y, -Y, +Z, -Z 순서의 월드 축 6면을 사용한다.
        BE1::Mat3 faceAxis;
        CubeMapFaceToViewAxis(static_cast<RHI::CubemapFace>(faceIndex), faceAxis);

        // 90도 영역이 border 안쪽에 들어가도록 렌더링/컬링 frustum 을 함께 확장한다.
        shadowView.frustum.SetOrigin(origin);
        shadowView.frustum.SetAxis(faceAxis);
        shadowView.frustum.SetSize(zNear, zFar, halfSize, halfSize);
        shadowView.frustum.ToPlanes(shadowView.frustumPlanes);

#if 0
        ALIGN_AS32 BE1::Mat4 viewMatrix;
        SetViewMatrixFromEngineAxis(faceAxis, origin, viewMatrix);

        const float nearScale = zNear / zFar;
        const float nearHalfSize = halfSize * nearScale;

        ALIGN_AS32 BE1::Mat4 projMatrix;
        projMatrix.SetFrustumRH(-nearHalfSize, nearHalfSize, -nearHalfSize, nearHalfSize, zNear, zFar, false, true, false);
        shadowView.viewProjMatrix = projMatrix * viewMatrix;
#else
        const float distLeft = faceAxis[EngineAxis::Left].Dot(origin);
        const float distUp = faceAxis[EngineAxis::Up].Dot(origin);
        const float distForward = faceAxis[EngineAxis::Forward].Dot(origin);

        // 6면이 공유하는 투영 계수로 직접 구성한다. Z/W 는 near = 1, far = 0 이며 W 는 면의 전방 거리이다.
        shadowView.viewProjMatrix[0] = BE1::Vec4(faceAxis[EngineAxis::Left] * -xyScale, distLeft * xyScale);
        shadowView.viewProjMatrix[1] = BE1::Vec4(faceAxis[EngineAxis::Up] * xyScale, -distUp * xyScale);
        shadowView.viewProjMatrix[2] = BE1::Vec4(faceAxis[EngineAxis::Forward] * depthScale, depthBias - distForward * depthScale);
        shadowView.viewProjMatrix[3] = BE1::Vec4(faceAxis[EngineAxis::Forward], -distForward);
#endif
    }
    return BE1::Vec2(depthScale, depthBias);
}
