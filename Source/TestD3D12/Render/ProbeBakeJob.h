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

class Texture;

namespace RHI {
    class Buffer;
    class CommandList;
}

/*
---------------------------------------------------------------------------------------------------

    Probe Bake Job

    입력 radiance cubemap 으로 probe cubemap (diffuse irradiance 와 specular prefiltered) 과 원본 radiance SH 계수를 생성한다.

---------------------------------------------------------------------------------------------------
*/

class ProbeBakeJob {
public:
    enum class Slice : uint8_t {
        Full,                       ///< Radiance SH, diffuse irradiance, specular mip 0 부터 마지막 mip 까지
        Base,                       ///< Radiance SH, diffuse irradiance, specular mip 0
        RemainingMips               ///< Specular mip 1 부터 마지막 mip 까지
    };

    enum class OutputFlag : uint8_t {
        None                        = 0,
        DiffuseIrradiance           = BIT(0),
        SpecularPrefiltered         = BIT(1),
        RadianceSH                  = BIT(2),
        All                         = DiffuseIrradiance | SpecularPrefiltered | RadianceSH
    };

    friend constexpr std::true_type EnableBitmaskEnum(OutputFlag) noexcept { return {}; }

    struct Desc {
        SharedPtr<Texture>          radianceCubeMap;                    ///< 필수 입력 radiance cubemap
        OutputFlag                  outputFlags = OutputFlag::None;
        bool                        useHDR = true;                      ///< 결과 texture 의 HDR 여부
        int32_t                     diffuseIrradianceCubemapSize = 16;  ///< 결과 diffuse irradiance cubemap size
        int32_t                     specularPrefilteredSize = 256;      ///< 결과 specular prefiltered cubemap size
    };

    ProbeBakeJob() = default;
    explicit ProbeBakeJob(Desc &&desc) : desc(std::move(desc)) {}

    bool                            Execute(RHI::CommandList *commandList, Slice slice = Slice::Full);

    void                            Cancel() { cancelled.store(true, std::memory_order_relaxed); }

    bool                            IsCancelled() const { return cancelled.load(std::memory_order_relaxed); }

                                    // 입력 radiance cubemap 을 리턴
    const SharedPtr<Texture> &      GetRadianceCubeMap() const { return desc.radianceCubeMap; }

                                    // 생성된 diffuse irradiance cubemap 을 리턴
    const SharedPtr<Texture> &      GetDiffuseIrradianceCubeMap() const { return diffuseIrradianceCubeMap; }

                                    // 생성된 specular prefiltered cubemap 을 리턴
    const SharedPtr<Texture> &      GetSpecularPrefilteredCubeMap() const { return specularPrefilteredCubeMap; }

                                    // 원본 radiance 의 3-band RGB SH 계수 9개를 float4 로 저장한 버퍼를 리턴한다.
                                    // Primary SRV 는 셰이딩용 Buffer<float4>, Primary UAV 는 베이크용 structured view 이다.
                                    // Full 또는 Base 실행 이후 버퍼 상태는 ShaderResource 이다.
    const SharedPtr<RHI::Buffer> &  GetRadianceSHCoefficients() const { return radianceSHCoefficients; }

private:
    Desc                            desc;
    std::atomic<bool>               cancelled { false };
    SharedPtr<Texture>              diffuseIrradianceCubeMap;
    SharedPtr<Texture>              specularPrefilteredCubeMap;
    SharedPtr<RHI::Buffer>          radianceSHCoefficients;
};
