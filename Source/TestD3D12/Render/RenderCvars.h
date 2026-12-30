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

#include "Core/CVar.h"
#include "RenderFrameSettings.h"

extern BE1::TCVar<bool>             r_renderThread;

extern BE1::TCVar<bool>             r_skipViewCulling;
extern BE1::TCVar<bool>             r_skipDrawCamera2D;
extern BE1::TCVar<bool>             r_skipDrawCamera3D;
extern BE1::TCVar<bool>             r_skipPostProcess;

extern BE1::TCVar<int>              r_debugDrawMaxPrimitives;
extern BE1::TCVar<int>              r_debugDrawMaxVertices;
extern BE1::TCVar<bool>             r_showLights2;
extern BE1::TCVar<bool>             r_showLocalFogVolumes;

extern BE1::TCVar<bool>             r_snapshotColorHalfRes;

extern BE1::TCVar<bool>             r_vsync;
extern BE1::TCVar<bool>             r_hdrOutput;
extern BE1::TRangedCVar<float>      r_hdrPaperWhiteNits;
extern BE1::TRangedCVar<float>      r_hdrPeakNits;

extern BE1::TRangedCVar<int>        r_textureFilter;
extern BE1::TRangedCVar<int>        r_textureMaxAnisotropy;
extern BE1::TCVar<int>              r_textureStreamingStreamInDelay;
extern BE1::TCVar<int>              r_textureStreamingMaxRequestsPerFrame;
extern BE1::TRangedCVar<int>        r_textureStreamingMaxLevelReduction;
extern BE1::TCVar<int>              r_textureStreamingMinResidentMaxDimension;

extern BE1::TRangedCVar<int>        r_msaa;

extern BE1::TCVar<bool>             r_taa;
extern BE1::TCVar<bool>             r_taaJitter;
extern BE1::TRangedCVar<int>        r_taaJitterSampleCount;
extern BE1::TRangedCVar<float>      r_taaHistoryWeight;
extern BE1::TRangedCVar<float>      r_taaColorBoxSigma;
extern BE1::TRangedCVar<float>      r_taaSubpixelWeight;
extern BE1::TRangedCVar<float>      r_taaLuminanceWeight;
extern BE1::TRangedCVar<float>      r_taaDepthFallbackThreshold;

extern BE1::TCVar<bool>             r_hiZOcclusionCulling;
extern BE1::TCVar<bool>             r_hiZOcclusionCullingFreeze;
extern BE1::TCVar<bool>             r_hiZDebugPreview;
extern BE1::TRangedCVar<int>        r_hiZDebugPreviewMipLevel;

extern BE1::TCVar<bool>             r_meshLOD;
extern BE1::TCVar<float>            r_meshLODPixelError2;

extern BE1::TCVar<bool>             r_indirectLighting;
extern BE1::TCVar<bool>             r_specularEnergyCompensation2;
extern BE1::TCVar<bool>             r_specularAA;
extern BE1::TRangedCVar<float>      r_specularAAVariance;
extern BE1::TRangedCVar<float>      r_specularAALimit;
extern BE1::TCVar<bool>             r_lightCullingZBin;
extern BE1::TRangedCVar<int>        r_lightCullingDebug;

extern BE1::TCVar<bool>             r_shadows2;
extern BE1::TRangedCVar<int>        r_shadowDebug;
extern BE1::TRangedCVar<int>        r_shadowMapQuality2;
extern BE1::TCVar<bool>             r_shadowMapRotationUseTexture;

extern BE1::TRangedCVar<int>        r_shadowAtlasSize;
extern BE1::TRangedCVar<int>        r_shadowAtlasMaxTileResolution;
extern BE1::TRangedCVar<int>        r_shadowAtlasMaxViews;
extern BE1::TCVar<bool>             r_shadowAtlasLoadBalancing;
extern BE1::TRangedCVar<float>      r_shadowMapProjectedSizeScaleSpot;
extern BE1::TRangedCVar<float>      r_shadowMapProjectedSizeScalePoint;
extern BE1::TRangedCVar<int>        r_shadowMapUpdateMinProjectedSize;
extern BE1::TRangedCVar<float>      r_shadowMapFilterRadius;

extern BE1::TRangedCVar<int>        r_csmResolution;
extern BE1::TRangedCVar<float>      r_csmFilterRadius;
extern BE1::TRangedCVar<int>        r_csmCount;
extern BE1::TRangedCVar<float>      r_csmDistributionExponent;
extern BE1::TRangedCVar<float>      r_csmMaxDistance;
extern BE1::TRangedCVar<float>      r_csmBlendFraction;
extern BE1::TCVar<bool>             r_csmDitheredTransition;
extern BE1::TRangedCVar<float>      r_csmFadeFraction;
extern BE1::TRangedCVar<float>      r_csmReceiverNormalBias;
extern BE1::TCVar<float>            r_csmConstantDepthBiasFraction;
extern BE1::TCVar<float>            r_csmSlopeScaledDepthBias;

