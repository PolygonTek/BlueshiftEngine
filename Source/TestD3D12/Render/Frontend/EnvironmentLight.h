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

class ProbeBakeSystem;
class RenderWorld;
class Texture;

namespace RHI {
    class Buffer;
}

class EnvironmentLight {
    friend class ProbeBakeSystem;
    friend class RenderWorld;

public:
    struct BakeSettings {
        BE1::Vec3                   captureOrigin = BE1::Vec3::origin;  ///< 하늘을 캡처할 월드 위치.

        bool                        HasSameCaptureSettings(const BakeSettings &rhs) const { return captureOrigin == rhs.captureOrigin; }
    };

    struct Desc {
        BE1::Mat3                   axis = BE1::Mat3::identity;         ///< Environment orientation in world space
        BE1::Color3                 linearColor = BE1::Color3::white;   ///< Linear RGB environment tint in [0, 1]
        float                       intensity = 1.0f;
        bool                        enabled = true;                     ///< Disabling preserves lighting settings and baked lighting resources.
        SharedPtr<Texture>          radianceCubeMap;                    ///< Optional source radiance cubemap. When null, the RenderWorld sky is captured.
        BakeSettings                bakeSettings;                       ///< 월드 하늘을 캡처할 때만 사용한다. 외부 큐브맵에는 적용하지 않는다.
    };

    EnvironmentLight() = default;
    ~EnvironmentLight() = default;

    const Desc &                    GetDesc() const { return desc; }

    const SharedPtr<Texture> &      GetDiffuseIrradianceCubeMap() const { return diffuseIrradianceCubeMap; }
    const SharedPtr<Texture> &      GetSpecularPrefilteredCubeMap() const { return specularPrefilteredCubeMap; }
    const SharedPtr<RHI::Buffer> &  GetRadianceSHCoefficients() const { return radianceSHCoefficients; }

    uint64_t                        GetBakeInputRevision() const { return bakeInputRevision; }
    bool                            NeedsRegeneration() const { return needsRegeneration; }

private:
    void                            Reset();

                                    // 베이크 입력이 변경되었으면 true 를 반환한다.
    bool                            Update(const Desc &desc);

                                    // SH 를 전달하지 않고 cubemap 만 교체하면 이전 베이크의 SH 참조도 비운다.
    void                            SetBakedCubeMaps(const SharedPtr<Texture> &diffuseIrradianceCubeMap, const SharedPtr<Texture> &specularPrefilteredCubeMap, const SharedPtr<RHI::Buffer> &radianceSHCoefficients = nullptr);
    void                            ApplyBakeResult(uint64_t bakedInputRevision, bool succeeded, const SharedPtr<Texture> &diffuseCubeMap, const SharedPtr<Texture> &specularCubeMap, const SharedPtr<RHI::Buffer> &radianceSHCoefficients);

                                    // MarkRegenerationNeeded 이 호출되면 revision 을 증가시킨다.
    void                            MarkRegenerationNeeded() { ++bakeInputRevision; needsRegeneration = true; }

    Desc                            desc;
    SharedPtr<Texture>              diffuseIrradianceCubeMap;
    SharedPtr<Texture>              specularPrefilteredCubeMap;
    SharedPtr<RHI::Buffer>          radianceSHCoefficients;
    uint64_t                        bakeInputRevision = 1;      // 베이크 입력이 변경될 때마다 증가한다.
    bool                            needsRegeneration = true;
};
