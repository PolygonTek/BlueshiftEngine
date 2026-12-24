#ifndef __FOG_SURFACE_HLSLI__
#define __FOG_SURFACE_HLSLI__

#include "../BindlessResources.hlsli"
#include "../PhaseFunctions.hlsli"
#include "../Atmosphere/AerialPerspective.hlsli"
#include "../Atmosphere/AerialPerspectiveLUT.hlsli"
#include "../Lighting/AtmosphericLight.hlsli"
#include "HeightFogCommon.hlsli"
#include "VFogCommon.hlsli"

// 1 이면 Analytic Height Fog 의 방향광 산란에도 Volumetric Fog 와 같은 HG 위상함수를 사용한다.
#ifndef HEIGHT_FOG_MATCH_VFOG_PHASE
#define HEIGHT_FOG_MATCH_VFOG_PHASE 0
#endif

// 실제 표면을 향하는 시선을 유지하고 대기 상단과 첫 지표 교차점으로 적분 구간을 제한한다.
float4 FogRayMarchAerialPerspective(float3 viewDir, float surfaceDistance) {
    const ByteAddressBuffer paramsTable = GetBuffer(frameConstants.shaderAPRayMarchingParamsTableIndex);
    const AerialPerspectiveRayMarchingParams params = paramsTable.Load<AerialPerspectiveRayMarchingParams>(cameraConstants.apRayMarchingParamsTableOffset);
    const float mu = clamp(dot(params.common.planetUp, viewDir), -1.0f, 1.0f);
    const AerialPerspectiveRay ray = MakeAerialPerspectiveRay(params.common, mu, params.startDistanceKm, surfaceDistance * params.kmPerUnit, true);
    const float lengthKm = ray.endDistance - ray.startDistance;

    [branch]
    if (lengthKm <= 0.0f) {
        return AerialPerspectiveIdentity;
    }

    // 진입 전의 진공과 AP 시작 거리 이전을 제외한 실제 적분 길이로 샘플 수를 정한다.
    const float t = saturate(lengthKm * params.distanceToSampleCountMaxRcp);
    const uint sampleCount = uint(ceil(lerp(float(params.sampleCountMin), float(params.sampleCountMax), t)));
    return IntegrateAerialPerspective(GetTexture2D(params.transmittanceLutTextureIndex), GetTexture2D(params.msLutTextureIndex), linearClampSampler, params.common, params.lightMask, viewDir, ray, sampleCount);
}

// rasterUV includes projection jitter; depth is positive linear view depth.
float4 FogSampleScene(float2 rasterUV, float depth, uint fogFlags, uint integratedTextureIndex) {
    float4 scatteringTransmittance = float4(0, 0, 0, 1);
    float startDepth = cameraConstants.fogNearDepth;

    // jitter 를 제거한 UV
    const float2 volumeUV = rasterUV - cameraConstants.uvJitter;

    // 프록셀 볼륨을 사용한다면, 볼륨 범위 내에서 depth 까지의 누적 산란광/발광과 투과율을 계산한다.
    if ((fogFlags & ShaderCameraFlag::UseVFog) != 0) {
        const VFogParams vfogParams = cameraConstants.vfogParams;
        const Texture3D<float4> integratedTexture = GetTexture3D(integratedTextureIndex);
        scatteringTransmittance = VFogSample(integratedTexture, linearClampSampler, volumeUV, depth, cameraConstants);
        startDepth = vfogParams.farDepth;
    }

    // 프록셀 볼륨을 통한 계산과 관계없이 Analytic HeightFog 를 사용한다면, 볼륨 이후 구간을 적분한다. 볼륨이 없으면 nearDepth 부터 적분한다.
    if ((fogFlags & ShaderCameraFlag::UseHeightFog) != 0 && depth > startDepth) {
        const HeightFogParams hfogParams = cameraConstants.heightFogParams;
        const HeightFogRay ray = HeightFogGetRay(rasterUV, cameraConstants);
        const float endDepth = min(depth, hfogParams.maxDistance / ray.lengthPerViewDepth);

        if (endDepth > startDepth) {
            float3 directionalInscattering = 0.0f;
            [branch]
            if (hfogParams.medium.baseExtinction > 0.0f && any(hfogParams.medium.scatteringAlbedo > 0.0f)) {
                // 구간 전체의 입사광을 시작점에서 근사한다. 직교 투영에서는 픽셀별 시작점을 사용한다.
                const float3 viewPos = ReconstructViewPosition(rasterUV, startDepth, cameraConstants.uvToViewScaleBiasXY, cameraConstants.IsOrthogonal());
                const float3 worldPos = cameraConstants.cameraOrigin + mul(viewPos, (float3x3)cameraConstants.viewRotation);
                [loop]
                for (uint i = 0; i < cameraConstants.GetDirectionalLightCount(); ++i) {
                    const ShaderDirectionalLight light = cameraConstants.directionalLights[i];
                    [branch]
                    if (light.fogScatteringIntensity > 0.0f) {
                        const float cosTheta = dot(light.direction, -ray.direction);
#if HEIGHT_FOG_MATCH_VFOG_PHASE
                        const float weight = HenyeyGreensteinPhase(cosTheta, cameraConstants.fogAnisotropy);
#else
                        // 지평선 전체가 밝아지지 않도록 Analytic Height Fog 의 직사광 산란을 광원 방향에 집중시킨다.
                        const float weight = CosinePowerInscattering(cosTheta, hfogParams.directionalInscatteringExponent);
#endif
                        directionalInscattering += GetDirectionalLightIlluminance(light, worldPos) * (weight * light.fogScatteringIntensity);
                    }
                }
            }
            const float4 farFog = HeightFogIntegrate(ray, startDepth, endDepth, cameraConstants, directionalInscattering);
            scatteringTransmittance = float4(scatteringTransmittance.rgb + scatteringTransmittance.a * farFog.rgb, scatteringTransmittance.a * farFog.a);
        }
    }

    // 카메라별로 준비된 AP 경로에서 표면까지의 대기 산란광과 투과율을 구한다.
    [branch]
    if ((fogFlags & ShaderCameraFlag::UseAerialPerspective) != 0) {
        const AerialPerspectiveSamplingParams params = cameraConstants.aerialPerspective;
        const float3 viewRay = ReconstructPerspectiveViewPosition(rasterUV, 1.0f, cameraConstants.uvToViewScaleBiasXY);

        // 뷰 깊이를 카메라에서 표면까지의 광선 거리로 변환한 뒤 AP 시작 거리를 뺀다.
        const float viewRayLength = length(viewRay);
        const float surfaceDistance = depth * viewRayLength;
        const float distanceFromStart = surfaceDistance - params.startDistance;
        if (distanceFromStart <= 0.0f) {
            return scatteringTransmittance;
        }

        float4 ap;
        [branch]
        if (params.textureIndex != 0u) {
            // AP LUT 샘플링
            const float w = AerialPerspectiveLUTCoordW(distanceFromStart, params.sliceDistanceScaleRcp, params.sliceCount);
            const Texture3D<float4> apTexture = GetTexture3D(params.textureIndex);
            ap = apTexture.SampleLevel(linearClampSampler, float3(volumeUV, w), 0);
        } else {
            // AP Ray Marching
            const float3 viewDir = mul(viewRay, (float3x3)cameraConstants.viewRotation) / viewRayLength;
            ap = FogRayMarchAerialPerspective(viewDir, surfaceDistance);
        }

        // 카메라에 가까운 안개가 대기의 산란광과 표면색을 함께 감쇠시킨다.
        scatteringTransmittance.rgb += scatteringTransmittance.a * ap.rgb;
        scatteringTransmittance.a *= ap.a;
    }

    return scatteringTransmittance;
}