extern BE1::TRangedCVar<int>        r_atmosphereTransmittanceLUTWidth;
extern BE1::TRangedCVar<int>        r_atmosphereTransmittanceLUTHeight;
extern BE1::TRangedCVar<int>        r_atmosphereTransmittanceLUTSampleCount;
extern BE1::TRangedCVar<int>        r_atmosphereMultipleScatteringLUTWidth;
extern BE1::TRangedCVar<int>        r_atmosphereMultipleScatteringLUTHeight;
extern BE1::TRangedCVar<int>        r_atmosphereMultipleScatteringLUTSampleCount;
extern BE1::TRangedCVar<int>        r_atmosphereSkyViewLUTWidth;
extern BE1::TRangedCVar<int>        r_atmosphereSkyViewLUTHeight;
extern BE1::TRangedCVar<int>        r_atmosphereSkyViewLUTSampleCountMin;
extern BE1::TRangedCVar<int>        r_atmosphereSkyViewLUTSampleCountMax;
extern BE1::TRangedCVar<float>      r_atmosphereSkyViewLUTDistanceToSampleCountMax;
extern BE1::TRangedCVar<int>        r_atmosphereAerialPerspectiveLUTWidth;
extern BE1::TRangedCVar<int>        r_atmosphereAerialPerspectiveLUTHeight;
extern BE1::TRangedCVar<int>        r_atmosphereAerialPerspectiveLUTSliceCount;
extern BE1::TRangedCVar<float>      r_atmosphereAerialPerspectiveLUTMaxDistance;
extern BE1::TRangedCVar<int>        r_atmosphereAerialPerspectiveLUTSamplesPerSlice;
extern BE1::TRangedCVar<int>        r_atmosphereAerialPerspectiveMode;
extern BE1::TRangedCVar<int>        r_atmosphereAerialPerspectiveRayMarchingSampleCountMin;
extern BE1::TRangedCVar<int>        r_atmosphereAerialPerspectiveRayMarchingSampleCountMax;
extern BE1::TRangedCVar<float>      r_atmosphereAerialPerspectiveRayMarchingDistanceToSampleCountMax;

extern BE1::TRangedCVar<float>      r_fogNearDepth;
extern BE1::TRangedCVar<float>      r_fogAnisotropy;

extern BE1::TCVar<bool>             r_vfog;
extern BE1::TRangedCVar<int>        r_vfogTileBaseSize;
extern BE1::TRangedCVar<int>        r_vfogSliceCount;
extern BE1::TRangedCVar<float>      r_vfogFarDepth;
extern BE1::TRangedCVar<float>      r_vfogDepthDistributionScale;
extern BE1::TCVar<bool>             r_vfogLocalVolumeFroxelCulling;
extern BE1::TCVar<bool>             r_vfogShadows;
extern BE1::TRangedCVar<float>      r_vfogLightDistanceBiasScale;
extern BE1::TCVar<bool>             r_vfogJitter;
extern BE1::TCVar<bool>             r_vfogTemporal;
extern BE1::TRangedCVar<float>      r_vfogTemporalHistoryWeight;
extern BE1::TRangedCVar<int>        r_vfogDebug;
extern BE1::TRangedCVar<int>        r_vfogDebugSlice;

extern BE1::TRangedCVar<int>        r_ao;
extern BE1::TRangedCVar<float>      r_aoRadius;
extern BE1::TCVar<bool>             r_aoHalfResolution;
extern BE1::TCVar<bool>             r_aoTemporalNoise;
extern BE1::TCVar<bool>             r_aoMultiBounce;

extern BE1::TRangedCVar<int>        r_gtaoQuality;
extern BE1::TRangedCVar<int>        r_gtaoDenoisePasses;
extern BE1::TCVar<bool>             r_gtao32BitDepth;
extern BE1::TRangedCVar<int>        r_gtaoDebug;
extern BE1::TRangedCVar<float>      r_gtaoPower;
extern BE1::TRangedCVar<float>      r_gtaoFalloffRange;
extern BE1::TRangedCVar<float>      r_gtaoRadiusMultiplier;
extern BE1::TRangedCVar<float>      r_gtaoSampleDistributionPower;
extern BE1::TRangedCVar<float>      r_gtaoThinOccluderCompensation;
extern BE1::TRangedCVar<float>      r_gtaoDepthMipSamplingOffset;

