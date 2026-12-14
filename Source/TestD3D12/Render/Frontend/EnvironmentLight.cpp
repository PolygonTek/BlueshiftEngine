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
#include "EnvironmentLight.h"

void EnvironmentLight::Reset() {
    desc = Desc();
    diffuseIrradianceCubeMap.reset();
    specularPrefilteredCubeMap.reset();
    radianceSHCoefficients.reset();

    MarkRegenerationNeeded();
}

bool EnvironmentLight::Update(const Desc &src) {
    assert(src.linearColor.r >= 0.0f && src.linearColor.r <= 1.0f);
    assert(src.linearColor.g >= 0.0f && src.linearColor.g <= 1.0f);
    assert(src.linearColor.b >= 0.0f && src.linearColor.b <= 1.0f);
    assert(src.intensity >= 0.0f);

    const bool bakeInputsChanged = desc.radianceCubeMap != src.radianceCubeMap || (!src.radianceCubeMap && !desc.bakeSettings.HasSameCaptureSettings(src.bakeSettings));
    if (bakeInputsChanged) {
        MarkRegenerationNeeded();
    }

    desc = src;
    return bakeInputsChanged;
}

void EnvironmentLight::SetBakedCubeMaps(const SharedPtr<Texture> &diffuseIrradianceCubeMap, const SharedPtr<Texture> &specularPrefilteredCubeMap, const SharedPtr<RHI::Buffer> &radianceSHCoefficients) {
    this->diffuseIrradianceCubeMap = diffuseIrradianceCubeMap;
    this->specularPrefilteredCubeMap = specularPrefilteredCubeMap;
    this->radianceSHCoefficients = radianceSHCoefficients;

    needsRegeneration = !diffuseIrradianceCubeMap || !specularPrefilteredCubeMap;
}

void EnvironmentLight::ApplyBakeResult(uint64_t bakedInputRevision, bool succeeded, const SharedPtr<Texture> &diffuseIrradianceCubeMap, const SharedPtr<Texture> &specularPrefilteredCubeMap, const SharedPtr<RHI::Buffer> &radianceSHCoefficients) {
    // 베이크 결과가 모두 준비된 경우에만 함께 교체한다.
    if (succeeded && diffuseIrradianceCubeMap && specularPrefilteredCubeMap && radianceSHCoefficients) {
        SetBakedCubeMaps(diffuseIrradianceCubeMap, specularPrefilteredCubeMap, radianceSHCoefficients);

        // 캡처 이후 입력이 바뀌었다면 완료 결과를 사용하면서 최신 입력의 재생성도 유지한다.
        needsRegeneration = bakedInputRevision != bakeInputRevision;
    } else {
        // 실패는 입력 변경이 아니므로 revision 을 증가시키지 않는다.
        needsRegeneration = true;
    }
}
