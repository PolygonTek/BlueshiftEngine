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

#include "RHI/RHI.h"
#include "Math/Matrix3x4.h"
#include "Math/Matrix4.h"
#include "Math/AABB.h"
#include "Math/Frustum.h"
#include "Math/OBB.h"
#include "Math/Plane.h"
#include "Shaders/ShaderInterop.h"
#include "Shaders/Ocean/OceanInterop.h"
#include "Shaders/Fog/FogInterop.h"
#include "ShaderPipeline/GraphicsPipelineDesc.h"
#include "ShaderPipeline/ShaderFeatureSet.h"
#include "ShaderPipeline/VertexInputLayoutFactory.h"
#include "Mesh/SubMesh.h"
#include "Frontend/RenderObject.h"
#include "Frontend/RenderCamera.h"
#include "Frontend/RenderLight.h"
#include "Frontend/LocalFogVolume.h"
#include "RenderFrameSettings.h"
#include "Atmosphere/AtmosphereSkyViewLUT.h"
#include "Atmosphere/AtmosphereAerialPerspectiveLUT.h"
#include "Atmosphere/AtmosphereTransmittanceLUT.h"
#include "Atmosphere/AtmosphereMultipleScatteringLUT.h"
#include "Shadow/ShadowAtlas.h"
#include "ScreenSpace/ScreenSpaceAOResources.h"
#include "ScreenSpace/SSRHiZResources.h"
#include "ScreenSpace/SSRSceneColorHistoryResources.h"
#include "ScreenSpace/HiZResources.h"
#include "PostProcess/BloomResources.h"
#include "Ocean/GpuOcean.h"
#include "Ocean/GpuOceanSurface.h"
#include "DebugDrawPipeline.h"

class Font;
class Material;
class MeshInstance;
class Texture;

enum class FrameSurfFlag : uint8_t {
    None                            = 0,
    CameraVisible                   = BIT(0),   ///< Surface is visible by camera
    ShowWires                       = BIT(1),
    SkipSelection                   = BIT(2),
    Skybox                          = BIT(3)
};

constexpr std::true_type EnableBitmaskEnum(FrameSurfFlag) noexcept { return {}; }

// Frame* 는 해당 프레임의 렌더링을 위해 구성한 CPU 데이터다.
// 카메라별 데이터는 같은 원본 객체라도 view 마다 별도로 생성한다.
// 참조하는 공유 GPU 리소스는 별도 소유자가 관리하며 여러 프레임에 걸쳐 재사용할 수 있다.
struct FrameLight;
struct FrameSkinnedMesh;

struct FrameSurf {
    using Flag = FrameSurfFlag;

    const FrameObject *             space;
    uint32_t                        index;
    float                           viewZ = 0.0f;           ///< 소팅용 카메라 뷰 공간 깊이 (카메라 전방은 음수)

    const Material *                material;
    uint32_t                        shaderMaterialIndex;
    ShaderFeatureSet                baseFeatureSet;

    const SubMesh *                 subMesh;
    uint32_t                        numIndexes;
    uint8_t                         lodLevel;

    Flag                            flags;
    uint8_t                         shadowCascadeMask;      ///< 이 surface 를 그릴 directional shadow cascade bit mask.
};

static_assert(SubMesh::MaxLODLevel <= UINT8_MAX, "FrameSurf lodLevel must represent every LOD level");

struct DrawSurf2 {
    const FrameSurf *               frameSurf;
    uint64_t                        sortKey;

    VertexInputLayoutId             inputLayoutId;
    RHI::PipelineState *            pso;
};

enum class RenderPassType : uint8_t {
    Prepass,
    Shadow,
    Opaque,
    Skybox,
    TransparentSSRPrepass,
    Transparent,
    Gui
};

struct RenderPass {
    RenderPassType                  type;
    GraphicsPipelineDesc            graphicsPipelineDesc;
    ShaderFeatureSet                featureSet;
    VertexInputLayoutId             baseInputLayoutId;

    uint32_t                        maxDrawSurfs;
    uint32_t                        numDrawSurfs;
    const DrawSurf2 **              drawSurfs;
    DrawSurf2 *                     drawSurfStorage;

    void                            AddDrawSurf(const FrameSurf *frameSurf, uint64_t sortKey, VertexInputLayoutId inputLayoutId, RHI::PipelineState *pso);
};

// XY 범위는 border 를 포함하고, XY 중심은 texel grid 에 snap 된다.
// Z 범위는 receiver sphere 와 깊이 여유분으로 정한다.
struct CSMCascade {
    BE1::Vec3                       lightSpaceCenter;               ///< 광원 공간에서 caster 컬링에 사용할 shadow map 투영 영역의 중심.
    BE1::Vec3                       lightSpaceExtents;              ///< 광원 축별 shadow map 투영 영역의 반경 (Forward, Left, Up).
    float                           worldUnitsPerTexel = 0.0f;      ///< shadow-map texel 하나가 차지하는 world-space 길이.
    RHI::ViewID                     depthDSV = RHI::ViewID::InvalidID;
    ALIGN_AS32 BE1::Mat4            viewProjMatrix;                 ///< shadow-map view-projection matrix.
    RenderPass                      renderPass {};

    CSMCascade() { renderPass.type = RenderPassType::Shadow; }
};

struct FrameCascadedShadow {
    // cascade i 가 단독으로 처리할 수 있는 i+1 의 caster 범위. 광원 축 기준이며 전환 영역은 제외한다.
    struct CascadeOverlap {
        float                       halfWidth;                      ///< border, blend 영역과 샘플링 여유를 제외한 XY 반폭.
        float                       planeOffsets[6];                ///< cascade 의 깊이 범위 밖에 receiver 가 있는지 검사할 때 쓰는 뷰 평면별 오프셋.
    };