extern BE1::TCVar<bool>             r_ssr;
extern BE1::TRangedCVar<int>        r_ssrResolutionMode;
extern BE1::TCVar<bool>             r_ssrTransparent;
extern BE1::TRangedCVar<int>        r_ssrDebug;
extern BE1::TCVar<bool>             r_ssrDebugTransparent;
extern BE1::TRangedCVar<int>        r_ssrTraceMaxIterations;
extern BE1::TRangedCVar<float>      r_ssrTraceThickness;
extern BE1::TRangedCVar<float>      r_ssrRayRoughnessScale;
extern BE1::TRangedCVar<float>      r_ssrScreenEdgeFade;
extern BE1::TRangedCVar<float>      r_ssrRoughnessFadeStart;
extern BE1::TRangedCVar<float>      r_ssrRoughnessFadeEnd;
extern BE1::TCVar<bool>             r_ssrTemporal;
extern BE1::TRangedCVar<float>      r_ssrTemporalHistoryWeight;

extern BE1::TCVar<bool>             r_toneMapping;
extern BE1::TCVar<int>              r_toneMapOp;
extern BE1::TCVar<float>            r_toneMapLuminanceLogMin;
extern BE1::TCVar<float>            r_toneMapLuminanceLogMax;
extern BE1::TRangedCVar<float>      r_toneMapLuminanceAdaptationRate;
extern BE1::TRangedCVar<float>      r_toneMapMiddleGray;
extern BE1::TRangedCVar<float>      r_toneMapExposureCompensation;
extern BE1::TRangedCVar<float>      r_toneMapMinExposureEV;
extern BE1::TRangedCVar<float>      r_toneMapMaxExposureEV;
extern BE1::TRangedCVar<float>      r_whiteBalanceTemperature;

extern BE1::TCVar<bool>             r_colorGrading;
extern BE1::TRangedCVar<float>      r_colorGradingSaturation;
extern BE1::TRangedCVar<float>      r_colorGradingContrast;
extern BE1::TRangedCVar<float>      r_colorGradingGamma;
extern BE1::TRangedCVar<float>      r_colorGradingGain;
extern BE1::TRangedCVar<float>      r_colorGradingTintR;
extern BE1::TRangedCVar<float>      r_colorGradingTintG;
extern BE1::TRangedCVar<float>      r_colorGradingTintB;

extern BE1::TRangedCVar<float>      r_lensDistortion;
extern BE1::TRangedCVar<float>      r_chromaticAberration;
extern BE1::TRangedCVar<float>      r_vignette;
extern BE1::TCVar<bool>             r_dithering;

extern BE1::TRangedCVar<int>        r_bloom;
extern BE1::TRangedCVar<float>      r_bloomThreshold;
extern BE1::TRangedCVar<float>      r_bloomIntensity;
extern BE1::TRangedCVar<float>      r_bloomDirtIntensity;

extern BE1::TRangedCVar<int>        r_pyramidBloomPrefilterQuality;
extern BE1::TRangedCVar<float>      r_pyramidBloomScatter;
extern BE1::TRangedCVar<float>      r_pyramidBloomPrefilterRadius;
extern BE1::TRangedCVar<float>      r_pyramidBloomDownsampleRadius;
extern BE1::TRangedCVar<float>      r_pyramidBloomUpsampleRadius;
extern BE1::TRangedCVar<int>        r_pyramidBloomMipCount;

extern BE1::TRangedCVar<float>      r_convolutionBloomScreenPercentage;
extern BE1::TRangedCVar<int>        r_convolutionBloomFFTMaxSize;
extern BE1::TCVar<bool>             r_convolutionBloomCenterSeparation;
extern BE1::TRangedCVar<float>      r_convolutionBloomKernelScale;
extern BE1::TRangedCVar<float>      r_convolutionBloomPresetGain;
extern BE1::TRangedCVar<float>      r_convolutionBloomApertureGain;
extern BE1::TCVar<float>            r_convolutionBloomKernelRotation;
extern BE1::TRangedCVar<float>      r_convolutionBloomPaddingEnergy;
extern BE1::TRangedCVar<float>      r_convolutionBloomPaddingTrim;
extern BE1::TRangedCVar<float>      r_convolutionBloomApertureScale;
extern BE1::TRangedCVar<float>      r_convolutionBloomDiffractionExponent;
extern BE1::TRangedCVar<float>      r_convolutionBloomDispersionAmount;
extern BE1::TRangedCVar<float>      r_convolutionBloomKernelContrast;
extern BE1::TRangedCVar<float>      r_convolutionBloomRadialGlowWeight;
extern BE1::TRangedCVar<float>      r_convolutionBloomRadialGlowScale;
extern BE1::TCVar<bool>             r_convolutionBloomDebug;

// 메인 스레드에서 현재 CVar 값을 한 프레임의 immutable 렌더 설정으로 캡처한다.
RenderFrameSettings CaptureRenderFrameSettings();
