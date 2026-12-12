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
#include "Core/CVar.h"

BE_NAMESPACE_BEGIN

CVAR(int, r_colorBits, 32, CVar::Flag::Archive, "number of color bits");
CVAR(int, r_depthBits, 24, CVar::Flag::Archive, "number of depth bits");
CVAR(int, r_stencilBits, 8, CVar::Flag::Archive, "number of stencil bits");
CVAR(int, r_multiSamples, 0, CVar::Flag::Archive, "number of antialiasing samples");

CVAR(bool, r_sRGB, true, 0, "enable sRGB color calibration");
CVAR(float, r_gamma, 1.0f, CVar::Flag::Archive, "changes gamma tables");
CVAR(int, r_swapInterval, 0, CVar::Flag::Archive, "control vsync, 0 = no vsync, 1 = vsync, -1 = adaptive vsync");
CVAR(int, r_dynamicVertexCacheSize, 0x800000, 0, "size of dynamic vertex buffer");
CVAR(int, r_dynamicIndexCacheSize, 0x300000, 0, "size of dynamic index buffer");
CVAR(int, r_dynamicUniformCacheSize, 0x200000, 0, "size of dynamic uniform buffer");

CVAR(int, r_fastSkinning, 2, CVar::Flag::Archive, "matrix skinning calculation, 0 = CPU skinning, 1 = VS skinning, 2 = VTF skinning");
CVAR(int, r_vertexTextureUpdate, 2, CVar::Flag::Archive, "texel fetch buffer, 0 = direct copy, 1 = PBO, 2 = TBO");

CVAR(int, r_shadows, 1, CVar::Flag::Archive, "enable shadows, 1 = shadow map");
CVAR(int, r_shadowMapSize, 1024, CVar::Flag::Archive, "directional/projected shadow map size");
CVAR(float, r_shadowMapFilterSize, 1.0f, CVar::Flag::Archive, "shadow map blurring filter size in centi-meter unit");
CVAR(int, r_shadowCubeMapSize, 2048, CVar::Flag::Archive, "virtual shadow cube map size of each face");
CVAR(float, r_shadowCubeMapZNear, 0.04f, 0, "");
CVAR(bool, r_shadowCubeMapFloat, false, CVar::Flag::Archive, "use float texture for shadow cube map");
CVAR(int, r_shadowMapQuality, 1, CVar::Flag::Archive, "shadow map PCF level, 0 = PCFx1, 1 = PCFx5, 2 = PCFx9, 3 = PCFx16 (randomly jittered sample)");
CVAR(bool, r_shadowMapCropAlign, true, 0, "");

CVAR(int, r_CSM_count, 4, CVar::Flag::Archive, "");
CVAR(float, r_CSM_maxDistance, 150.0f, 0, "");
CVAR(bool, r_CSM_pancaking, false, 0, "");
CVAR(float, r_CSM_nonCachedDistance, 50.0f, 0, "");
CVAR(float, r_CSM_updateRatio, 1.0f, 0, "");
CVAR(int, r_CSM_selectionMethod, 1, 0, "cascade selection method, 0 = z-based selection, 1 = map-based selection");
CVAR(float, r_CSM_splitLambda, 0.9f, 0, "");
CVAR(bool, r_CSM_blend, true, 0, "");
CVAR(float, r_CSM_offsetFactor0, 5.0f, 0, "scale value for CSM0 drawing");
CVAR(float, r_CSM_offsetFactor1, 4.0f, 0, "scale value for CSM1 drawing");
CVAR(float, r_CSM_offsetFactor2, 3.0f, 0, "scale value for CSM2 drawing");
CVAR(float, r_CSM_offsetFactor3, 2.0f, 0, "scale value for CSM3 drawing");
CVAR(float, r_CSM_offsetUnits0, 1000.0f, 0, "bias value added to depth test for CSM0 drawing");
CVAR(float, r_CSM_offsetUnits1, 500.0f, 0, "bias value added to depth test for CSM1 drawing");
CVAR(float, r_CSM_offsetUnits2, 250.0f, 0, "bias value added to depth test for CSM2 drawing");
CVAR(float, r_CSM_offsetUnits3, 125.0f, 0, "bias value added to depth test for CSM3 drawing");
CVAR(int, r_optimizedShadowProjection, 1, 0, "");