    uint32_t                        cascadeCount = 0;
    CSMCascade                      cascades[RenderFrameSettings::CSMCascadeMaxCount];
    CascadeOverlap                  overlaps[RenderFrameSettings::CSMCascadeMaxCount - 1];
    float                           splitDistances[RenderFrameSettings::CSMCascadeMaxCount + 1] = {};
    
    BE1::Mat3                       lightAxis;
    BE1::Plane                      lightSpaceViewPlanes[6];        ///< 광원 공간의 카메라 view planes

    ShaderCSMData                   shaderData {};                  ///< 메인 조명 패스에서 사용할 샘플링 데이터.
    RHI::Texture *                  depthTexture = nullptr;         ///< RenderContext 소유 shadow texture 에 대한 비소유 참조.

    void                            PrepareCasterCulling(const RenderFrameSettings &settings, const float *filterRadii, float viewMargin);

                                    // 이 caster 를 그릴 cascade 의 비트 마스크를 반환한다.
    uint8_t                         FilterCasterCascadeMask(const BE1::AABB &casterWorldBounds, uint8_t cascadeMask) const;

private:
    bool                            IsShadowFullyCovered(uint32_t cascadeIndex, const BE1::Vec3 &casterCenter, const BE1::Vec3 &casterExtents) const;
    bool                            CullCasterForCascade(uint32_t cascadeIndex, const BE1::Vec3 &casterCenter, const BE1::Vec3 &casterExtents) const;
};

static_assert(ShaderCSMCascadeMaxCount == RenderFrameSettings::CSMCascadeMaxCount, "CPU and shader cascade counts must match");

struct FrameLocalShadow {
    const FrameLight *              light = nullptr;
    SharedPtr<ShadowAtlas::RenderState> renderState;                // 프레임이 공유 렌더링 상태의 수명을 보장한다.
    bool                            hasValidDepth = false;          // 이 프레임에서 depth 를 사용할 수 있는지 여부. 갱신/재사용 결과는 백엔드에서 확정한다.
    bool                            updateDepth = false;            // 이번 프레임에 depth 를 갱신할 지 여부
    BE1::Vec3                       pointOrigin = BE1::Vec3::zero;  // Point depth 기록 당시의 위치. 현재 조명 위치와 별도로 유지한다.
    BE1::Vec2                       depthScaleBias = BE1::Vec2::zero; // Point/Spot depth = depthScaleBias.x + depthScaleBias.y / d (전방 거리).
    float                           squaredRadius = 0.0f;           // 포인트 라이트의 반경 제곱
    float                           viewPlaneToOriginDistances[6];  // 각 view volume 평면에서 광원까지 거리
    uint32_t                        firstShadowView = 0;            // FrameShadowAtlas::shadowViews 의 첫번째 index
    uint32_t                        numShadowViews = 0;             // shadow view 개수 (Spot: 1, Point: 6)
    uint32_t                        requestedResolution = 0;        // 요청한 해상도
    uint32_t                        resolution = 0;                 // 할당된 해상도 (border 포함)
};

struct FrameLocalShadowView {
    ALIGN_AS32 BE1::Mat4            viewProjMatrix;
    BE1::Frustum                    frustum;                        // shadow view frustum
    BE1::Plane                      frustumPlanes[6];               // shadow view frustum planes
    BE1::Rect                       tileRect;                       // border 를 포함한 atlas 내 물리적 영역
    uint32_t                        borderTexels = 0;               // 한쪽 border texel 수. shadow map 의 valid area 한 변은 tileRect.w - 2 * borderTexels.
    uint32_t                        shadowIndex = ~0u;              // FrameShadowAtlas::shadows 의 index
    uint32_t                        faceIndex = 0;                  // Point: 0 = +X, 1 = -X, 2 = +Y, 3 = -Y, 4 = +Z, 5 = -Z. Spot: 0.
    uint32_t                        numShadowSurfs = 0;
    const FrameSurf **              shadowSurfs = nullptr;
    RenderPass                      renderPass {};

    FrameLocalShadowView() { renderPass.type = RenderPassType::Shadow; }
};

struct FrameShadowAtlas {
    RHI::Texture *                  shadowTexture = nullptr;        // RenderCamera 소유 리소스에 대한 비소유 참조.
    RHI::ViewID                     shadowDSV = RHI::ViewID::InvalidID;
    RHI::ViewID                     shadowSRV = RHI::ViewID::InvalidID;
    uint32_t                        size = 0;
    uint32_t                        firstFrameLocalShadow = UINT32_MAX;     // 프레임 공용 shadow 테이블의 첫 요소. DrawCamera 등록 전에는 무효.
    uint32_t                        firstFrameLocalShadowView = UINT32_MAX; // 프레임 공용 shadow view 테이블의 첫 요소. DrawCamera 등록 전에는 무효.
    uint32_t                        numShadows = 0;                 // 아틀라스에서 사용 중인 모든 shadow 개수
    FrameLocalShadow *              shadows = nullptr;
    uint32_t                        maxShadowViews = 0;             // 아틀라스에서 사용할 수 있는 최대 shadow view 개수
    uint32_t                        numShadowViews = 0;             // 아틀라스에서 유지 중인 모든 shadow view 개수
    FrameLocalShadowView *          shadowViews = nullptr;

    // 할당 결과는 광원 단위로 집계한다. Point 의 6면도 한 요청이며, 축소 수는 할당 성공 중 일부이다.
    uint32_t                        numCandidates = 0;              // shadow atlas 할당 후보 광원 수.
    uint32_t                        numResolutionDowngrades = 0;    // 해상도를 낮춰 할당에 성공한 광원 수.
    uint32_t                        numAllocationFailures = 0;      // atlas 타일 할당에 실패한 광원 수.
    uint32_t                        numSkippedLights = 0;           // shadow view 수 제한으로 제외된 광원 수.
};

