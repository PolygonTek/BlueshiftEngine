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
#include "RenderCvars.h"
#include "RHI/RHI.h"
#include "Render/Frontend/RenderCamera.h"

CVAR(bool, r_renderThread, true, 0, "enable the render thread (requires restart)");

CVAR(bool, r_skipViewCulling, false, 0, "skip camera view culling for render lights, objects and mesh surfaces");
CVAR(bool, r_skipDrawCamera2D, false, 0, "skip 2D draw camera render commands");
CVAR(bool, r_skipDrawCamera3D, false, 0, "skip 3D draw camera render commands");
CVAR(bool, r_skipPostProcess, false, 0, "skip post process dispatches");

CVAR(int, r_debugDrawMaxPrimitives, 16384, 0, "maximum number of debug draw primitives");
CVAR(int, r_debugDrawMaxVertices, 262144, 0, "maximum number of debug draw vertices");

CVAR(bool, r_showLights2, false, 0, "show visible light bounding volumes");
CVAR(bool, r_showLocalFogVolumes, false, 0, "show active local fog volume outer and inner fade boundaries in the camera fog range");

CVAR(bool, r_snapshotColorHalfRes, true, BE1::CVar::Flag::Archive, "capture non-MSAA scene snapshot color and depth at half resolution");

// Display
CVAR(bool, r_vsync, false, BE1::CVar::Flag::Archive, "synchronize presentation to the vertical refresh rate");
CVAR(bool, r_hdrOutput, true, BE1::CVar::Flag::Archive, "enable HDR output when supported");
CVAR_MINMAX(float, r_hdrPaperWhiteNits, 200.0f, BE1::CVar::Flag::Archive, "HDR paper white luminance in nits", 80.0f, 500.0f);
CVAR_MINMAX(float, r_hdrPeakNits, 0.0f, BE1::CVar::Flag::Archive, "HDR peak luminance in nits (0 = use the display value)", 0.0f, 10000.0f);

// Texture
CVAR_MINMAX(int, r_textureFilter, 4, BE1::CVar::Flag::Archive, "texture filtering mode for material samplers", 0, static_cast<int>(RHI::TextureFilter::Count) - 1);
CVAR_MINMAX(int, r_textureMaxAnisotropy, 8, BE1::CVar::Flag::Archive, "maximum anisotropy for material samplers", 1, 16);
CVAR(int, r_textureStreamingStreamInDelay, 0, 0, "texture streaming frame delay before loading higher-resolution mips");
CVAR(int, r_textureStreamingMaxRequestsPerFrame, 256, 0, "maximum texture streaming requests per frame");
CVAR_MINMAX(int, r_textureStreamingMaxLevelReduction, 6, 0, "maximum mip level reduction for streaming textures", 0, 16);
CVAR(int, r_textureStreamingMinResidentMaxDimension, 64, 0, "minimum requested resident texture max dimension");

// MSAA
CVAR_MINMAX(int, r_msaa, 1, BE1::CVar::Flag::Archive, "MSAA sample count (1 = off, 2/4/8 = enabled)", 0, 8);

// TAA
CVAR(bool, r_taa, true, BE1::CVar::Flag::Archive, "enable temporal anti-aliasing");
CVAR(bool, r_taaJitter, true, 0, "enable temporal projection jitter");
CVAR_MINMAX(int, r_taaJitterSampleCount, 16, 0, "temporal projection jitter sample count", 1, 64);
CVAR_MINMAX(float, r_taaHistoryWeight, 0.95f, 0, "temporal anti-aliasing history blend weight", 0.0f, 1.0f);
CVAR_MINMAX(float, r_taaColorBoxSigma, 2.0f, 0, "temporal anti-aliasing variance color box sigma scale", 0.0f, 15.0f);
CVAR_MINMAX(float, r_taaSubpixelWeight, 0.5f, 0, "temporal anti-aliasing maximum subpixel current frame weight", 0.0f, 1.0f);
CVAR_MINMAX(float, r_taaLuminanceWeight, 0.25f, 0, "temporal anti-aliasing luminance mismatch history rejection weight", 0.0f, 1.0f);
CVAR_MINMAX(float, r_taaDepthFallbackThreshold, 1.0f, 0, "temporal anti-aliasing depth fallback linear depth threshold", 0.0f, 10000.0f);

// Hi-Z Occlusion Culling
CVAR(bool, r_hiZOcclusionCulling, false, 0, "enable Hi-Z occlusion culling");
CVAR(bool, r_hiZOcclusionCullingFreeze, false, 0, "freeze Hi-Z occlusion culling depth pyramid updates");
CVAR(bool, r_hiZDebugPreview, false, 0, "enable Hi-Z debug preview texture update");
CVAR_MINMAX(int, r_hiZDebugPreviewMipLevel, 0, 0, "Hi-Z debug preview mip level", 0, RenderHiZMaxLevelCount - 1);

// Mesh LOD
CVAR(bool, r_meshLOD, true, 0, "enable mesh LOD selection (0 = force LOD0, including explicit LOD requests)");
CVAR(float, r_meshLODPixelError2, 2.0f, 0, "estimated mesh LOD pixel error tolerance, <= 0 uses LOD0");

// Lighting
CVAR(bool, r_indirectLighting, true, 0, "enable environment lighting on surfaces and fog, and screen-space reflections on surfaces");
CVAR(bool, r_specularEnergyCompensation2, true, BE1::CVar::Flag::Archive, "use energy compensation for multiple scattering in a microfacet model");
CVAR(bool, r_specularAA, false, BE1::CVar::Flag::Archive, "enable screen-space specular anti-aliasing");
CVAR_MINMAX(float, r_specularAAVariance, 0.25f, BE1::CVar::Flag::Archive, "screen-space normal variance scale for specular anti-aliasing", 0.0f, 1.0f);
CVAR_MINMAX(float, r_specularAALimit, 0.2f, BE1::CVar::Flag::Archive, "maximum additive squared perceptual roughness for specular anti-aliasing", 0.0f, 1.0f);
CVAR(bool, r_lightCullingZBin, true, 0, "enable light Z-bin culling in forward lighting");
CVAR_MINMAX(int, r_lightCullingDebug, 0, 0, "light culling debug view (0 = off, 1 = tile mask, 2 = tile mask and Z-bin)", 0, 2);