CVAR(bool, r_HOM, false, 0, "use hierarchical occlusion map culling");
CVAR(bool, r_HOM_debug, false, 0, "");

CVAR(float, r_ambientScale, 0.5f, CVar::Flag::Archive, "ambient intensities are mutipled by this");
CVAR(float, r_lightScale, 1.0f, CVar::Flag::Archive, "all light intensities are multiplied by this");
CVAR(bool, r_indirectLit, true, CVar::Flag::Archive, "use indirect lighting");
CVAR(bool, r_specularEnergyCompensation, false, CVar::Flag::Archive, "use energy compensation for multiple scattering in a microfacet model");

CVAR(bool, r_probeBlending, true, CVar::Flag::Archive, "use blending probe lighting");
CVAR(bool, r_probeBoxProjection, true, CVar::Flag::Archive, "use box projected cubemap");
CVAR_MINMAX(int, r_probeBakeBounces, 2, CVar::Flag::Archive, "", 1, 5);

CVAR(float, r_offsetFactor, 1.0f, 0, "polygon offset parameter");
CVAR(float, r_offsetUnits, 2.0f, 0, "polygon offset parameter");
CVAR(int, r_queryWaitFrames, 10, 0, "");
CVAR(int, r_instancing, 2, CVar::Flag::Archive, "");
CVAR(int, r_maxInstancingCount, 1024, CVar::Flag::Archive, "");
CVAR(float, r_meshLODPixelError, 2.0f, 0, "estimated mesh LOD pixel error tolerance, <= 0 uses LOD0");

CVAR(int, r_HDR, 2, CVar::Flag::Archive, "HDR rendering type, 0 = no HDR, 1 = FP11 or FP16, 2 = FP16, 3 = FP32");
CVAR(int, r_HDR_debug, 0, 0, "");
CVAR(float, r_HDR_bloomScale, 1.0f, 0, "");
CVAR(bool, r_HDR_toneMapping, true, 0, "");
CVAR(int, r_HDR_toneMapOp, 9, 0, "0 = Linear, 1 = Exponential, 2 = Logarithmic, 3 = Drago Logarithmic, 4 = Reinhard, 5 = Reinhard Extended, 6 = Filmic ALU, 7 = Flimic ACES, 8 = Filmic Unreal, 9 = Filmic Uncharted 2");
CVAR(float, r_HDR_middleGray, 0.18f, 0, "key value for tone mapping [0.045, 0.72]");
CVAR(float, r_HDR_brightLevel, 0.18f, 0, "");
CVAR(float, r_HDR_brightMax, 0.8f, 0, "");
CVAR(float, r_HDR_brightThreshold, 5.0f, 0, "");
CVAR(float, r_HDR_brightOffset, 10.0f, 0, "");

CVAR(bool, r_sunShafts, true, CVar::Flag::Archive, "sun shaft");
CVAR_MINMAX(float, r_sunShafts_scale, 16.0f, 0, "sun shaft scale", 1.0f, 64.0f);

CVAR(bool, r_SSAO, true, CVar::Flag::Archive, "screen space ambient occlusion");
CVAR(int, r_SSAO_quality, 2, CVar::Flag::Archive, "");
CVAR(int, r_SSAO_blur, 1, CVar::Flag::Archive, "");
CVAR(float, r_SSAO_radius, 64.0f, 0, "SSAO occlusion maximum ray radius in centi-meter unit");
CVAR(float, r_SSAO_validRange, 32.0f, 0, "SSAO valid range in centi-meter unit");
CVAR(float, r_SSAO_threshold, 4.0f, 0, "SSAO threshold in centi-meter unit");
CVAR(float, r_SSAO_power, 0.2f, 0, "");
CVAR(float, r_SSAO_intensity, 1.0f, 0, "");