// 같은 debug draw pipeline 을 사용하는 프리미티브들을 하나의 배치로 묶는다.
struct DebugDrawBatch {
    DebugDrawPipelineId             pipelineId = DebugDrawPipelineId::DepthTestedOneSidedFill;
    uint32_t                        firstVertex = 0;
    uint32_t                        numVerts = 0;
};

struct DebugDrawData {
    // 최대 6 종의 배치가 가능
    // 1. TriangleList, depthTest, one-sided
    // 2. TriangleList, depthTest, two-sided
    // 3. LineList, depthTest
    // 4. TriangleList, no depthTest, one-sided
    // 5. TriangleList, no depthTest, two-sided
    // 6. LineList, no depthTest
    static constexpr uint32_t       MaxBatches = static_cast<uint32_t>(DebugDrawPipelineId::Count);

    RHI::VertexBuffer *             vertexBuffer = nullptr;
    uint32_t                        numVerts = 0;
    uint32_t                        numBatches = 0;
    DebugDrawBatch                  batches[MaxBatches];
};

struct LightCulling {
    uint32_t                        tileCountX = 0;                 // X 축 타일 개수
    uint32_t                        tileCountY = 0;                 // Y 축 타일 개수
    uint32_t                        wordsPerTile = 0;               // 타일 당 마스크 워드 개수
    uint32_t *                      zBins = nullptr;                // packed min/max visible light IDs for each linear-depth Z-bin
    float                           zBinScale = 0.0f;               // zBinIndex = viewZ * zBinScale + zBinBias
    float                           zBinBias = 0.0f;                // zBinIndex = viewZ * zBinScale + zBinBias
    uint32_t                        lightRefTableOffset = ~0u;      // 현재 카메라가 셰이더에서 사용할 라이트 참조 테이블 오프셋
    uint32_t                        zBinTableOffset = ~0u;          // 현재 카메라가 셰이더에서 사용할 라이트 z-bin 테이블 오프셋
    uint32_t                        tileWordTableOffset = ~0u;      // 현재 카메라가 셰이더에서 사용할 라이트 bitmask word 테이블 오프셋
};

struct FrameOceanSurface {
    GpuOcean::SimulationSettings    simulationSettings;
    GpuOceanSurface::Settings       surfaceSettings;
    const OceanSurfaceQueryInput *  surfaceQueries = nullptr;
    uint32_t                        surfaceQueryCount = 0;
    uint64_t                        settingsRevision = 0;
};

struct FrameHiZ {
    RHI::Texture *                  texture = nullptr;
    RHI::ViewID                     mipSRVs[RenderHiZMaxLevelCount] = {};
    RHI::ViewID                     mipUAVs[RenderHiZMaxLevelCount] = {};
    uint32_t                        mipWidths[RenderHiZMaxLevelCount] = {};
    uint32_t                        mipHeights[RenderHiZMaxLevelCount] = {};
    uint32_t                        mipCount = 0;
    RHI::Texture *                  debugPreviewTexture = nullptr;
    RHI::Buffer *                   visibleInstanceBuffer = nullptr;
    RHI::Buffer *                   indirectArgsBuffer = nullptr;
    float                           debugLinearDepthScale = 1.0f;
};

struct FrameSSRHiZ {
    RHI::Texture *                  texture = nullptr;
    RHI::ViewID                     mipSRVs[RenderSSRHiZMaxLevelCount] = {};
    RHI::ViewID                     mipUAVs[RenderSSRHiZMaxLevelCount] = {};
    uint32_t                        mipWidths[RenderSSRHiZMaxLevelCount] = {};
    uint32_t                        mipHeights[RenderSSRHiZMaxLevelCount] = {};
    uint32_t                        mipCount = 0;
    uint32_t                        validWidth = 0;
    uint32_t                        validHeight = 0;
};

struct SSRHistoryRenderState {
    uint64_t                        sceneColorHistorySerial = 0;
    uint64_t                        opaqueTemporalReflectionSerial = 0;
    uint64_t                        transparentTemporalReflectionSerial = 0;
};

struct FrameSSRSceneColorHistory {
    RHI::Texture *                  radianceTexture = nullptr; // Previous-frame full-resolution pre-tonemap HDR radiance; logical mip 0.
    RHI::Texture *                  radiancePyramidTexture = nullptr; // Physical mip 0 starts at logical scene-color mip 1.
    RHI::Texture *                  depthExtremaTexture = nullptr; // Previous-frame half-resolution max/min device depth.
    RHI::Texture *                  fullResolutionDepthTexture = nullptr; // Optional per-pixel opaque depth for full-resolution SSR temporal validation.
    RHI::ViewID                     mipSRVs[RenderSSRSceneColorHistoryMaxLevelCount] = {};
    RHI::ViewID                     mipUAVs[RenderSSRSceneColorHistoryMaxLevelCount] = {};
    uint32_t                        mipWidths[RenderSSRSceneColorHistoryMaxLevelCount] = {};
    uint32_t                        mipHeights[RenderSSRSceneColorHistoryMaxLevelCount] = {};
    uint32_t                        mipCount = 0;
    bool                            valid = false;
};

struct FrameBloom {
    uint32_t                        renderWidth = 0;
    uint32_t                        renderHeight = 0;
    RHI::Texture *                  outputTexture = nullptr;
    RHI::ViewID                     outputViewID = RHI::ViewID::PrimaryID;

    RHI::Texture *                  bloomDirtMaskTexture = nullptr;

    RHI::Texture *                  bloomDownTexture = nullptr;
    RHI::Texture *                  bloomUpTexture = nullptr;
    uint32_t                        bloomMipWidths[RenderPyramidBloomMaxLevelCount] = {};
    uint32_t                        bloomMipHeights[RenderPyramidBloomMaxLevelCount] = {};
    RHI::ViewID                     bloomDownMipSRVs[RenderPyramidBloomMaxLevelCount] = {};
    RHI::ViewID                     bloomDownMipUAVs[RenderPyramidBloomMaxLevelCount] = {};
    RHI::ViewID                     bloomUpMipSRVs[RenderPyramidBloomMaxLevelCount] = {};
    RHI::ViewID                     bloomUpMipUAVs[RenderPyramidBloomMaxLevelCount] = {};
    uint32_t                        bloomMipCount = 0;