// Shadows
CVAR(bool, r_shadows2, true, BE1::CVar::Flag::Archive, "enable shadows");
CVAR_MINMAX(int, r_shadowDebug, 0, 0, "shadow debug view (0 = off, 1 = visibility, 2 = coverage)", 0, 2);
CVAR_MINMAX(int, r_shadowMapQuality2, 2, BE1::CVar::Flag::Archive, "shadow map filter quality (0 = 1, 1 = 5, 2 = 9, 3 = 16 rotated Poisson comparisons)", 0, 3);
CVAR(bool, r_shadowMapRotationUseTexture, true, BE1::CVar::Flag::Archive, "use STBN rotation instead of a fixed-seed hash for Q3 Poisson shadows; animate with TAA (rebuilds shader pipelines)");

// Local Shadows
CVAR_MINMAX(int, r_shadowAtlasSize, 8192, 0, "local shadow atlas side length in texels; rounded down to a power of two when captured", 1024, 8192);
CVAR_MINMAX(int, r_shadowAtlasMaxTileResolution, 2048, 0, "maximum local shadow tile resolution including border (per face for point lights); rounded down to a power of two when captured", RenderFrameSettings::ShadowAtlasMinTileResolution, 2048);
CVAR_MINMAX(int, r_shadowAtlasMaxViews, 180, 0, "maximum local shadow views per camera (spot = 1, point = 6, 0 = disabled)", 0, 1024);
CVAR(bool, r_shadowAtlasLoadBalancing, true, BE1::CVar::Flag::Archive, "double the local shadow update interval for each halving of projected size below r_shadowMapUpdateMinProjectedSize");
CVAR_MINMAX(float, r_shadowMapProjectedSizeScaleSpot, 0.65f, 0, "projected light size multiplier for spot shadow resolution selection (does not affect the minimum projected size cutoff)", 0.125f, 4.0f);
CVAR_MINMAX(float, r_shadowMapProjectedSizeScalePoint, 0.5f, 0, "projected light size multiplier for point shadow resolution selection (does not affect the minimum projected size cutoff)", 0.125f, 4.0f);
CVAR_MINMAX(int, r_shadowMapUpdateMinProjectedSize, 512, 0, "minimum projected light size for every-frame Point/Spot shadow updates (unscaled long edge in internal render pixels)", RenderFrameSettings::LocalShadowMinProjectedSize, 16384);
CVAR_MINMAX(float, r_shadowMapFilterRadius, 2.25f, 0, "Point/Spot Q3 Poisson maximum sample radius in texels at 1024 resolution; adjusted for tile resolution (Q0/Q1/Q2 use fixed kernels)", RenderFrameSettings::ShadowMapReferenceMinRadius, RenderFrameSettings::ShadowMapReferenceMaxRadius);

// CSM
CVAR_MINMAX(int, r_csmResolution, 2048, BE1::CVar::Flag::Archive, "cascade shadow map resolution", 128, 8192);
CVAR_MINMAX(float, r_csmFilterRadius, 1.75f, 0, "CSM Q3 Poisson maximum sample radius in texels at 1024 resolution; adjusted for resolution and cascade scale (Q0/Q1/Q2 use fixed kernels)", RenderFrameSettings::ShadowMapReferenceMinRadius, RenderFrameSettings::ShadowMapReferenceMaxRadius);
CVAR_MINMAX(int, r_csmCount, 4, BE1::CVar::Flag::Archive, "active CSM cascade count", 1, RenderFrameSettings::CSMCascadeMaxCount);
CVAR_MINMAX(float, r_csmDistributionExponent, 3.1f, BE1::CVar::Flag::Archive, "CSM cascade length ratio (1 = uniform, larger values favor near detail)", 1.0f, 10.0f);
CVAR_MINMAX(float, r_csmMaxDistance, 400.0f, 0, "maximum CSM distance in world units (0 = disabled)", 0.0f, 10000.0f);
CVAR_MINMAX(float, r_csmBlendFraction, 0.05f, 0, "fraction of each CSM map's normalized safe coverage used for cascade blending", 0.0f, 0.16f);
CVAR(bool, r_csmDitheredTransition, true, 0, "use blue noise to sample one cascade per surface pixel or fog froxel in CSM transitions");
CVAR_MINMAX(float, r_csmFadeFraction, 0.1f, 0, "fraction of CSM receiver range used for distance fading", 0.01f, 1.0f);
CVAR_MINMAX(float, r_csmReceiverNormalBias, 2.0f, 0, "Maximum CSM normal offset in shadow texels", 0.0f, 2.0f);
CVAR(float, r_csmConstantDepthBiasFraction, 0.001f, 0, "CSM depth bias relative to cascade 0's depth range");
CVAR(float, r_csmSlopeScaledDepthBias, 1.0f, 0, "Depth slope multiplier for CSM bias");

