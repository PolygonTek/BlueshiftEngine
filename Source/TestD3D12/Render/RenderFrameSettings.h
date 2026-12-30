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
#include "Atmosphere/AtmosphereTransmittanceLUT.h"
#include "Atmosphere/AtmosphereMultipleScatteringLUT.h"
#include "Atmosphere/AtmosphereSkyViewLUT.h"
#include "Atmosphere/AtmosphereAerialPerspectiveLUT.h"
#include "Shaders/ToneMapping/ToneMappingInterop.h"

enum RenderBloomMode {
    Off = 0,
    Pyramid = 1,
    Convolution = 2
};

enum class RenderAOMode : uint32_t {
    Off = 0,
    GTAO = 1
};

enum class AerialPerspectiveMode : uint32_t {
    Auto = 0,
    LUT = 1,
    RayMarching = 2
};

struct AerialPerspectiveRayMarchingSettings {
    uint32_t                    sampleCountMin;
    uint32_t                    sampleCountMax;
    float                       distanceToSampleCountMax; // km
};

struct AtmosphereLUTSettings {
    AtmosphereTransmittanceLUT::LUTSettings transmittance;
    AtmosphereMultipleScatteringLUT::LUTSettings multipleScattering;
    AtmosphereSkyViewLUT::LUTSettings skyView;
    AtmosphereAerialPerspectiveLUT::LUTSettings aerialPerspective;
};

// 출력 설정과 그에 맞는 톤 매핑 계수를 같은 프레임에서 사용한다.
struct DisplayOutputSettings {
    float                       paperWhiteNits = 200.0f;                // 출력 1.0 이 의미하는 절대 휘도
    float                       minLuminanceNits = 0.0f;                // 디스플레이의 최소 휘도
    float                       peakLuminanceNits = 1000.0f;            // 최대 휘도
    float                       maxFullFrameLuminanceNits = 0.0f;       // 디스플레이의 최대 전체 프레임 휘도
    float                       maxDisplayLinearValue = 5.0f;           // 최대 선형 값
    bool                        hdrOutputRequested = false;
    bool                        hdrDisplayActive = false;
    bool                        hdrOutputActive = false;                // 실제 스왑 체인의 HDR 출력 여부
    uint32_t                    hdrToneMappingOperator = ToneMappingOperator::FilmicGT;
    GT7ToneMappingParams        gt7 = {};
};

// 메인 스레드에서 프레임 시작 시 생성되고, 해당 프레임 동안 변경되지 않는 렌더 설정이다.
// 모든 멤버는 사용 전에 CaptureRenderFrameSettings() 에서 설정한다.
struct RenderFrameSettings {
    static constexpr uint32_t   SSRResolutionModeCount = 3;
    static constexpr uint32_t   CSMCascadeMaxCount = 4;
    static constexpr uint32_t   ShadowMapReferenceResolution = 1024;    // CSM/Point/Spot filter radius 와 border 의 공통 기준 해상도.
    static constexpr float      ShadowMapReferenceMinRadius = 0.0f;
    static constexpr float      ShadowMapReferenceMaxRadius = 5.0f;
    static constexpr uint32_t   ShadowMapReferenceBorderTexels = 6;     // 최대 샘플 반경 5 texel + bilinear 여유 1 texel.

    static constexpr uint32_t   LocalShadowMinProjectedSize = 32;       // Local shadow 후보의 최소 투영 크기 (긴 변). 내부 렌더 해상도 기준 픽셀.
    static constexpr uint32_t   ShadowAtlasMinTileResolution = 64;      // Border 를 포함한 local shadow atlas 타일의 최소 해상도.
    static constexpr uint32_t   ShadowAtlasMaxUpdateInterval = 16;      // 최대 shadow 갱신 간격 (프레임 수, 2의 거듭제곱).

    uint32_t                    mainRTSampleCount;
    AtmosphereLUTSettings       atmosphereLUTSettings;
    AerialPerspectiveMode       apMode = AerialPerspectiveMode::Auto;
    AerialPerspectiveRayMarchingSettings apRayMarchingSettings;

    float                       fogNearDepth;
    float                       fogAnisotropy;

    bool                        vfogEnabled;
    uint32_t                    vfogTileBaseSize;                       // 정사각형 화면의 한 축 타일 수. XY 총개수는 대략 이 값의 제곱이다.
    uint32_t                    vfogSliceCount;
    float                       vfogFarDepth;
    float                       vfogDepthDistributionScale;
    bool                        vfogLocalVolumeFroxelCulling;
    bool                        vfogShadows;
    float                       vfogLightDistanceBiasScale;
    bool                        vfogJitter;
    bool                        vfogTemporal;
    float                       vfogTemporalHistoryWeight;
    uint32_t                    vfogDebugMode;
    uint32_t                    vfogDebugSlice;

    uint32_t                    shadowDebugMode;
    uint32_t                    shadowMapQuality;
    float                       shadowMapFilterRadius;                  // 기준 해상도에서의 Point/Spot Q3 최대 샘플 반경 (texel).