    uint32_t                        fftBloomWidth = 0;
    uint32_t                        fftBloomHeight = 0;
    RHI::Buffer *                   fftBloomScratchBufferA = nullptr;
    RHI::Buffer *                   fftBloomScratchBufferB = nullptr;
    RHI::Texture *                  fftBloomKernelSourceTexture = nullptr;
    RHI::Buffer *                   fftBloomKernelSpectrumBuffer = nullptr;
    RHI::Texture *                  fftBloomConvolutionOutputTexture = nullptr;
    uint32_t                        fftBloomConvolutionOutputWidth = 0;
    uint32_t                        fftBloomConvolutionOutputHeight = 0;
    RHI::ViewID                     fftBloomConvolutionOutputMipSRVs[RenderConvolutionBloomMaxMipLevelCount] = {};
    RHI::ViewID                     fftBloomConvolutionOutputMipUAVs[RenderConvolutionBloomMaxMipLevelCount] = {};
    uint32_t                        fftBloomConvolutionOutputMipCount = 0;
    float                           fftBloomKernelRotation = 0.0f;
    float                           fftBloomKernelScale = 1.0f;
    float                           fftBloomPaddingTrim = 0.0f;
    float                           fftBloomApertureKernelMeanLuminance = 0.0f;
    float                           fftBloomScatterGain = 0.0f; // 스펙트럼 곱과 최종 합성에 공통으로 적용할 산란 비율 × Kernel Gain
    float                           fftBloomRadialGlowWeight = 0.0f;
    float                           fftBloomRadialGlowSigma = 0.0f; // Radial Glow Gaussian 의 표준편차 (FFT texel 단위)
    BE1::Vec2                       fftBloomKernelCenterUv = BE1::Vec2(0.5f, 0.5f);
    BE1::Vec2                       fftBloomKernelNormalizedExtents = BE1::Vec2(1.0f, 1.0f);
    BE1::RectF                      fftBloomMappedContentRect = BE1::RectF(0.0f, 0.0f, 0.0f, 0.0f);
    BE1::Vec2                       fftBloomMappedKernelSize = BE1::Vec2(1.0f, 1.0f);
    bool                            fftBloomKernelDirty = true;
};

struct FrameScreenSpaceAO {
    RenderAOMode                    mode = RenderAOMode::Off;
    RHI::Texture *                  depthTexture = nullptr;
    RHI::Texture *                  normalRoughnessTexture = nullptr;
    ScreenSpaceAOTextureSet         textureSet;
    RHI::ProjectionPolicy           projectionPolicy;
    bool                            temporalNoise = false;
};

struct VFogHistoryRenderState {
    uint64_t                        producedSerial = 0; // VolumetricFog::Dispatch 호출 완료 시점에 기록된 카메라의 viewSerial.
    uint32_t                        nextNoiseFrameIndex = 0;
};

struct FrameLocalFogVolume {
    BE1::Vec3                       origin;
    BE1::Mat3                       axis;
    BE1::Vec3                       halfExtents; // 구는 세 축 모두 반지름.
    MediumParams                    medium;
    float                           boundaryFadeDistanceRcp;
    float                           boundaryFade; // [0, 1], relative to sphere radius or minimum box half extent.
    float                           heightFogFalloff;
    float                           heightFogOffset;
    LocalFogVolume::Shape           shape;
    LocalFogVolume::MaskAddressMode maskAddressMode;
    RHI::Texture *                  maskTexture;
    BE1::Vec3                       maskUVWScale; // maskTexture 가 있을 때만 유효하다.
    BE1::Vec3                       maskUVWBias;
    ShaderLocalFogVolumeBounds      froxelBounds = {};
};

static_assert(static_cast<uint32_t>(LocalFogVolume::Shape::Sphere) == ShaderLocalFogVolumeShape::Sphere);
static_assert(static_cast<uint32_t>(LocalFogVolume::Shape::Box) == ShaderLocalFogVolumeShape::Box);
static_assert(static_cast<uint32_t>(LocalFogVolume::MaskAddressMode::Repeat) == ShaderLocalFogVolumeMaskAddress::Repeat);
static_assert(static_cast<uint32_t>(LocalFogVolume::MaskAddressMode::Clamp) == ShaderLocalFogVolumeMaskAddress::Clamp);

struct FrameVolumetricFog {
    bool                            enabled = false;
    bool                            hasLightScattering = false;
    RHI::Texture *                  sourceTexture = nullptr;
    RHI::Texture *                  historyTexture = nullptr;
    RHI::Texture *                  integratedTexture = nullptr;
    VFogParams                      vfogParams = {};
    VFogLightingParams              vfogLightingParams = {};
    VFogTemporalParams              vfogTemporalParams = {};
    SharedPtr<VFogHistoryRenderState> historyRenderState;
    BE1::OBB                        receiverBox;
    BE1::Frustum                    receiverFrustum;
    BE1::Plane                      lightReceiverViewPlanes[6];

    bool                            HasLightScattering() const { return hasLightScattering; }
};

struct FrameFog {
    RHI::PipelineState *            compositePSO = nullptr;
    bool                            heightFogEnabled = false;
    bool                            apCompositeEnabled = false; // 불투명 표면이 있는 카메라만 전체 화면에서 합성한다.
    HeightFogParams                 heightFogParams = {};
    float                           anisotropy = 0.0f;
    float                           nearDepth = 0.0f;
    FrameVolumetricFog              volumetric;
};