// Atmosphere
CVAR_MINMAX(int, r_atmosphereTransmittanceLUTWidth, 256, BE1::CVar::Flag::Archive, "transmittance LUT width in texels", 2, 512);
CVAR_MINMAX(int, r_atmosphereTransmittanceLUTHeight, 64, BE1::CVar::Flag::Archive, "transmittance LUT height in texels", 2, 256);
CVAR_MINMAX(int, r_atmosphereTransmittanceLUTSampleCount, 64, BE1::CVar::Flag::Archive, "integration samples per transmittance ray", 1, 512);
CVAR_MINMAX(int, r_atmosphereMultipleScatteringLUTWidth, 32, BE1::CVar::Flag::Archive, "multiple scattering LUT width in texels", 2, 64);
CVAR_MINMAX(int, r_atmosphereMultipleScatteringLUTHeight, 32, BE1::CVar::Flag::Archive, "multiple scattering LUT height in texels", 2, 64);
CVAR_MINMAX(int, r_atmosphereMultipleScatteringLUTSampleCount, 32, BE1::CVar::Flag::Archive, "integration samples per multiple scattering direction (1-512)", 1, 512);
CVAR_MINMAX(int, r_atmosphereSkyViewLUTWidth, 192, BE1::CVar::Flag::Archive, "sky view LUT width in texels", 2, 768);
CVAR_MINMAX(int, r_atmosphereSkyViewLUTHeight, 108, BE1::CVar::Flag::Archive, "sky view LUT height in texels (rounded down to an even height)", 4, 432);
CVAR_MINMAX(int, r_atmosphereSkyViewLUTSampleCountMin, 4, BE1::CVar::Flag::Archive, "minimum samples per sky view ray", 1, 512);
CVAR_MINMAX(int, r_atmosphereSkyViewLUTSampleCountMax, 64, BE1::CVar::Flag::Archive, "maximum samples per sky view ray (at least the minimum)", 1, 512);
CVAR_MINMAX(float, r_atmosphereSkyViewLUTDistanceToSampleCountMax, 100.0f, BE1::CVar::Flag::Archive, "atmospheric path length at which sky view rays reach the maximum sample count (km)", 0.01f, 1000.0f);
CVAR_MINMAX(int, r_atmosphereAerialPerspectiveLUTWidth, 32, BE1::CVar::Flag::Archive, "aerial perspective LUT width in texels", 2, 128);
CVAR_MINMAX(int, r_atmosphereAerialPerspectiveLUTHeight, 32, BE1::CVar::Flag::Archive, "aerial perspective LUT height in texels", 2, 128);
CVAR_MINMAX(int, r_atmosphereAerialPerspectiveLUTSliceCount, 16, BE1::CVar::Flag::Archive, "aerial perspective LUT depth intervals (texture depth = slice count + 1)", 1, 64);
CVAR_MINMAX(float, r_atmosphereAerialPerspectiveLUTMaxDistance, 96.0f, BE1::CVar::Flag::Archive, "ray distance from the camera to the last aerial perspective LUT boundary (km)", 0.01f, 1000.0f);
CVAR_MINMAX(int, r_atmosphereAerialPerspectiveLUTSamplesPerSlice, 2, BE1::CVar::Flag::Archive, "integration samples added per aerial perspective LUT slice", 1, 8);
CVAR_MINMAX(int, r_atmosphereAerialPerspectiveMode, 0, BE1::CVar::Flag::Archive, "aerial perspective mode (0 = auto, 1 = LUT, 2 = ray marching)", 0, 2);
CVAR_MINMAX(int, r_atmosphereAerialPerspectiveRayMarchingSampleCountMin, 4, BE1::CVar::Flag::Archive, "minimum samples per aerial perspective ray", 1, 128);
CVAR_MINMAX(int, r_atmosphereAerialPerspectiveRayMarchingSampleCountMax, 32, BE1::CVar::Flag::Archive, "maximum samples per aerial perspective ray (at least the minimum)", 1, 128);
CVAR_MINMAX(float, r_atmosphereAerialPerspectiveRayMarchingDistanceToSampleCountMax, 100.0f, BE1::CVar::Flag::Archive, "atmospheric path length at which aerial perspective reaches the maximum sample count (km)", 0.01f, 1000.0f);

// Fog (Common)
CVAR_MINMAX(float, r_fogNearDepth, 0.0f, 0, "start depth for analytic height fog and volumetric fog (-view Z, meters)", 0.0f, 10000.0f);
CVAR_MINMAX(float, r_fogAnisotropy, 0.3f, 0, "shared Henyey-Greenstein anisotropy for height fog and local fog volumes", -0.9f, 0.9f);

// Volumetric fog
CVAR(bool, r_vfog, true, 0, "enable volumetric fog on opaque surfaces and sky");
CVAR_MINMAX(int, r_vfogTileBaseSize, 144, 0, "volumetric fog XY tile count per axis for a square viewport; total tile count is approximately this value squared, independent of render resolution", 16, 256);
CVAR_MINMAX(int, r_vfogSliceCount, 128, 0, "volumetric fog depth slice count", 8, 256);
CVAR_MINMAX(float, r_vfogFarDepth, 32.0f, 0, "volumetric fog end depth (-view Z, meters)", 0.01f, 10000.0f);
CVAR_MINMAX(float, r_vfogDepthDistributionScale, 4.4f, 0, "volumetric fog exponential depth distribution scale (meters); smaller values concentrate slices near the camera", 0.01f, 10000.0f);
CVAR(bool, r_vfogLocalVolumeFroxelCulling, true, 0, "enable per-froxel local fog volume bounds culling");
CVAR(bool, r_vfogShadows, true, 0, "apply shadow visibility to volumetric fog lighting");
CVAR_MINMAX(float, r_vfogLightDistanceBiasScale, 1.5f, 0, "volumetric fog local light distance bias relative to froxel size; 0 disables the bias", 0.0f, 4.0f);
CVAR(bool, r_vfogJitter, true, 0, "use STBN XYZ jitter for volumetric fog lighting samples; animate with temporal accumulation");
CVAR(bool, r_vfogTemporal, true, 0, "accumulate reprojected volumetric fog source history");
CVAR_MINMAX(float, r_vfogTemporalHistoryWeight, 0.9f, 0, "volumetric fog history weight before view-direction attenuation", 0.0f, 0.99f);
CVAR_MINMAX(int, r_vfogDebug, 0, 0, "volumetric fog debug output: 0 composite, 1 fog and aerial perspective optical depth (0-3, blue to red), 2 depth slices, 3 extinction coefficient, 4 scattering source, 5 accumulated scattering, 6 transmittance", 0, 6);
CVAR_MINMAX(int, r_vfogDebugSlice, 32, 0, "volumetric fog debug slice index (zero-based); modes 3-4 sample the slice, modes 5-6 sample its far boundary", 0, 255);

