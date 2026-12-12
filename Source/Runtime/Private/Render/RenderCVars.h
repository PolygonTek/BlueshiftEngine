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

BE_NAMESPACE_BEGIN

/*
-------------------------------------------------------------------------------

    Render Console Variables

-------------------------------------------------------------------------------
*/

extern TCVar<int>           r_colorBits;
extern TCVar<int>           r_depthBits;
extern TCVar<int>           r_stencilBits;
extern TCVar<int>           r_multiSamples;

extern TCVar<bool>          r_sRGB;
extern TCVar<float>         r_gamma;
extern TCVar<int>           r_swapInterval;

extern TCVar<int>           r_dynamicVertexCacheSize;
extern TCVar<int>           r_dynamicIndexCacheSize;
extern TCVar<int>           r_dynamicUniformCacheSize;

extern TCVar<int>           r_fastSkinning;
extern TCVar<int>           r_vertexTextureUpdate;

extern TCVar<int>           r_shadows;
extern TCVar<int>           r_shadowMapSize;
extern TCVar<float>         r_shadowMapFilterSize;
extern TCVar<int>           r_shadowCubeMapSize;
extern TCVar<float>         r_shadowCubeMapZNear;
extern TCVar<bool>          r_shadowCubeMapFloat;
extern TCVar<int>           r_shadowMapQuality;
extern TCVar<bool>          r_shadowMapCropAlign;

extern TCVar<int>           r_CSM_count;
extern TCVar<float>         r_CSM_maxDistance;
extern TCVar<bool>          r_CSM_pancaking;
extern TCVar<float>         r_CSM_nonCachedDistance;
extern TCVar<float>         r_CSM_updateRatio;
extern TCVar<int>           r_CSM_selectionMethod;
extern TCVar<float>         r_CSM_splitLambda;
extern TCVar<bool>          r_CSM_blend;
extern TCVar<float>         r_CSM_offsetFactor0;
extern TCVar<float>         r_CSM_offsetFactor1;
extern TCVar<float>         r_CSM_offsetFactor2;
extern TCVar<float>         r_CSM_offsetFactor3;
extern TCVar<float>         r_CSM_offsetUnits0;
extern TCVar<float>         r_CSM_offsetUnits1;
extern TCVar<float>         r_CSM_offsetUnits2;
extern TCVar<float>         r_CSM_offsetUnits3;
extern TCVar<int>           r_optimizedShadowProjection;

extern TCVar<bool>          r_HOM;
extern TCVar<bool>          r_HOM_debug;

extern TCVar<float>         r_ambientScale;
extern TCVar<float>         r_lightScale;
extern TCVar<bool>          r_indirectLit;
extern TCVar<bool>          r_specularEnergyCompensation;

extern TCVar<bool>          r_probeBlending;
extern TCVar<bool>          r_probeBoxProjection;
extern TRangedCVar<int>     r_probeBakeBounces;

extern TCVar<float>         r_offsetFactor;
extern TCVar<float>         r_offsetUnits;
extern TCVar<int>           r_queryWaitFrames;
extern TCVar<int>           r_instancing;
extern TCVar<int>           r_maxInstancingCount;
extern TCVar<float>         r_meshLODPixelError;

extern TCVar<int>           r_HDR;
extern TCVar<int>           r_HDR_debug;
extern TCVar<bool>          r_HDR_toneMapping;
extern TCVar<int>           r_HDR_toneMapOp;
extern TCVar<float>         r_HDR_middleGray;
extern TCVar<float>         r_HDR_brightLevel;
extern TCVar<float>         r_HDR_brightMax;
extern TCVar<float>         r_HDR_brightThreshold;
extern TCVar<float>         r_HDR_brightOffset;
extern TCVar<float>         r_HDR_bloomScale;

extern TCVar<bool>          r_sunShafts;
extern TRangedCVar<float>   r_sunShafts_scale;

extern TCVar<bool>          r_SSAO;
extern TCVar<int>           r_SSAO_quality;
extern TCVar<int>           r_SSAO_blur;
extern TCVar<float>         r_SSAO_radius;
extern TCVar<float>         r_SSAO_validRange;
extern TCVar<float>         r_SSAO_threshold;
extern TCVar<float>         r_SSAO_power;
extern TCVar<float>         r_SSAO_intensity;

extern TCVar<bool>          r_DOF;
extern TCVar<float>         r_DOF_cocScale;
extern TCVar<float>         r_DOF_focalDistance;
extern TCVar<float>         r_DOF_maxBlurNear;
extern TCVar<float>         r_DOF_maxBlurFar;
extern TCVar<float>         r_DOF_noBlurFraction;

extern TCVar<int>           r_motionBlur;
extern TCVar<float>         r_motionBlur_ShutterSpeed;
extern TCVar<float>         r_motionBlur_Scale;
extern TCVar<float>         r_motionBlur_MaxBlur;
extern TCVar<float>         r_motionBlur_CameraAngleThreshold;

extern TCVar<bool>          r_useDepthClamp;
extern TCVar<bool>          r_useDepthBoundTest;
extern TCVar<bool>          r_useDepthPrePass;
extern TCVar<bool>          r_useDeferredLighting;
extern TCVar<bool>          r_useTwoSidedStencil;
extern TCVar<bool>          r_useLightScissors;
extern TCVar<bool>          r_useLightOcclusionQuery;
extern TCVar<bool>          r_usePostProcessing;

extern TCVar<bool>          r_skipBackEnd;
extern TCVar<bool>          r_skipBasePass;
extern TCVar<bool>          r_skipShadowAndLitPass;
extern TCVar<bool>          r_skipFogLights;
extern TCVar<bool>          r_skipBlendPass;
extern TCVar<bool>          r_skipFinalPass;

extern TCVar<bool>          r_showBufferCache;
extern TCVar<bool>          r_showBufferCacheTiming;
extern TCVar<int>           r_showAABB;
extern TCVar<int>           r_showDynamicAABBTree;
extern TCVar<int>           r_showDynamicAABBTreeMinDepth;
extern TCVar<int>           r_showDynamicAABBTreeMaxDepth;
extern TCVar<int>           r_showWireframe;
extern TCVar<int>           r_showSkeleton;
extern TCVar<int>           r_showTextures;
extern TCVar<int>           r_showRenderTarget;
extern TCVar<bool>          r_showRenderTarget_fullscreen;
extern TCVar<int>           r_showShadows;
extern TCVar<bool>          r_showBloom;
extern TCVar<int>           r_showLights;
extern TCVar<int>           r_showLightScissorRects;

extern TCVar<bool>          r_drawEntities;
extern TCVar<bool>          r_noSubView;
extern TCVar<bool>          r_subViewOnly;
extern TCVar<bool>          r_singleTriangle;

BE_NAMESPACE_END