struct FrameAtmosphereLight {
    BE1::Color3                     illuminance = BE1::Color3::black; // 광원을 정면으로 향하는 수광면의 RGB 조도 (lux).
    float                           illuminanceToLuminanceScale = 0.0f; // 조도 (lux) 를 노출 보정된 휘도 (cd/m^2) 로 변환하는 계수
    BE1::Vec3                       direction = BE1::Vec3::zero; // 방향광의 입사 방향
    float                           zenithCosine = 1.0f; // 관측 위치의 up 벡터와 광원 방향의 내적.
    float                           chordRadius = 0.0f; // 단위 구에서 원반 각반경에 대응하는 현 길이 = 2 * sin(angularRadius/2).
    float                           sinAngularRadius = 0.0f; // 단위 구에서 원반 각반경의 사인값 = sin(angularRadius).
    SharedPtr<AtmosphereSkyViewLUT> skyViewLUT;
};

enum class AerialPerspectivePath : uint8_t {
    None,
    LUT,
    RayMarching
};

struct FrameAtmosphereSky {
    RHI::PipelineState *            pso = nullptr;
    float                           maxSceneLuminance = 65504.0f;
    float2                          skyHorizonFadeSin = float2(0.0f, 0.0f);

    AtmosphereCommonParams          atmosphereParams = {};
    float3                          groundAlbedo = {};
    float                           miePhaseG = 0.0f;

    BE1::Vec3                       planetCenter = BE1::Vec3::zero; // 행성의 중심 위치.
    float3                          planetUp = float3(0.0f, 0.0f, 0.0f); // 관측 위치의 행성 바깥쪽 월드 공간 단위 방향.
    float                           viewRadius = 0.0f; // 관측 위치에서 행성 중심까지의 거리 (km).

    uint64_t                        transmittanceRevision = 0;
    SharedPtr<AtmosphereTransmittanceLUT> transmittanceLUT;
    SharedPtr<AtmosphereMultipleScatteringLUT> multipleScatteringLUT;

    FrameAtmosphereLight            atmosphereLights[AtmosphereMaxLights];
    uint32_t                        atmosphereLightMask = 0; // atmosphereLights[] 에서 활성화된 슬롯을 나타내는 비트마스크.
    bool                            applyToDirectionalLight = false;

    AerialPerspectivePath           apPath = AerialPerspectivePath::None;
    float                           apStartDistance = 0.0f; // 카메라 기준 AP 시작 거리.
    float                           apOpticalDepthScale = 1.0f;
    SharedPtr<AtmosphereAerialPerspectiveLUT> aerialPerspectiveLUT;

    RHI::Texture *                  nightSkyTexture = nullptr; // RenderFrame 이 소유 텍스처를 유지한다.
    BE1::Mat3                       nightSkyWorldToLocalMatrix; // nightSkyTexture 가 있을 때만 유효하다.
    float                           nightSkyLuminanceScale = 0.0f;
};

// 한 프레임 렌더링에서만 유효한 렌더링 카메라
// 매 프레임 생성되고, 생성될 때 어떠한 힙 할당도 일어나지 않는다.
struct FrameCamera {
    static constexpr int            MaxFrameSurfs = 0x20000;
    static constexpr int            MaxRenderPasses = 9;

    ALIGN_AS32 BE1::Mat4            viewMatrix;
    ALIGN_AS32 BE1::Mat4            viewProjMatrix;                 // jittered
    ALIGN_AS32 BE1::Mat4            invViewProjMatrix;              // inverse jittered
    ALIGN_AS32 BE1::Mat4            prevViewProjMatrix;             // jittered previous
    ALIGN_AS32 BE1::Mat4            prevInvViewProjMatrix;          // inverse jittered previous
    ALIGN_AS32 BE1::Mat4            hiZCullViewProjMatrix;
    ALIGN_AS32 BE1::AABB            worldAABB;

    BE1::Vec3                       origin = BE1::Vec3::origin;     // View origin in world space
    BE1::Mat3                       axis = BE1::Mat3::identity;     // View axis [FORWARD, LEFT, UP] in world space
    BE1::Vec3                       prevOrigin = BE1::Vec3::origin;
    BE1::Vec3                       prevForward = BE1::Vec3::unitX;
    BE1::Frustum                    viewFrustum;                    // Perspective view culling volume
    BE1::OBB                        viewBox;                        // Orthographic view culling volume

    BE1::Vec2                       ndcJitter = BE1::Vec2::zero;
    BE1::Vec2                       prevNdcJitter = BE1::Vec2::zero;

    uint64_t                        viewSerial = 0;
    uint32_t                        index = ~0;

    uint32_t                        firstFrameObjectIndex = 0;      // 현재 카메라를 위해 등록된 FrameObject 범위의 시작
    uint32_t                        firstFrameSkinnedMeshIndex = 0; // 현재 카메라를 위해 등록된 FrameSkinnedMesh 범위의 시작
    uint32_t                        firstFrameTextIndex = 0;        // 현재 카메라를 위해 등록된 FrameText 범위의 시작

    uint32_t                        maxFrameSurfs = 0;
    uint32_t                        numFrameSurfs = 0;
    uint32_t                        firstFrameSurface = UINT32_MAX; // 프레임 공용 surface 테이블에서 이 카메라의 첫 요소. DrawCamera 등록 전에는 무효.
    const FrameSurf **              frameSurfs = nullptr;           // 카메라에 보이는 모든 surfaces 와 shadow surfaces

    RHI::Buffer *                   skinningJointBuffer = nullptr;

    BE1::Color3                     skyboxRadianceScale = BE1::Color3::white;