// Ambient Occlusion
CVAR_MINMAX(int, r_ao, 1, BE1::CVar::Flag::Archive, "ambient occlusion mode: 0 = off, 1 = GTAO", 0, 1);
CVAR_MINMAX(float, r_aoRadius, 0.5f, 0, "ambient occlusion radius in world units", 0.01f, 10.0f);
CVAR(bool, r_aoHalfResolution, true, BE1::CVar::Flag::Archive, "compute ambient occlusion at half resolution");
CVAR(bool, r_aoTemporalNoise, true, BE1::CVar::Flag::Archive, "vary the ambient occlusion sampling pattern each frame independently of TAA; AO debug keeps a fixed pattern");
CVAR(bool, r_aoMultiBounce, false, BE1::CVar::Flag::Archive, "approximate diffuse multi-bounce lighting for material and screen-space AO (recompiles shaders)");

// GTAO
CVAR_MINMAX(int, r_gtaoQuality, 2, BE1::CVar::Flag::Archive, "GTAO quality: 0 = low, 1 = medium, 2 = high, 3 = ultra", 0, 3);
CVAR_MINMAX(int, r_gtaoDenoisePasses, 2, BE1::CVar::Flag::Archive, "GTAO edge-aware denoise pass count", 0, 4);
CVAR(bool, r_gtao32BitDepth, false, BE1::CVar::Flag::Archive, "use 32-bit GTAO prefiltered depth instead of 16-bit");
CVAR_MINMAX(int, r_gtaoDebug, 0, 0, "GTAO debug source: 0 = off, 1 = final, 2 = raw, 3 = edges, 4..8 = depth mip 0..4", 0, 8);
CVAR_MINMAX(float, r_gtaoPower, 1.0f, BE1::CVar::Flag::Archive, "GTAO final visibility power", 0.25f, 4.0f);
CVAR_MINMAX(float, r_gtaoFalloffRange, 0.615f, 0, "GTAO effect falloff range", 0.0f, 1.0f);
CVAR_MINMAX(float, r_gtaoRadiusMultiplier, 1.457f, 0, "GTAO effect radius multiplier", 0.3f, 3.0f);
CVAR_MINMAX(float, r_gtaoSampleDistributionPower, 2.0f, 0, "GTAO sample distribution power", 1.0f, 3.0f);
CVAR_MINMAX(float, r_gtaoThinOccluderCompensation, 0.0f, 0, "GTAO thin occluder compensation", 0.0f, 1.0f);
CVAR_MINMAX(float, r_gtaoDepthMipSamplingOffset, 3.3f, 0, "GTAO depth mip sampling offset", 0.0f, 5.0f);

// SSR
CVAR(bool, r_ssr, true, BE1::CVar::Flag::Archive, "enable screen-space reflections");
CVAR_MINMAX(int, r_ssrResolutionMode, 1, BE1::CVar::Flag::Archive, "SSR resolution mode: 0 = full, 1 = half, 2 = quarter (per axis)", 0, 2);
CVAR(bool, r_ssrTransparent, true, BE1::CVar::Flag::Archive, "enable screen-space reflections on transparent surfaces");
CVAR_MINMAX(int, r_ssrDebug, 0, 0, "SSR debug source: 0 = off, 1 = raw reflection, 2 = upsampled reflection, 3 = trace status, 4 = history UV, 5 = confidence, 6 = iterations", 0, 6);
CVAR(bool, r_ssrDebugTransparent, false, 0, "debug transparent SSR instead of opaque SSR");
CVAR_MINMAX(int, r_ssrTraceMaxIterations, 64, 0, "screen-space reflection maximum Hi-Z traversal iterations", 1, 128);
CVAR_MINMAX(float, r_ssrTraceThickness, 0.5f, 0, "screen-space reflection hit thickness", 0.0f, 10.0f);
CVAR_MINMAX(float, r_ssrRayRoughnessScale, 0.5f, 0, "SSR GGX linear roughness scale for stochastic ray directions, balanced with cone filtering", 0.0f, 1.0f);
CVAR_MINMAX(float, r_ssrScreenEdgeFade, 0.025f, 0, "SSR screen-edge fade width relative to viewport height", 0.0f, 0.5f);
CVAR_MINMAX(float, r_ssrRoughnessFadeStart, 0.6f, 0, "SSR roughness where reflection confidence starts fading", 0.0f, 1.0f);
CVAR_MINMAX(float, r_ssrRoughnessFadeEnd, 0.8f, 0, "SSR roughness where reflection confidence reaches zero and tracing stops", 0.0f, 1.0f);
CVAR(bool, r_ssrTemporal, true, 0, "enable SSR temporal accumulation");
CVAR_MINMAX(float, r_ssrTemporalHistoryWeight, 0.95f, 0, "SSR temporal history weight", 0.0f, 0.99f);