CVAR(bool, r_DOF, false, CVar::Flag::Archive, "depth of field");
CVAR(float, r_DOF_cocScale, 1.0f, 0, "");
CVAR(float, r_DOF_focalDistance, 100.0f, 0, "");
CVAR(float, r_DOF_maxBlurNear, 10.0f, 0, "");
CVAR(float, r_DOF_maxBlurFar, 1024.0f, 0, "");
CVAR(float, r_DOF_noBlurFraction, 0.3f, 0, "");

CVAR(int, r_motionBlur, 0, CVar::Flag::Archive, "motion blur, 0 = no blur, 1 = camera motion blur, 2 = object motion blur, 3 = camera & object motion blur");
CVAR(float, r_motionBlur_ShutterSpeed, 0.0167f, 0, "camera shutter speed, default are 60hz");
CVAR(float, r_motionBlur_CameraAngleThreshold, 1.2f, 0, "");
CVAR(float, r_motionBlur_Scale, 1.0f, 0, "");
CVAR(float, r_motionBlur_MaxBlur, 0.024f, 0, "");

CVAR(bool, r_useDepthClamp, true, 0, "use depth clamp instead of no-far-clip-plane trick");
CVAR(bool, r_useDepthBoundTest, true, 0, "use depth bounds test to reduce shadow fill");
CVAR(bool, r_useDepthPrePass, true, CVar::Flag::Archive, "");
CVAR(bool, r_useDeferredLighting, false, CVar::Flag::Archive, "");
CVAR(bool, r_useTwoSidedStencil, true, 0, "do stencil shadows in one pass with different ops on each side");
CVAR(bool, r_useLightScissors, true, 0, "use custom scissor rectangle for each light");
CVAR(bool, r_useLightOcclusionQuery, false, 0, "");
CVAR(bool, r_usePostProcessing, true, CVar::Flag::Archive, "");

CVAR(bool, r_skipBackEnd, false, 0, "don't draw anything");
CVAR(bool, r_skipBasePass, false, 0, "skip base draw pass");
CVAR(bool, r_skipShadowAndLitPass, false, 0, "skip shadow and lighting pass");
CVAR(bool, r_skipFogLights, false, 0, "skip fog lights");
CVAR(bool, r_skipBlendLights, false, 0, "skip blend lights");
CVAR(bool, r_skipBlendPass, false, 0, "skip alpha blending draw pass");
CVAR(bool, r_skipFinalPass, false, 0, "skip final draw pass");

CVAR(bool, r_showBufferCache, false, 0, "print dynamic buffer usage every frame");
CVAR(bool, r_showBufferCacheTiming, true, 0, "print dynamic buffer map/unmap timing every frame");
CVAR(int, r_showAABB, 0, 0, "show axis-aligned bounding boxes");
CVAR(int, r_showDynamicAABBTree, 0, 0, "show dynamic AABB tree (1: depth tested, 2: through walls)");
CVAR(int, r_showDynamicAABBTreeMinDepth, 0, 0, "");
CVAR(int, r_showDynamicAABBTreeMaxDepth, 10, 0, "");
CVAR(int, r_showWireframe, 0, 0, "show wireframe");
CVAR(int, r_showSkeleton, 0, 0, "show skeleton");
CVAR(int, r_showTextures, 0, 0, "show textures");
CVAR(int, r_showRenderTarget, 0, 0, "show render target texture");
CVAR(bool, r_showRenderTarget_fullscreen, false, 0, "show render target texture fullscreen");
CVAR(int, r_showShadows, 0, 0, "draw shadow visualization");
CVAR(bool, r_showBloom, false, 0, "draw bloom color");
CVAR(int, r_showLights, 0, 0, "");
CVAR(int, r_showLightScissorRects, 0, 0, "");

CVAR(bool, r_drawEntities, true, 0, "");
CVAR(bool, r_noSubView, false, 0, "");
CVAR(bool, r_subViewOnly, false, 0, "");
CVAR(bool, r_singleTriangle, false, 0, "only draw a single triangle per primitive");

BE_NAMESPACE_END
