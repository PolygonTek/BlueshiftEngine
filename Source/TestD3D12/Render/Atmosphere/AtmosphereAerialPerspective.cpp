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
#include "AtmosphereAerialPerspective.h"
#include "Render/RenderInternal.h"

void BuildAerialPerspectiveCommonParams(const FrameAtmosphereSky &frameSky, bool updateOpticalCoefficients, AerialPerspectiveCommonParams &params) {
    if (updateOpticalCoefficients) {
        const AtmosphereTransmittanceLUT *transmittanceLUT = frameSky.transmittanceLUT.get();
        const TransmittanceParams &transmittanceShaderParams = *transmittanceLUT->GetShaderParams();

        params.atmosphere = transmittanceShaderParams.atmosphere;
        params.mieBaseScatteringCoeff = float3(frameSky.atmosphereSettings.mieBaseScatteringCoeff);
        params.transmittanceLutSizeRcp = transmittanceShaderParams.lut.sizeRcp;

        // 적분 구간의 길이에 배율을 곱하는 것과 같도록 산란/소멸 계수에 미리 반영한다.
        const float opticalDepthScale = frameSky.apOpticalDepthScale;
        if (opticalDepthScale != 1.0f) {
            const auto scaleCoefficient = [opticalDepthScale](float3 &coeff) {
                coeff.x *= opticalDepthScale;
                coeff.y *= opticalDepthScale;
                coeff.z *= opticalDepthScale;
            };
            scaleCoefficient(params.atmosphere.rayleighBaseExtinctionCoeff);
            scaleCoefficient(params.atmosphere.mieBaseExtinctionCoeff);
            scaleCoefficient(params.atmosphere.ozoneBaseAbsorptionCoeff);
            scaleCoefficient(params.mieBaseScatteringCoeff);
        }
    }

    const AtmosphereMultipleScatteringLUT *msLUT = frameSky.multipleScatteringLUT.get();

    params.miePhaseG = frameSky.atmosphereSettings.miePhaseG;
    params.msLutSizeRcp = msLUT ? msLUT->GetShaderParams()->lut.sizeRcp : float2(0.0f, 0.0f);
    params.viewRadius = frameSky.viewRadius;
    params.planetUp = frameSky.planetUp;

    const BE1::Vec3 planetUp(frameSky.planetUp.x, frameSky.planetUp.y, frameSky.planetUp.z);

    for (uint32_t lightIndex = 0; lightIndex < AtmosphereMaxLights; ++lightIndex) {
        AerialPerspectiveLight &apLight = params.lights[lightIndex];
        if (!(frameSky.atmosphereLightMask & BIT(lightIndex))) {
            apLight = {};
            continue;
        }

        const FrameAtmosphereLight &src = frameSky.atmosphereLights[lightIndex];
        apLight.direction = float3(src.direction);
        apLight.rMuS = frameSky.viewRadius * BE1::Clamp(planetUp.Dot(src.direction), -1.0f, 1.0f);
        apLight.illuminance = float3(src.illuminance);
        apLight.msEnabled = lightIndex == AtmosphereLightIndex::Sun && msLUT ? 1u : 0u;
    }
}

bool BuildAerialPerspectiveRayMarchingParams(const FrameAtmosphereSky &frameSky, const AerialPerspectiveRayMarchingSettings &settings, AerialPerspectiveRayMarchingParams &params) {
    const AtmosphereTransmittanceLUT *transmittanceLUT = frameSky.transmittanceLUT.get();
    const AtmosphereMultipleScatteringLUT *msLUT = frameSky.multipleScatteringLUT.get();

    if (!transmittanceLUT || !transmittanceLUT->CanReuse(frameSky.transmittanceRevision) ||
        (msLUT && !msLUT->CanReuse(transmittanceLUT->GetGeneration(), float3(frameSky.atmosphereSettings.groundAlbedo)))) {
        return false;
    }

    // 직사광 보정이 꺼져도 AP 의 광원 투과율은 필요하다. 다중 산란을 생략할 때도 유효한 SRV 를 전달한다.
    params.transmittanceLutTextureIndex = transmittanceLUT->GetTexture()->GetBindlessIndex(RHI::ViewType::SRV);
    params.msLutTextureIndex = msLUT ? msLUT->GetTexture()->GetBindlessIndex(RHI::ViewType::SRV) : params.transmittanceLutTextureIndex;
    if (params.transmittanceLutTextureIndex == 0 || params.msLutTextureIndex == 0) {
        return false;
    }

    BuildAerialPerspectiveCommonParams(frameSky, true, params.common);
    params.lightMask = frameSky.atmosphereLightMask;
    params.startDistanceKm = BE1::UnitToKm(frameSky.apStartDistance);
    params.kmPerUnit = BE1::UnitToKm(1.0f);
    params.sampleCountMin = settings.sampleCountMin;
    params.sampleCountMax = settings.sampleCountMax;
    params.distanceToSampleCountMaxRcp = 1.0f / settings.distanceToSampleCountMax;
    return true;
}