// Tone Mapping
CVAR(bool, r_toneMapping, true, 0, "enable compute tone mapping");
CVAR(int, r_toneMapOp, 15, BE1::CVar::Flag::Archive, "tone mapping operator");
CVAR(float, r_toneMapLuminanceLogMin, -10.0f, 0, "tone mapping luminance histogram minimum log2 luminance");
CVAR(float, r_toneMapLuminanceLogMax, 2.0f, 0, "tone mapping luminance histogram maximum log2 luminance");
CVAR_MINMAX(float, r_toneMapLuminanceAdaptationRate, 1.1f, 0, "tone mapping luminance adaptation rate", 0.0f, 100.0f);
CVAR_MINMAX(float, r_toneMapMiddleGray, 0.18f, 0, "tone mapping middle gray", 0.0f, 10.0f);
CVAR_MINMAX(float, r_toneMapExposureCompensation, 0.0f, 0, "tone mapping exposure compensation in EV", -5.0f, 5.0f);
CVAR_MINMAX(float, r_toneMapMinExposureEV, -4.0f, 0, "tone mapping minimum automatic exposure in EV", -16.0f, 16.0f);
CVAR_MINMAX(float, r_toneMapMaxExposureEV, 4.0f, 0, "tone mapping maximum automatic exposure in EV", -16.0f, 16.0f);
CVAR_MINMAX(float, r_whiteBalanceTemperature, 6500.0f, 0, "white balance color temperature in Kelvin", 1000.0f, 15000.0f);

// Color Grading
CVAR(bool, r_colorGrading, false, 0, "enable 3D LUT color grading");
CVAR_MINMAX(float, r_colorGradingSaturation, 1.0f, 0, "color grading saturation", 0.0f, 2.0f);
CVAR_MINMAX(float, r_colorGradingContrast, 1.0f, 0, "color grading contrast", 0.0f, 2.0f);
CVAR_MINMAX(float, r_colorGradingGamma, 1.0f, 0, "color grading gamma", 0.1f, 4.0f);
CVAR_MINMAX(float, r_colorGradingGain, 1.0f, 0, "color grading gain", 0.0f, 4.0f);
CVAR_MINMAX(float, r_colorGradingTintR, 1.0f, 0, "color grading tint red multiplier", 0.0f, 2.0f);
CVAR_MINMAX(float, r_colorGradingTintG, 1.0f, 0, "color grading tint green multiplier", 0.0f, 2.0f);
CVAR_MINMAX(float, r_colorGradingTintB, 1.0f, 0, "color grading tint blue multiplier", 0.0f, 2.0f);

// Image Effects
CVAR_MINMAX(float, r_lensDistortion, 0.0f, 0, "lens distortion strength (positive = barrel, negative = pincushion)", -0.5f, 0.5f);
CVAR_MINMAX(float, r_chromaticAberration, 0.0f, 0, "chromatic aberration channel offset at the screen edge in pixels", 0.0f, 32.0f);
CVAR_MINMAX(float, r_vignette, 0.0f, 0, "vignette intensity", 0.0f, 1.0f);
CVAR(bool, r_dithering, true, 0, "enable final output dithering");

// Bloom
CVAR_MINMAX(int, r_bloom, 2, BE1::CVar::Flag::Archive, "bloom mode (0 = off, 1 = pyramid, 2 = convolution)", RenderBloomMode::Off, RenderBloomMode::Convolution);
CVAR_MINMAX(float, r_bloomThreshold, 0.9f, 0, "gamma-space bloom threshold on the brightest RGB channel", 0.0f, 100.0f);
CVAR_MINMAX(float, r_bloomIntensity, 0.1f, 0, "final bloom composite intensity", 0.0f, 1.0f);
CVAR_MINMAX(float, r_bloomDirtIntensity, 0.0f, BE1::CVar::Flag::Archive, "bloom dirt mask intensity", 0.0f, 10.0f);

// Pyramid Bloom
CVAR_MINMAX(int, r_pyramidBloomPrefilterQuality, 1, 0, "pyramid bloom prefilter quality (0 = low quality, 1 = high quality)", 0, 1);
CVAR_MINMAX(float, r_pyramidBloomScatter, 0.5f, 0, "pyramid bloom mip scatter weight", 0.0f, 1.0f);
CVAR_MINMAX(float, r_pyramidBloomPrefilterRadius, 1.25f, 0, "pyramid bloom prefilter sample radius", 0.0f, 10.0f);
CVAR_MINMAX(float, r_pyramidBloomDownsampleRadius, 1.0f, 0, "pyramid bloom downsample sample radius", 0.0f, 10.0f);
CVAR_MINMAX(float, r_pyramidBloomUpsampleRadius, 1.0f, 0, "pyramid bloom upsample sample radius", 0.0f, 10.0f);
CVAR_MINMAX(int, r_pyramidBloomMipCount, 8, 0, "pyramid bloom mip level count", 1, RenderPyramidBloomMaxLevelCount);