    uint32_t                    shadowAtlasSize;
    uint32_t                    shadowAtlasMaxTileResolution;           // Spot 또는 Point 한 면의 최대 타일 해상도. Border 포함.
    uint32_t                    shadowAtlasMaxViews;                    // 카메라별 shadow view 예산. Spot 은 1, Point 는 6 을 사용하며 0 이면 비활성화.
    bool                        shadowAtlasLoadBalancing;               // 광원의 화면 투영 크기가 작을수록 shadow 의 갱신 프레임 간격을 늘린다.
    float                       shadowMapProjectedSizeScaleSpot;        // Spot 라이트의 요청 해상도 계산 시 광원의 화면 투영 크기에 곱하는 배율.
    float                       shadowMapProjectedSizeScalePoint;       // Point 라이트의 요청 해상도 계산 시 광원의 화면 투영 크기에 곱하는 배율.
    uint32_t                    shadowMapUpdateMinProjectedSize;        // 매 프레임 갱신할 광원 투영 영역의 최소 긴 변. 배율 적용 전 내부 렌더 픽셀 기준.

    uint32_t                    csmResolution;
    float                       csmFilterRadius;                        // 기준 해상도에서의 Q3 최대 샘플 반경 (texel).
    uint32_t                    csmCascadeCount;
    float                       csmDistributionExponent;                // 인접한 cascade 의 구간 길이 비율. 1 이면 균등 분할.
    float                       csmMaxDistance;
    float                       csmBlendFraction;
    float                       csmFadeFraction;
    float                       csmReceiverNormalBias;                  // 수신 표면 법선을 따라 CSM 샘플 위치를 옮길 최대 거리 (texel).
    float                       csmConstantDepthBiasFraction;           // cascade 0 의 깊이 범위에 대한 receiver bias 비율.
    float                       csmSlopeScaledDepthBias;                // 모든 cascade 에 공통으로 적용하는 깊이 기울기 배율.
    
    uint32_t                    lightCullingDebugMode;

    float                       hdrPaperWhiteNits;
    float                       hdrPeakNits;
    float                       meshLODPixelError;

    float                       specularAAVariance;
    float                       specularAALimit;

    uint32_t                    taaJitterSampleCount;
    float                       taaHistoryWeight;
    float                       taaColorBoxSigma;
    float                       taaSubpixelWeight;
    float                       taaLuminanceWeight;
    float                       taaDepthFallbackThreshold;

    uint32_t                    hiZDebugPreviewMipLevel;

    float                       aoRadius;

    uint32_t                    gtaoQuality;
    uint32_t                    gtaoDenoisePasses;
    bool                        gtao32BitDepth;
    uint32_t                    gtaoDebug;
    float                       gtaoPower;
    float                       gtaoFalloffRange;
    float                       gtaoRadiusMultiplier;
    float                       gtaoSampleDistributionPower;
    float                       gtaoThinOccluderCompensation;
    float                       gtaoDepthMipSamplingOffset;

    uint32_t                    ssrResolutionMode; // 0: full, 1: half, 2: quarter per axis.
    uint32_t                    ssrTraceMaxIterations;
    float                       ssrTraceThickness;
    float                       ssrRayRoughnessScale;
    float                       ssrScreenEdgeFade;
    float                       ssrRoughnessFadeStart;
    float                       ssrRoughnessFadeEnd;
    float                       ssrTemporalHistoryWeight;

    uint32_t                    toneMappingOperator;
    float                       toneMapLuminanceLogMin;
    float                       toneMapLuminanceLogMax;
    float                       toneMapLuminanceAdaptationRate;
    float                       toneMapMiddleGray;
    float                       toneMapExposureCompensation;
    float                       toneMapMinExposureEV;
    float                       toneMapMaxExposureEV;
    float                       whiteBalanceTemperature;

    float                       lensDistortion;
    float                       chromaticAberration;
    float                       vignetteIntensity;

    RenderBloomMode             bloomMode;
    float                       bloomThreshold;
    float                       bloomSoftThreshold;
    float                       bloomIntensity;
    float                       bloomDirtIntensity;

    uint32_t                    pyramidBloomMipMaxLevelCount;
    float                       pyramidBloomPrefilterQuality;
    float                       pyramidBloomScatter;
    float                       pyramidBloomPrefilterRadius;
    float                       pyramidBloomDownsampleRadius;
    float                       pyramidBloomUpsampleRadius;

    float                       convolutionBloomScreenScale;
    uint32_t                    convolutionBloomFFTMaxSize;
    bool                        convolutionBloomCenterSeparation;
    float                       convolutionBloomPaddingEnergy;
    float                       convolutionBloomKernelScale;
    float                       convolutionBloomPresetGain;
    float                       convolutionBloomApertureGain;
    float                       convolutionBloomKernelRotation;
    float                       convolutionBloomPaddingTrim;
    float                       convolutionBloomRadialGlowWeight;
    float                       convolutionBloomRadialGlowScale;

    bool                        skipViewCulling;
    bool                        skipDrawCamera2D;
    bool                        skipDrawCamera3D;
    bool                        skipPostProcess;

    bool                        showDebugLights;
    bool                        showDebugLocalFogVolumes;

    bool                        meshLOD;

    bool                        shadows;
    bool                        csmDitheredTransition;

    bool                        lightCullingZBin;
    bool                        indirectLighting;
    bool                        specularAA;

    bool                        vsync;
    bool                        hdrOutput;

    bool                        snapshotColorHalfRes;
    bool                        taa;
    bool                        taaJitter;

    bool                        hiZOcclusionCulling;
    bool                        hiZOcclusionCullingFreeze;
    bool                        hiZDebugPreview;

    RenderAOMode                aoMode;
    bool                        aoHalfResolution;
    bool                        aoTemporalNoise;

    bool                        ssr;
    bool                        ssrTransparent;
    bool                        ssrTemporal;
    uint32_t                    ssrDebugMode;
    bool                        ssrDebugTransparent;

    bool                        toneMapping;
    bool                        colorGrading;
    bool                        dithering;
};