    BE1::Mat3                       skyLightAxis = BE1::Mat3::identity;
    BE1::Color3                     skyLightColor = BE1::Color3::white;
    float                           skyLightIntensity = 0.0f;
    RHI::Texture *                  skyLightDiffuseIrradianceCubeMap = nullptr;
    RHI::Texture *                  skyLightSpecularPrefilteredCubeMap = nullptr;
    uint32_t                        skyLightSpecularPrefilteredCubeMapMipCount = 0;
    SharedPtr<RHI::Buffer>          skyLightRadianceSHCoefficients; // GPU fence 대기 후 FrameCamera 가 소멸될 때까지 베이크 결과를 유지한다.

    uint32_t                        numFrameDirectionalLights = 0;
    const FrameLight *              frameDirectionalLights[ShaderMaxDirectionalLightsPerView]; // Sun, Moon, then ordinary lights in descending lux.
    uint32_t                        shadowedDirectionalLightIndex = ShaderMaxDirectionalLightsPerView; // frameDirectionalLights 배열에서 그림자를 적용할 방향광의 인덱스. 해당 방향광이 없으면 ShaderMaxDirectionalLightsPerView.

    uint32_t                        numFrameLocalLights = 0;
    const FrameLight **             frameLocalLights = nullptr; // 카메라에 보이는 local light 포인터 배열

    uint32_t                        firstFrameLocalFogVolume = 0; // 프레임 공용 local fog 테이블에서 이 카메라의 연속 구간.
    uint32_t                        numFrameLocalFogVolumes = 0;
    bool                            hasLocalFogLightScattering = false;

    FrameCascadedShadow *           frameCascadedShadow = nullptr;
    FrameShadowAtlas *              frameShadowAtlas = nullptr;

    const DebugDrawData *           debugDrawData = nullptr;
    RHI::PipelineState *            debugDrawPSOs[DebugDrawData::MaxBatches] = {};
    bool                            showDebugLights = false;
    bool                            showDebugLocalFogVolumes = false;
    RHI::PipelineState *            oceanSurfacePSO = nullptr;
    RHI::PipelineState *            oceanSurfaceSSRPrepassPSO = nullptr;
    RHI::PipelineState *            sceneSnapshotDownsamplePSO = nullptr;
    RHI::Texture *                  snapshotColorTexture = nullptr;
    RHI::Texture *                  snapshotDepthTexture = nullptr;

    LightCulling                    lightCulling;

    uint32_t                        numRenderPasses = 0;
    RenderPass *                    renderPasses = nullptr;
    uint32_t                        maxRenderPassDrawSurfs = 0;
    uint32_t                        numRenderPassDrawSurfs = 0;
    const DrawSurf2 **              renderPassDrawSurfs = nullptr;  // RenderPass 들이 나눠 쓰는 draw surf pointer pool
    DrawSurf2 *                     renderPassDrawSurfStorage = nullptr; // RenderPass 들이 나눠 쓰는 draw surf pool

    BE1::Rect                       outputRect;
    RHI::Texture *                  outputTexture = nullptr;
    RHI::ViewID                     outputViewID = RHI::ViewID::PrimaryID;
    RHI::GPUResourceState           outputBeforeState = RHI::GPUResourceState::ShaderResource;
    RHI::GPUResourceState           outputAfterState = RHI::GPUResourceState::ShaderResource;
    RHI::PipelineState *            outputBlitPSO = nullptr;

    uint32_t                        renderWidth = 0;
    uint32_t                        renderHeight = 0;
    RenderCamera::ClearMethod       clearMethod;
    RenderCamera::ClearColorMode    clearColorMode;
    BE1::Color4                     clearColor;

    RHI::ProjectionPolicy           projectionPolicy;
    BE1::Vec4                       projectionScaleBiasXY = BE1::Vec4::zero;    // View-space XY projection scale and NDC bias before jitter.
    BE1::Vec2                       projectionScaleBiasZ = BE1::Vec2::zero;     // View-space Z to clip-space Z scale and bias.
    bool                            projectionOrthogonal = false;
    bool                            projectionInfiniteZFar = false;
    RenderCamera::Flag              flags = RenderCamera::Flag::None;

    bool                            needNormalOutput = false; // View-space shading normals consumed by AO and SSR before opaque shading.
    bool                            needVelocityOutput = false;
    bool                            needRoughnessOutput = false;

    RHI::Texture *                  colorTexture = nullptr;
    RHI::Texture *                  depthTexture = nullptr;
    RHI::Texture *                  normalRoughnessTexture = nullptr; // RG: UNORM octahedral view-space shading normal, B: perceptual roughness.
    RHI::Texture *                  velocityTexture = nullptr;
    RHI::Texture *                  taaReactiveMaskTexture = nullptr;

    RHI::Texture *                  resolvedColorTexture = nullptr;
    RHI::Texture *                  resolvedDepthTexture = nullptr; // Prepass depth for AO, then opaque depth for SSR.
    RHI::Texture *                  resolvedNormalRoughnessTexture = nullptr;
    RHI::Texture *                  resolvedVelocityTexture = nullptr;
    RHI::Texture *                  resolvedTAAReactiveMaskTexture = nullptr;

    RHI::Texture *                  postProcessColorTexture = nullptr;
    RHI::Texture *                  colorHistoryTextures[2] = {};
    RHI::Texture *                  depthHistoryTextures[2] = {};
    uint32_t                        currentHistoryTextureIndex = 0;
    bool                            historyValid = false;
    bool                            cameraUnchanged = false; // Excludes TAA jitter; requires valid previous camera state.

    bool                            generateHiZ = false;
    bool                            hiZOcclusionCulling = false;
    bool                            hiZDebugPreview = false;
    FrameHiZ                        hiZ;

    bool                            applyAO = false;
    FrameScreenSpaceAO              ao;
    FrameFog                        fog;
    FrameAtmosphereSky              atmosphereSky;

    bool                            useSSR = false; // SSR 사용 설정. 현재 프레임의 trace 준비 여부와는 별개다.
    bool                            generateSSRHiZ = false;
    FrameSSRHiZ                     ssrHiZ;