// Convolution Bloom
CVAR_MINMAX(float, r_convolutionBloomScreenPercentage, 25.0f, BE1::CVar::Flag::Archive, "target convolution bloom resolution as a percentage of the render size", 12.5f, 50.0f);
CVAR_MINMAX(int, r_convolutionBloomFFTMaxSize, 1024, BE1::CVar::Flag::Archive, "maximum convolution bloom FFT texture axis size", 256, 2048);
CVAR(bool, r_convolutionBloomCenterSeparation, true, 0, "keep the kernel's direct light at scene resolution and convolve only scattered light");
CVAR_MINMAX(float, r_convolutionBloomKernelScale, 1.0f, 0, "convolution bloom kernel scale", 0.01f, 10.0f);
CVAR_MINMAX(float, r_convolutionBloomPresetGain, 8.0f, 0, "convolution bloom normalized preset kernel gain", 0.0f, 10.0f);
CVAR_MINMAX(float, r_convolutionBloomApertureGain, 1.0f, 0, "convolution bloom normalized aperture kernel gain including radial glow", 0.0f, 10.0f);
CVAR(float, r_convolutionBloomKernelRotation, 0.0f, 0, "convolution bloom kernel rotation in degrees");
CVAR_MINMAX(float, r_convolutionBloomPaddingEnergy, 99.25f, 0, "percentage of energy used to bound each convolution bloom kernel for FFT padding", 90.0f, 100.0f);
CVAR_MINMAX(float, r_convolutionBloomPaddingTrim, 0.0675f, 0, "convolution bloom padding reduction as fraction of FFT size", 0.0f, 0.5f);
CVAR_MINMAX(float, r_convolutionBloomApertureScale, 0.35f, 0, "convolution bloom aperture size within the FFT domain", 0.02f, 1.0f);
CVAR_MINMAX(float, r_convolutionBloomDiffractionExponent, 1.0f, 0, "exponent of the aperture FFT magnitude (1 = amplitude, 2 = intensity)", 1.0f, 2.0f);
CVAR_MINMAX(float, r_convolutionBloomDispersionAmount, 1.0f, 0, "convolution bloom diffraction dispersion amount", 0.0f, 1.0f);
CVAR_MINMAX(float, r_convolutionBloomKernelContrast, 0.2f, 0, "aperture kernel contrast after dispersion (0 = unchanged)", -1.0f, 1.0f);
CVAR_MINMAX(float, r_convolutionBloomRadialGlowWeight, 0.24f, 0, "fraction of aperture kernel energy assigned to radial glow", 0.0f, 1.0f);
CVAR_MINMAX(float, r_convolutionBloomRadialGlowScale, 2.5f, 0, "radial glow Gaussian sigma multiplier independent of kernel scale (1 = about 0.633% of the longer screen dimension)", 0.25f, 4.0f);
CVAR(bool, r_convolutionBloomDebug, false, 0, "save convolution bloom kernel bounds debug image");

static uint32_t NormalizeMainRTSampleCount(int sampleCount) {
    return sampleCount >= 8 ? 8 : (sampleCount >= 4 ? 4 : (sampleCount >= 2 ? 2 : 1));
}