// screenPosition is raster SV_POSITION.xyz, including projection jitter.
float4 FogSampleSurface(float3 screenPosition) {
    const float2 uv = screenPosition.xy * cameraConstants.renderSizeRcp;
    const float depth = cameraConstants.GetLinearDepth(screenPosition.z);
    return FogSampleScene(uv, depth, cameraConstants.flags, cameraConstants.vfogIntegratedTextureIndex);
}

// 수면처럼 전체 화면 합성 후에 그리는 불투명 표면에는 fog 와 AP 를 직접 적용한다.
float3 FogApplyToOpaqueSurface(float3 surfaceColor, float3 screenPosition) {
    [branch]
    if ((cameraConstants.flags & ShaderCameraFlag::SurfaceFogMask) == 0u) {
        return surfaceColor;
    }
    const float4 scatteringTransmittance = FogSampleSurface(screenPosition);
    return surfaceColor * scatteringTransmittance.a + scatteringTransmittance.rgb;
}

// 투명 표면에 fog 와 AP 를 적용할 때는 블렌딩 방식에 맞춰 산란광의 기여도를 조절한다.
float4 FogApplyToTransparentSurface(float4 surfaceColor, float3 screenPosition, uint materialFlags) {
    // 불투명 표면은 전체 화면 합성에서 처리하며, 지원하는 투명 블렌딩에만 표면 깊이까지의 fog 와 AP 를 적용한다.
    const uint blendMode = materialFlags & ShaderMaterialVFogBlend::Mask;
    [branch]
    if (blendMode == 0u || (cameraConstants.flags & ShaderCameraFlag::SurfaceFogMask) == 0u) {
        return surfaceColor;
    }
    const float4 scatteringTransmittance = FogSampleSurface(screenPosition);

    // 이 함수의 반환값은 최종 화면 색이 아니라, 이후 하드웨어 블렌딩에 들어갈 source 색이다.
    // 따라서 블렌딩 이후 산란광/발광이 올바르게 남도록 scatteringWeight 를 조정한다.
    // 블렌딩 대상에는 이미 fog 와 AP 가 적용되어 있다.
    const float scatteringWeight = blendMode == ShaderMaterialVFogBlend::Alpha ? 1.0f : (blendMode == ShaderMaterialVFogBlend::Premultiplied ? surfaceColor.a : 0.0f);
    surfaceColor.rgb = surfaceColor.rgb * scatteringTransmittance.a + scatteringTransmittance.rgb * scatteringWeight;
    return surfaceColor;
}

#endif // __FOG_SURFACE_HLSLI__
