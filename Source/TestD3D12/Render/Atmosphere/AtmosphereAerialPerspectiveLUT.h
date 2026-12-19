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

#include "Math/Matrix3.h"
#include "Math/Vector4.h"
#include "RHI/RHI.h"
#include "Shaders/Atmosphere/AtmosphereInterop.h"

class AtmosphereAerialPerspectiveLUTGenerator;
struct FrameCamera;

/*
---------------------------------------------------------------------------------------------------

    Atmosphere Aerial Perspective LUT

    시선 방향과 광선 거리에 따른 누적 산란 휘도 (RGB, cd/m^2) 와 평균 투과율 (A) 을 저장한다.

---------------------------------------------------------------------------------------------------
*/

class AtmosphereAerialPerspectiveLUT {
    friend class AtmosphereAerialPerspectiveLUTGenerator;

public:
    struct LUTSettings {
        uint32_t                    width;
        uint32_t                    height;
        uint32_t                    sliceCount;
        uint32_t                    samplesPerSlice;        // 슬라이스당 적분 샘플 수.
        float                       maxDistance;            // 카메라에서 마지막 경계까지의 광선 거리 (km).

        bool                        IsValid() const;

        bool                        operator==(const LUTSettings &rhs) const;
        bool                        operator!=(const LUTSettings &rhs) const { return !(*this == rhs); }
    };

    AtmosphereAerialPerspectiveLUT() = default;
    ~AtmosphereAerialPerspectiveLUT() { Destroy(); }
    AtmosphereAerialPerspectiveLUT(const AtmosphereAerialPerspectiveLUT &) = delete;
    AtmosphereAerialPerspectiveLUT &operator=(const AtmosphereAerialPerspectiveLUT &) = delete;

    void                            Destroy();

    bool                            SetSettings(const LUTSettings &newSettings, float startDistanceKm);
    void                            Invalidate() { dirty = true; }
    bool                            IsReady() const { return !dirty && texture; }

    RHI::Texture *                  GetTexture() const { return IsReady() ? texture : nullptr; }
    const AerialPerspectiveParams * GetShaderParams() const { return IsReady() ? &shaderParams : nullptr; }

private:
                                    // LUT 생성 시 설정과 현재 설정이 동일한지 검사한다.
    bool                            MatchesView(const FrameCamera &camera) const;

    void                            UpdateViewParams(const FrameCamera &camera);
    bool                            EnsureResources();

    LUTSettings                     lutSettings;
    BE1::Mat3                       viewAxis;               // LUT 생성 시 카메라의 월드 공간 view axis.
    BE1::Vec4                       projectionScaleBiasXY;  // LUT 생성 시 projection 행렬에서 추출한 XY 스케일 (xy) 과 NDC 오프셋 (zw).
    AerialPerspectiveParams         shaderParams = {};
    RHI::Texture *                  texture = nullptr;

    float                           opticalDepthScale = 1.0f;
    uint64_t                        transmittanceGeneration = 0;
    uint64_t                        msGeneration = 0;
    bool                            hasSettings = false;
    bool                            dirty = true;
};