RenderFrameSettings CaptureRenderFrameSettings() {
    assert(BE1::Engine::IsInMainThread());

    RenderFrameSettings settings;

    settings.mainRTSampleCount = NormalizeMainRTSampleCount(r_msaa.Get());

    settings.atmosphereLUTSettings.transmittance.width = static_cast<uint32_t>(r_atmosphereTransmittanceLUTWidth.Get());
    settings.atmosphereLUTSettings.transmittance.height = static_cast<uint32_t>(r_atmosphereTransmittanceLUTHeight.Get());
    settings.atmosphereLUTSettings.transmittance.sampleCount = static_cast<uint32_t>(r_atmosphereTransmittanceLUTSampleCount.Get());
    settings.atmosphereLUTSettings.multipleScattering.width = static_cast<uint32_t>(r_atmosphereMultipleScatteringLUTWidth.Get());
    settings.atmosphereLUTSettings.multipleScattering.height = static_cast<uint32_t>(r_atmosphereMultipleScatteringLUTHeight.Get());
    settings.atmosphereLUTSettings.multipleScattering.sampleCount = static_cast<uint32_t>(r_atmosphereMultipleScatteringLUTSampleCount.Get());

    settings.atmosphereLUTSettings.skyView.width = static_cast<uint32_t>(r_atmosphereSkyViewLUTWidth.Get());
    settings.atmosphereLUTSettings.skyView.height = static_cast<uint32_t>(r_atmosphereSkyViewLUTHeight.Get()) & ~1u; // 짝수여야 한다.
    settings.atmosphereLUTSettings.skyView.sampleCountMin = static_cast<uint32_t>(r_atmosphereSkyViewLUTSampleCountMin.Get());
    settings.atmosphereLUTSettings.skyView.sampleCountMax = BE1::Max(settings.atmosphereLUTSettings.skyView.sampleCountMin, static_cast<uint32_t>(r_atmosphereSkyViewLUTSampleCountMax.Get()));
    settings.atmosphereLUTSettings.skyView.distanceToSampleCountMax = r_atmosphereSkyViewLUTDistanceToSampleCountMax.Get();

    settings.atmosphereLUTSettings.aerialPerspective.width = static_cast<uint32_t>(r_atmosphereAerialPerspectiveLUTWidth.Get());
    settings.atmosphereLUTSettings.aerialPerspective.height = static_cast<uint32_t>(r_atmosphereAerialPerspectiveLUTHeight.Get());
    settings.atmosphereLUTSettings.aerialPerspective.sliceCount = static_cast<uint32_t>(r_atmosphereAerialPerspectiveLUTSliceCount.Get());
    settings.atmosphereLUTSettings.aerialPerspective.maxDistance = r_atmosphereAerialPerspectiveLUTMaxDistance.Get();
    settings.atmosphereLUTSettings.aerialPerspective.samplesPerSlice = static_cast<uint32_t>(r_atmosphereAerialPerspectiveLUTSamplesPerSlice.Get());

    settings.apMode = static_cast<AerialPerspectiveMode>(r_atmosphereAerialPerspectiveMode.Get());
    settings.apRayMarchingSettings.sampleCountMin = static_cast<uint32_t>(r_atmosphereAerialPerspectiveRayMarchingSampleCountMin.Get());
    settings.apRayMarchingSettings.sampleCountMax = BE1::Max(settings.apRayMarchingSettings.sampleCountMin, static_cast<uint32_t>(r_atmosphereAerialPerspectiveRayMarchingSampleCountMax.Get()));
    settings.apRayMarchingSettings.distanceToSampleCountMax = r_atmosphereAerialPerspectiveRayMarchingDistanceToSampleCountMax.Get();

    settings.fogNearDepth = r_fogNearDepth.Get();
    settings.fogAnisotropy = r_fogAnisotropy.Get();
    settings.vfogEnabled = r_vfog.Get();
    settings.vfogTileBaseSize = static_cast<uint32_t>(r_vfogTileBaseSize.Get());
    settings.vfogSliceCount = static_cast<uint32_t>(r_vfogSliceCount.Get());
    settings.vfogFarDepth = r_vfogFarDepth.Get();
    settings.vfogDepthDistributionScale = r_vfogDepthDistributionScale.Get();
    settings.vfogLocalVolumeFroxelCulling = r_vfogLocalVolumeFroxelCulling.Get();
    settings.vfogShadows = r_vfogShadows.Get();
    settings.vfogLightDistanceBiasScale = r_vfogLightDistanceBiasScale.Get();
    settings.vfogJitter = r_vfogJitter.Get();
    settings.vfogTemporal = r_vfogTemporal.Get();
    settings.vfogTemporalHistoryWeight = r_vfogTemporalHistoryWeight.Get();
    settings.vfogDebugMode = static_cast<uint32_t>(r_vfogDebug.Get());
    settings.vfogDebugSlice = static_cast<uint32_t>(r_vfogDebugSlice.Get());

    settings.shadows = r_shadows2.Get();
    settings.shadowDebugMode = static_cast<uint32_t>(r_shadowDebug.Get());
    settings.shadowMapQuality = static_cast<uint32_t>(r_shadowMapQuality2.Get());

    // Atlas 크기와 타일 해상도는 예산을 초과하지 않도록 2 의 거듭제곱으로 내림한다.
    settings.shadowAtlasSize = BE1::Math::RoundDownPowerOfTwo(static_cast<uint32_t>(r_shadowAtlasSize.Get()));
    const uint32_t maxTileResolution = BE1::Min(settings.shadowAtlasSize, static_cast<uint32_t>(r_shadowAtlasMaxTileResolution.Get()));
    settings.shadowAtlasMaxTileResolution = BE1::Math::RoundDownPowerOfTwo(maxTileResolution);
    settings.shadowAtlasMaxViews = static_cast<uint32_t>(r_shadowAtlasMaxViews.Get());
    settings.shadowAtlasLoadBalancing = r_shadowAtlasLoadBalancing.Get();
    settings.shadowMapProjectedSizeScaleSpot = r_shadowMapProjectedSizeScaleSpot.Get();
    settings.shadowMapProjectedSizeScalePoint = r_shadowMapProjectedSizeScalePoint.Get();
    settings.shadowMapUpdateMinProjectedSize = static_cast<uint32_t>(r_shadowMapUpdateMinProjectedSize.Get());
    settings.shadowMapFilterRadius = r_shadowMapFilterRadius.Get();

    settings.csmResolution = static_cast<uint32_t>(r_csmResolution.Get());
    settings.csmFilterRadius = r_csmFilterRadius.Get();
    settings.csmCascadeCount = static_cast<uint32_t>(r_csmCount.Get());
    settings.csmDistributionExponent = r_csmDistributionExponent.Get();
    settings.csmMaxDistance = r_csmMaxDistance.Get();
    settings.csmBlendFraction = r_csmBlendFraction.Get();
    settings.csmDitheredTransition = r_csmDitheredTransition.Get();
    settings.csmFadeFraction = r_csmFadeFraction.Get();
    settings.csmReceiverNormalBias = r_csmReceiverNormalBias.Get();
    settings.csmConstantDepthBiasFraction = r_csmConstantDepthBiasFraction.Get();
    settings.csmSlopeScaledDepthBias = r_csmSlopeScaledDepthBias.Get();

    settings.taaJitterSampleCount = static_cast<uint32_t>(r_taaJitterSampleCount.Get());
    settings.hiZDebugPreviewMipLevel = static_cast<uint32_t>(r_hiZDebugPreviewMipLevel.Get());
    settings.lightCullingDebugMode = static_cast<uint32_t>(r_lightCullingDebug.Get());
    settings.toneMappingOperator = static_cast<uint32_t>(r_toneMapOp.Get());
    settings.pyramidBloomMipMaxLevelCount = static_cast<uint32_t>(r_pyramidBloomMipCount.Get());
    settings.convolutionBloomScreenScale = r_convolutionBloomScreenPercentage.Get() * 0.01f;
    settings.convolutionBloomFFTMaxSize = static_cast<uint32_t>(r_convolutionBloomFFTMaxSize.Get());
    settings.convolutionBloomCenterSeparation = r_convolutionBloomCenterSeparation.Get();
    settings.convolutionBloomPaddingEnergy = r_convolutionBloomPaddingEnergy.Get() / 100.0f;

    settings.bloomMode = static_cast<RenderBloomMode>(r_bloom.Get());

    settings.hdrPaperWhiteNits = r_hdrPaperWhiteNits.Get();
    settings.hdrPeakNits = r_hdrPeakNits.Get();

    settings.meshLOD = r_meshLOD.Get();
    settings.meshLODPixelError = r_meshLODPixelError2.Get();

    settings.toneMapLuminanceLogMin = r_toneMapLuminanceLogMin.Get();
    settings.toneMapLuminanceLogMax = BE1::Max(r_toneMapLuminanceLogMax.Get(), settings.toneMapLuminanceLogMin + 0.0001f);
    settings.toneMapLuminanceAdaptationRate = r_toneMapLuminanceAdaptationRate.Get();
    settings.toneMapMiddleGray = r_toneMapMiddleGray.Get();
    settings.toneMapExposureCompensation = r_toneMapExposureCompensation.Get();
    settings.toneMapMinExposureEV = r_toneMapMinExposureEV.Get();
    settings.toneMapMaxExposureEV = BE1::Max(r_toneMapMaxExposureEV.Get(), settings.toneMapMinExposureEV);
    settings.whiteBalanceTemperature = r_whiteBalanceTemperature.Get();

    settings.taaHistoryWeight = r_taaHistoryWeight.Get();
    settings.taaColorBoxSigma = r_taaColorBoxSigma.Get();
    settings.taaSubpixelWeight = r_taaSubpixelWeight.Get();
    settings.taaLuminanceWeight = r_taaLuminanceWeight.Get();
    settings.taaDepthFallbackThreshold = r_taaDepthFallbackThreshold.Get();

    settings.lensDistortion = r_lensDistortion.Get();
    settings.chromaticAberration = r_chromaticAberration.Get();
    settings.vignetteIntensity = r_vignette.Get();

    settings.bloomThreshold = BE1::Image::GammaToLinear(r_bloomThreshold.Get());
    settings.bloomSoftThreshold = settings.bloomThreshold * 0.5f;
    settings.bloomIntensity = r_bloomIntensity.Get();
    settings.bloomDirtIntensity = r_bloomDirtIntensity.Get();

    settings.pyramidBloomPrefilterQuality = static_cast<float>(r_pyramidBloomPrefilterQuality.Get());
    settings.pyramidBloomScatter = r_pyramidBloomScatter.Get();
    settings.pyramidBloomPrefilterRadius = r_pyramidBloomPrefilterRadius.Get();
    settings.pyramidBloomDownsampleRadius = r_pyramidBloomDownsampleRadius.Get();
    settings.pyramidBloomUpsampleRadius = r_pyramidBloomUpsampleRadius.Get();

    settings.convolutionBloomKernelScale = r_convolutionBloomKernelScale.Get();
    settings.convolutionBloomPresetGain = r_convolutionBloomPresetGain.Get();
    settings.convolutionBloomApertureGain = r_convolutionBloomApertureGain.Get();
    settings.convolutionBloomKernelRotation = r_convolutionBloomKernelRotation.Get();
    settings.convolutionBloomPaddingTrim = r_convolutionBloomPaddingTrim.Get();
    settings.convolutionBloomRadialGlowWeight = r_convolutionBloomRadialGlowWeight.Get();
    settings.convolutionBloomRadialGlowScale = r_convolutionBloomRadialGlowScale.Get();

    settings.skipViewCulling = r_skipViewCulling.Get();
    settings.skipDrawCamera2D = r_skipDrawCamera2D.Get();
    settings.skipDrawCamera3D = r_skipDrawCamera3D.Get();
    settings.skipPostProcess = r_skipPostProcess.Get();

    settings.showDebugLights = r_showLights2.Get();
    settings.showDebugLocalFogVolumes = r_showLocalFogVolumes.Get();
    settings.lightCullingZBin = r_lightCullingZBin.Get();
    settings.indirectLighting = r_indirectLighting.Get();
    settings.specularAA = r_specularAA.Get();
    settings.specularAAVariance = r_specularAAVariance.Get();
    settings.specularAALimit = r_specularAALimit.Get();

    settings.vsync = r_vsync.Get();
    settings.hdrOutput = r_hdrOutput.Get();

    settings.snapshotColorHalfRes = r_snapshotColorHalfRes.Get();
    settings.taa = r_taa.Get();
    settings.taaJitter = r_taaJitter.Get();

    settings.hiZOcclusionCulling = r_hiZOcclusionCulling.Get();
    settings.hiZOcclusionCullingFreeze = r_hiZOcclusionCullingFreeze.Get();
    settings.hiZDebugPreview = r_hiZDebugPreview.Get();

    settings.aoMode = static_cast<RenderAOMode>(r_ao.Get());
    settings.aoRadius = r_aoRadius.Get();
    settings.aoHalfResolution = r_aoHalfResolution.Get();
    settings.aoTemporalNoise = r_aoTemporalNoise.Get();

    settings.gtaoQuality = static_cast<uint32_t>(r_gtaoQuality.Get());
    settings.gtaoDenoisePasses = static_cast<uint32_t>(r_gtaoDenoisePasses.Get());
    settings.gtao32BitDepth = r_gtao32BitDepth.Get();
    settings.gtaoDebug = static_cast<uint32_t>(r_gtaoDebug.Get());
    settings.gtaoPower = r_gtaoPower.Get();
    settings.gtaoFalloffRange = r_gtaoFalloffRange.Get();
    settings.gtaoRadiusMultiplier = r_gtaoRadiusMultiplier.Get();
    settings.gtaoSampleDistributionPower = r_gtaoSampleDistributionPower.Get();
    settings.gtaoThinOccluderCompensation = r_gtaoThinOccluderCompensation.Get();
    settings.gtaoDepthMipSamplingOffset = r_gtaoDepthMipSamplingOffset.Get();

    settings.ssr = r_ssr.Get();
    settings.ssrResolutionMode = static_cast<uint32_t>(r_ssrResolutionMode.Get());
    settings.ssrTransparent = r_ssrTransparent.Get();
    settings.ssrTemporal = r_ssrTemporal.Get();
    settings.ssrDebugMode = static_cast<uint32_t>(r_ssrDebug.Get());
    settings.ssrDebugTransparent = r_ssrDebugTransparent.Get();
    settings.ssrTraceMaxIterations = r_ssrTraceMaxIterations.Get();
    settings.ssrTraceThickness = r_ssrTraceThickness.Get();
    settings.ssrRayRoughnessScale = r_ssrRayRoughnessScale.Get();
    settings.ssrScreenEdgeFade = r_ssrScreenEdgeFade.Get();
    settings.ssrRoughnessFadeEnd = r_ssrRoughnessFadeEnd.Get();
    settings.ssrRoughnessFadeStart = BE1::Min(r_ssrRoughnessFadeStart.Get(), settings.ssrRoughnessFadeEnd);
    settings.ssrTemporalHistoryWeight = r_ssrTemporalHistoryWeight.Get();

    settings.toneMapping = r_toneMapping.Get();
    settings.colorGrading = r_colorGrading.Get();
    settings.dithering = r_dithering.Get();

    return settings;
}