    bool                            updateSSRSceneColorHistory = false;
    FrameSSRSceneColorHistory       ssrSceneColorHistory;

    bool                            traceSSR = false;
    SharedPtr<SSRHistoryRenderState> ssrHistoryRenderState;
    RHI::Texture *                  ssrTraceTexture = nullptr;              // Trace-resolution history UV, debug iteration count, and trace validity.
    RHI::Texture *                  ssrReceiverSurfaceTexture = nullptr;    // Trace-resolution packed FP16 screen-space ray length, normalized block pixel index, and perceptual roughness.
    RHI::Texture *                  ssrResolveReflectionTexture = nullptr;  // Trace-resolution resolve output.
    bool                            accumulateSSR = false;
    bool                            ssrTemporalHistoryValid = false;
    RHI::Texture *                  ssrPreviousTemporalReflectionTexture = nullptr;
    RHI::Texture *                  ssrCurrentTemporalReflectionTexture = nullptr;
    RHI::Texture *                  ssrUpsampledReflectionTexture = nullptr; // Full-resolution bilateral result consumed once by Lit.

    bool                            traceTransparentSSR = false;
    RHI::Texture *                  transparentSSRDepthTexture = nullptr; // Nearest transparent receiver depth for this frame.
    RHI::Texture *                  transparentSSRPreviousDepthTexture = nullptr;
    RHI::Texture *                  transparentSSRNormalRoughnessTexture = nullptr; // RG: UNORM octahedral view-space normal, B: perceptual roughness.
    RHI::Texture *                  transparentSSRVelocityTexture = nullptr; // Unjittered receiver velocity for SSR reprojection.
    bool                            accumulateTransparentSSR = false;
    bool                            transparentSSRTemporalHistoryValid = false;
    RHI::Texture *                  transparentSSRPreviousTemporalReflectionTexture = nullptr;
    RHI::Texture *                  transparentSSRCurrentTemporalReflectionTexture = nullptr;
    RHI::Texture *                  transparentSSRUpsampledReflectionTexture = nullptr;

    bool                            taaResolve = false;
    RHI::Buffer *                   luminanceBuffer = nullptr;
    RHI::Texture *                  colorGradingLUTTexture = nullptr;
    FrameBloom                      bloom;

    bool                            is2D;

                                    // 출력이 필요하면 draw 가 없어도 Prepass 에서 출력 버퍼를 clear 한다.
    bool                            NeedsPrepass() const { return needNormalOutput || needRoughnessOutput || needVelocityOutput; }
};

// 한 프레임 렌더링에서만 유효한 카메라별 렌더링 객체.
// 하나의 RenderObject 가 여러 카메라에 보이면 각 카메라 (view) 마다 별도의 FrameObject 로 등록된다.
// RenderObject 의 렌더링 데이터를 프레임 메모리에 복사하여 생성하므로 별도의 힙 할당은 발생하지 않는다.
// 참조하는 공유 자원은 렌더링 중 파괴되지 않도록 프레임이 끝날 때까지 유지한 후 해제한다.
struct FrameObject {
    enum class Flag : uint8_t {
        None                        = 0,
        CameraVisible               = BIT(0),
        LocalShadowCaster           = BIT(1),
        NonUniformScale             = BIT(2)
    };

    friend constexpr std::true_type EnableBitmaskEnum(Flag) noexcept { return {}; }

    ALIGN_AS32 BE1::Mat3x4          worldMatrix;                    ///< World transform matrix
    FrameSkinnedMesh *              skinnedMesh = nullptr;          ///< Per-view skinning data, if present.
    float                           fadeOpacity = 1.0f;             ///< Snapshot of object visibility, separate from material alpha.
    Flag                            flags = Flag::None;
    uint8_t                         shadowCascadeMask = 0;          ///< 이 object 가 투영되는 directional shadow cascade bit mask.
    uint8_t                         ditherPatternSeed = 0;          ///< Stable object pattern offset, independent of per-frame surface indices.
    int8_t                          meshLOD = -1;                   ///< 요청 LOD. -1 은 자동 선택, 0~127 은 지정 LOD.
    ALIGN_AS32 BE1::Mat3x4          prevWorldMatrix;                ///< Previous world transform matrix

    MeshInstance *                  meshInstance = nullptr;         ///< Mesh instance

    union {
        const Material *            baseMaterials[3] = {};          ///< Base materials for the object, used when numMaterials are less than or equal to 3.
        const Material **           materials;                      ///< External material array, used when numMaterials are greater than 3.
    };

    float                           squaredLODErrorLimit = 0.0f;    ///< 현재 view 에서 공유 LOD 를 선택하는 로컬 공간 허용 오차 제곱.

    uint32_t                        firstLocalShadowCasterRef = 0;  ///< 현재 카메라의 surface 를 구성하는 동안만 사용하는 RenderWorld::localShadowCasterRefs 범위.
    uint32_t                        numLocalShadowCasterRefs = 0;   ///< 백엔드는 이 임시 범위 대신 FrameLocalShadowView::shadowSurfs 를 사용한다.
    uint16_t                        numMaterials = 0;               ///< Material 개수

                                    // 현재 카메라의 가시성 플래그를 확인한다.
    bool                            IsVisible() const { return BE1::HasFlag(flags, Flag::CameraVisible); }

                                    // 현재 카메라의 그림자 캐스터인지 확인한다.
    bool                            IsShadowCaster() const { return BE1::HasFlag(flags, Flag::LocalShadowCaster) || shadowCascadeMask != 0; }

                                    // 카메라 또는 그림자 렌더링 대상인지 확인한다.
    bool                            NeedsRendering() const { return IsVisible() || IsShadowCaster(); }

    const Material *const *         GetMaterials() const { return numMaterials <= COUNT_OF(baseMaterials) ? baseMaterials : materials; }
};

static_assert(SubMesh::MaxLODLevel <= INT8_MAX, "FrameObject meshLOD must represent every LOD level");
static_assert(RenderObject::MaxMaterials <= UINT16_MAX, "FrameObject numMaterials must represent every material slot");

// 한 프레임 렌더링에서만 유효한 카메라별 skinned mesh 데이터.
// skinned mesh 가 있는 FrameObject 대해서만 생성하여 일반 FrameObject 의 크기와 skinned mesh 의 순회 비용을 줄인다.
struct FrameSkinnedMesh {
    FrameObject *                   space = nullptr;                ///< Object visibility and transform data.
    MeshInstance *                  meshInstance = nullptr;
    const Skeleton *                skeleton = nullptr;             ///< Skeleton information for skeletal mesh

    uint32_t                        skinningJointOffset = ShaderSkinningJointOffsetInvalid; ///< Joint element offset in the camera joint buffer.
    uint32_t                        prevSkinningJointOffset = ShaderSkinningJointOffsetInvalid; ///< Previous joint element offset in the camera joint buffer.
};

// 한 프레임 렌더링에서만 유효한 카메라별 텍스트 렌더링 데이터.
// 텍스트가 있는 FrameObject 에 대해서만 생성하여 일반 FrameObject 의 크기와 텍스트의 순회 비용을 줄인다.
struct FrameText {
    FrameObject *                   space = nullptr;
    Font *                          font = nullptr;
    const char *                    text = nullptr;
    BE1::RectF                      textRect;
    BE1::Vec2                       textShadowOffset;
    uint32_t                        textShadowColor;
    RenderObject::TextParams        textParams;
    float                           textScale;
    float                           textLineSpacing;
};

// 한 프레임 렌더링에서만 유효한 카메라별 렌더링 광원.
// Point/Spot 은 FrameCamera 마다 별도로 등록한다. 같은 RenderFrame 에서 여러 FrameCamera 가 동일한 방향광을 선택하면 하나의 FrameLight 를 공유한다.
// RenderLight 의 렌더링 데이터를 프레임 메모리에 복사하여 생성하므로 별도의 힙 할당은 발생하지 않는다.
struct FrameLight {
    static constexpr uint32_t       TileCoordBitCount = ShaderLightTileCoordBitCount;
    static constexpr uint32_t       TileCoordMask = (1u << TileCoordBitCount) - 1;
    static constexpr uint32_t       MaxRenderDimension = (TileCoordMask + 1) * ShaderLightTileSize;

    ALIGN_AS32 BE1::Mat4            viewProjScaleBiasMatrix;

    uint64_t                        lightId = 0;                    ///< 원본 RenderLight 의 고유 ID
    uint64_t                        shadowRevision = 0;             ///< 원본 RenderLight 의 그림자 설정 변경 번호
    uint16_t                        index;                          ///< FrameLight index
    uint16_t                        typeIndex;                      ///< FrameLight index for same light type
    uint16_t                        packedTileMin;                  ///< Packed minimum light-culling tile coordinate: low 8 bits X, high 8 bits Y
    uint16_t                        packedTileMax;                  ///< Packed maximum light-culling tile coordinate: low 8 bits X, high 8 bits Y

    BE1::Mat3                       axis;
    BE1::Vec3                       origin;
    float                           range;                          ///< Point/Spot radial attenuation range in meters
    BE1::Vec2                       spotCosCone;                    ///< X = cos(inner), Y = cos(outer)
    float                           spotInvCosConeDifference;       ///< 1 / (cos(inner) - cos(outer)); outer~inner 구간의 cone fade 를 0~1 로 정규화하며 픽셀당 나눗셈을 생략한다.
    float                           spotTanOuterCone;
    float                           zNear;

    BE1::Color3                     intensityRGB;                   ///< Luminance-normalized RGB times intensity: Directional lux, Point/Spot cd
    float                           fogScatteringIntensity;         ///< 안개에 산란되는 이 광원의 직사광 배율.

    float                           viewZMin;                       ///< Minimum positive-forward linear view Z
    float                           viewZMax;                       ///< Maximum positive-forward linear view Z

    float                           shadowConstantBias;
    float                           shadowNormalBias;

    RenderLight::Type               type;
    RenderLight::AtmosphereRole     atmosphereRole;
    RenderLight::Flag               flags;
    uint32_t                        localShadowIndex = ~0u;         ///< 카메라의 FrameShadowAtlas::shadows 인덱스. ~0u 이면 shadow 없음.
    uint32_t                        projectedSize = 0;              ///< 광원 투영 영역의 긴 변. 내부 렌더 해상도 기준 픽셀이며 해상도 선택 배율 적용 전의 값.
    uint32_t                        shadowRequestedResolution = 0;  ///< 화면 크기로 정한 border 포함 요청 해상도. Point 는 한 면 기준이며 비대상은 0.

    int                             GetShadowViewCount() const { return type == RenderLight::Type::Point ? 6 : (type == RenderLight::Type::Spot ? 1 : 0); }
    BE1::Vec2                       GetLocalShadowDepthRange() const; // X = near, Y = far. Depth 렌더링과 샘플링 계수에 같은 범위를 사용한다.
    BE1::Vec2                       CalcSpotShadowProjection(FrameLocalShadowView &shadowView) const; // Spot 의 depth scale/bias 를 반환한다.
    BE1::Vec2                       CalcPointShadowProjections(FrameLocalShadowView shadowViews[6]) const; // 6면이 공유하는 depth scale/bias 를 반환한다.
};

static_assert(static_cast<uint32_t>(RenderLight::Flag::CastShadows) == ShaderLightFlag::CastShadows, "CPU/HLSL light flags must match");
static_assert(static_cast<uint32_t>(RenderLight::Flag::CastVolumetricShadows) == ShaderLightFlag::CastVolumetricShadows, "CPU/HLSL light flags must match");
