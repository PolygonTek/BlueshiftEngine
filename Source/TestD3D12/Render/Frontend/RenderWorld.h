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

#include "EnvironmentLight.h"
#include "HeightFog.h"
#include "LocalFogVolume.h"
#include "OceanSurface.h"
#include "SkyAtmosphere.h"
#include "RenderLight.h"
#include "RenderObject.h"
#include "Physics/PhysicsWorld.h"
#include "Render/Mesh/GuiMesh.h"
#include "RenderPassBuilder.h"
#include "SkinningJointBufferBuilder.h"
#include "Render/DebugDrawPipeline.h"
#include "Render/DebugDrawVertex.h"
#include "Render/RenderFrame.h"
#include "Shaders/Ocean/OceanInterop.h"

struct FrameCamera;
struct FrameLight;
struct FrameObject;
struct FrameSurf;
struct FrameShadowAtlas;
struct FrameCascadedShadow;
struct DebugDrawData;
class RenderCamera;
class Texture;
class Material;
class Mesh;
class SubMesh;
class MeshInstance;
class Skeleton;
enum class FrameSurfFlag : uint8_t;

enum class DrawTextFlag : uint16_t {
    None                        = 0,
    Right                       = BIT(0),
    Center                      = BIT(1),
    Bottom                      = BIT(2),
    VCenter                     = BIT(3),
    MultiLines                  = BIT(5),
    WordWrap                    = BIT(6),
    Truncate                    = BIT(7),
    DropShadows                 = BIT(8),
    AddOutlines                 = BIT(9)
};

constexpr std::true_type EnableBitmaskEnum(DrawTextFlag) noexcept { return {}; }

/*
---------------------------------------------------------------------------------------------------

    Render World

    RenderWorld is the central manager for scene objects.
    It maintains a collection of render objects, organizes them spatially.

---------------------------------------------------------------------------------------------------
*/

class RenderWorld : public BE1::PhysBuoyancySurfaceProvider {
    friend class ProbeBakeSystem;

public:
    enum class ClearFlag : uint8_t {
        None                    = 0,
        RenderObjects           = BIT(0),
        RenderLights            = BIT(1),
        OceanSurface            = BIT(2),
        EnvironmentLight        = BIT(3),
        HeightFog               = BIT(4),
        LocalFogVolumes         = BIT(5),
        SkyAtmosphere           = BIT(6),
        All                     = BIT(0) | BIT(1) | BIT(2) | BIT(3) | BIT(4) | BIT(5) | BIT(6)
    };

    friend constexpr std::true_type EnableBitmaskEnum(ClearFlag) noexcept { return {}; }

    enum class SkyState : uint8_t {
        None,
        Pending,
        Ready
    };

    RenderWorld();
    ~RenderWorld();

    void                        BeginFrame();
    void                        EndFrame();

                                /// 프레임이 활성화되어 있으면 현재 프레임 인덱스를, 그렇지 않으면 다음 프레임 인덱스를 반환한다.
    uint64_t                    GetCurrentOrNextFrameIndex() const { return frameActive ? frameIndex : frameIndex + 1; }
    uint64_t                    GetCurrentFrameIndex() const { return frameIndex; }

    void                        ClearScene(ClearFlag clearFlags = ClearFlag::All);

    RenderObject *              GetRenderObject(int index) const;
    int                         AddRenderObject(const RenderObject::Desc &desc);
    void                        UpdateRenderObject(int index, const RenderObject::Desc &desc, RenderObject::Desc::UpdateFlag updateFlags);
    void                        UpdateRenderObjectFlags(int index, RenderObject::Flag flags);
    void                        UpdateRenderObjectLayer(int index, uint8_t layer);
    void                        UpdateRenderObjectTransform(int index, const BE1::Mat3x4 &worldMatrix);
    void                        UpdateRenderObjectBounds(int index, const BE1::AABB &aabb);
    void                        UpdateRenderObjectMesh(int index, const SharedPtr<MeshInstance> &meshInstance);
    void                        UpdateRenderObjectMeshLOD(int index, int lodLevel);
    void                        UpdateRenderObjectFadeOpacity(int index, float fadeOpacity);
    void                        UpdateRenderObjectSkeleton(int index, const SharedPtr<Skeleton> &skeleton);
    void                        UpdateRenderObjectMaterials(int index, const BE1::Array<SharedPtr<Material>> &materials);
    void                        UpdateRenderObjectFont(int index, const SharedPtr<Font> &font);
    void                        UpdateRenderObjectText(int index, const BE1::Str &text);
    void                        UpdateRenderObjectTextStyle(int index, const RenderObject::TextDesc &textDesc);
    void                        RemoveRenderObject(int index);

    RenderLight *               GetRenderLight(int index) const;
    int                         AddRenderLight(const RenderLight::Desc &desc);
    void                        UpdateRenderLight(int index, const RenderLight::Desc &desc, RenderLight::Desc::UpdateFlag updateFlags);
    void                        UpdateRenderLightFlags(int index, RenderLight::Flag flags);
    void                        UpdateRenderLightLayer(int index, uint8_t layer);
    void                        UpdateRenderLightTransform(int index, const BE1::Vec3 &origin, const BE1::Mat3 &axis);
    void                        UpdateRenderLightShape(int index, RenderLight::Type type, float range, float zNear, float innerConeAngle, float outerConeAngle);
    void                        UpdateRenderLightLighting(int index, const BE1::Color3 &linearColor, float intensity);
    void                        UpdateRenderLightFogScatteringIntensity(int index, float fogScatteringIntensity);
    void                        UpdateRenderLightShadow(int index, float shadowConstantBias, float shadowNormalBias);
    void                        RemoveRenderLight(int index);

    const EnvironmentLight *    GetEnvironmentLight() const { return hasEnvironmentLight ? &envLight : nullptr; }
    bool                        AddEnvironmentLight(const EnvironmentLight::Desc &desc);
    void                        UpdateEnvironmentLight(const EnvironmentLight::Desc &desc);
    bool                        SetEnvironmentLightBakedCubeMaps(const SharedPtr<Texture> &diffuseIrradianceCubeMap, const SharedPtr<Texture> &specularPrefilteredCubeMap, const SharedPtr<RHI::Buffer> &radianceSHCoefficients = nullptr);
    void                        RequestEnvironmentLightCubemapRegeneration(bool force = true);
    void                        RemoveEnvironmentLight();

    const HeightFog *           GetHeightFog() const { return hasHeightFog ? &heightFog : nullptr; }
    bool                        AddHeightFog(const HeightFog::Desc &desc);
    bool                        UpdateHeightFog(const HeightFog::Desc &desc);
    void                        RemoveHeightFog();

    SkyState                    GetSkyState() const;

    const SkyAtmosphere *       GetSkyAtmosphere() const { return hasSkyAtmosphere ? &skyAtmosphere : nullptr; }
    bool                        AddSkyAtmosphere(const SkyAtmosphere::Desc &desc);
    bool                        UpdateSkyAtmosphere(const SkyAtmosphere::Desc &desc);
    void                        RemoveSkyAtmosphere();

    const LocalFogVolume *      GetLocalFogVolume(int index) const;
    int                         AddLocalFogVolume(const LocalFogVolume::Desc &desc);
    bool                        UpdateLocalFogVolume(int index, const LocalFogVolume::Desc &desc);
    void                        RemoveLocalFogVolume(int index);

    const OceanSurface *        GetOceanSurface() const { return hasOceanSurface ? &oceanSurface : nullptr; }
    bool                        AddOceanSurface(const OceanSurface::Desc &desc);
    bool                        UpdateOceanSurface(const OceanSurface::Desc &desc);
    void                        RemoveOceanSurface();
    bool                        SetOceanSurfaceQueries(const OceanSurfaceQueryInput *queries, uint32_t queryCount);

    virtual bool                IsActive() const override { return hasOceanSurface; }
    virtual uint32_t            GetMaxQueryCount() const override { return GpuOceanSurface::MaxQueryCount; }
    virtual float               GetFluidDensity() const override { return 1000.0f; }
    virtual bool                GetSurfaceHeightRange(float &minimumHeight, float &maximumHeight) const override;
    virtual bool                SubmitQueries(const BE1::PhysBuoyancySurfaceQuery *queries, uint32_t queryCount) override;
    virtual bool                GetQueryResult(uint32_t queryId, BE1::PhysBuoyancySurfaceQueryResult &result) const override;

    void                        SetSkyboxMaterial(SharedPtr<Material> skyboxMaterial);
    void                        SetSkyboxLighting(const BE1::Color3 &linearColor, float intensity);
    void                        SetSkyboxRotation(const BE1::Mat3 &axis);

    bool                        RenderScene(RenderCamera *renderCamera);
    void                        RenderGUI(GuiMesh &guiMesh);

    void                        SetDebugColor(const BE1::Color4 &lineColor, const BE1::Color4 &fillColor);
    void                        ClearDebugPrimitives();

                                /// 디버그 프리미티브는 메인 스레드에서만 등록할 수 있다. 프레임이 활성화되지 않은 상태에서 등록하면 다음 프레임을 대상으로 한다.
                                /// lifeTime은 밀리초 단위이며 0 이상이어야 한다. 0 이면 해당 프리미티브는 대상 프레임 동안만 유지된다.
    void                        DrawDebugPoint(const BE1::Vec3 &origin, float size, bool depthTest = false, int lifeTime = 0);
    void                        DrawDebugLine(const BE1::Vec3 &start, const BE1::Vec3 &end, bool depthTest = false, int lifeTime = 0);
    void                        DrawDebugPolyline(const BE1::Vec3 *points, uint32_t numPoints, bool closed = false, bool depthTest = false, int lifeTime = 0);
    void                        DrawDebugAxis(const BE1::Vec3 &origin, const BE1::Mat3 &axis, float size, bool depthTest = false, int lifeTime = 0);
    void                        DrawDebugTriangle(const BE1::Vec3 &a, const BE1::Vec3 &b, const BE1::Vec3 &c, bool twoSided = true, bool depthTest = false, int lifeTime = 0);
    void                        DrawDebugQuad(const BE1::Vec3 &origin, const BE1::Vec3 &right, const BE1::Vec3 &up, float size, bool twoSided = true, bool depthTest = false, int lifeTime = 0);
    void                        DrawDebugPlane(const BE1::Vec3 &origin, const BE1::Vec3 &normal, float size, bool depthTest = false, int lifeTime = 0);
    void                        DrawDebugCircle(const BE1::Vec3 &origin, const BE1::Vec3 &dir, const float radius, bool twoSided = true, bool depthTest = false, int lifeTime = 0);
    void                        DrawDebugHollowCircle(const BE1::Vec3 &origin, const BE1::Vec3 &dir, const float radius1, const float radius2, bool twoSided = true, bool depthTest = false, int lifeTime = 0);
    void                        DrawDebugArc(const BE1::Vec3 &origin, const BE1::Vec3 &right, const BE1::Vec3 &up, const float radius, float angle1, float angle2, bool drawSector, bool twoSided = true, bool depthTest = false, int lifeTime = 0);
    void                        DrawDebugEllipse(const BE1::Vec3 &origin, const BE1::Vec3 &right, const BE1::Vec3 &up, const float radius1, const float radius2, bool twoSided = true, bool depthTest = false, int lifeTime = 0);
    void                        DrawDebugHemisphere(const BE1::Vec3 &origin, const BE1::Mat3 &axis, float radius, bool twoSided = true, bool depthTest = false, int lifeTime = 0);
    void                        DrawDebugHemisphereSimple(const BE1::Vec3 &origin, const BE1::Mat3 &axis, float radius, bool depthTest = false, int lifeTime = 0);
    void                        DrawDebugSphere(const BE1::Vec3 &origin, const BE1::Mat3 &axis, float radius, bool twoSided = true, bool depthTest = false, int lifeTime = 0);
    void                        DrawDebugSphereSimple(const BE1::Vec3 &origin, const BE1::Mat3 &axis, float radius, bool depthTest = false, int lifeTime = 0);
    void                        DrawDebugAABB(const BE1::AABB &aabb, bool twoSided = true, bool depthTest = false, int lifeTime = 0);
    void                        DrawDebugOBB(const BE1::OBB &obb, bool twoSided = true, bool depthTest = false, int lifeTime = 0);
    void                        DrawDebugFrustum(const BE1::Frustum &frustum, bool showFromOrigin, bool twoSided = true, bool depthTest = false, int lifeTime = 0);
    void                        DrawDebugCone(const BE1::Vec3 &origin, const BE1::Mat3 &axis, float height, float radius1, float radius2, bool drawCap, bool twoSided = true, bool depthTest = false, int lifeTime = 0);
    void                        DrawDebugCone(const BE1::Vec3 &apex, const BE1::Vec3 &bottom, float radius1, float radius2, bool drawCap, bool twoSided = true, bool depthTest = false, int lifeTime = 0);
    void                        DrawDebugConeSimple(const BE1::Vec3 &origin, const BE1::Mat3 &axis, float height, float radius1, float radius2, bool depthTest = false, int lifeTime = 0);
    void                        DrawDebugCylinder(const BE1::Vec3 &center, const BE1::Mat3 &axis, float height, float radius, bool twoSided = true, bool depthTest = false, int lifeTime = 0);
    void                        DrawDebugCylinder(const BE1::Vec3 &top, const BE1::Vec3 &bottom, float radius, bool twoSided = true, bool depthTest = false, int lifeTime = 0);
    void                        DrawDebugCylinderSimple(const BE1::Vec3 &center, const BE1::Mat3 &axis, float height, float radius, bool depthTest = false, int lifeTime = 0);
    void                        DrawDebugCapsule(const BE1::Vec3 &center, const BE1::Mat3 &axis, float height, float radius, bool twoSided = true, bool depthTest = false, int lifeTime = 0);
    void                        DrawDebugCapsule(const BE1::Vec3 &a, const BE1::Vec3 &b, float radius, bool twoSided = true, bool depthTest = false, int lifeTime = 0);
    void                        DrawDebugCapsuleSimple(const BE1::Vec3 &center, const BE1::Mat3 &axis, float height, float radius, bool depthTest = false, int lifeTime = 0);
    void                        DrawDebugArrow(const BE1::Vec3 &start, const BE1::Vec3 &end, float coneSize, float coneRadius, bool depthTest = false, int lifeTime = 0);

private:
    struct DebugPrimitiveRange {
        uint32_t                firstVertex = 0;
        uint32_t                numVerts = 0;
        uint64_t                expireFrameIndex = ~uint64_t(0);
        uint64_t                expireTimeUsec = 0;
    };

    struct DebugPrimitiveBucket {
        DebugPrimitiveBucket() : vertices(256), primitives(64) {}

        BE1::Array<DebugDrawVertex> vertices;
        BE1::Array<DebugPrimitiveRange> primitives;
    };

    struct LocalShadowCasterRef {
        FrameObject *           object;
        uint32_t                shadowViewIndex;
    };

    struct LocalShadowSurfRef {
        const FrameSurf *       surface;
        uint32_t                shadowViewIndex;
    };

    bool                        IsFrameLightRegisteredInCurrentView(const RenderLight *renderLight) const;
    FrameLight *                RegisterFrameLight(RenderFrame *frame, RenderLight *renderLight);
    FrameObject *               RegisterFrameObject(RenderFrame *frame, RenderObject *renderObject);
    void                        RegisterFrameOceanSurface(RenderFrame *frame);
    RenderObject *              GetRenderObjectForUpdate(int index, const char *functionName) const;
    RenderLight *               GetRenderLightForUpdate(int index, const char *functionName) const;
    void                        CapturePrevWorldMatrix(RenderObject *renderObject);
    void                        SetFrameObjectWorldMatrices(const RenderObject *renderObject, FrameObject *frameObject);
    void                        FindFrameObjects(RenderFrame *frame, const RenderCamera *renderCamera, FrameCamera *frameCamera);
    void                        AddMeshes(RenderFrame *frame, const RenderCamera *renderCamera, FrameCamera *frameCamera);
    void                        AddTextMeshes(RenderFrame *frame, const RenderCamera *renderCamera, FrameCamera *frameCamera);
    bool                        IsSkyAtmosphereEnabled() const { return hasSkyAtmosphere && skyAtmosphere.GetDesc().enabled; }
    void                        OnSkyLightingChanged();
    bool                        MarkEnvironmentLightForRegeneration(bool force);
    void                        UpdateAtmosphereLUTSettings(const AtmosphereLUTSettings &settings);
    SkyState                    GetSkyAtmosphereState() const;
    SkyState                    GetSkyboxState() const;
    void                        AddSkyBoxMeshes(RenderFrame *frame, const RenderCamera *renderCamera, FrameCamera *frameCamera);
    void                        SetupFrameAtmosphereSky(RenderFrame *frame, RenderCamera *renderCamera, FrameCamera *frameCamera);
    static void                 InsertOrdinaryDirectionalLight(RenderLight *light, RenderLight **sortedLights, uint32_t &count);
    void                        FindFrameLights(RenderFrame *frame, RenderCamera *renderCamera, FrameCamera *frameCamera);
    void                        SetupFrameShadowAtlas(RenderFrame *frame, RenderCamera *renderCamera, FrameCamera *frameCamera);
    void                        SetupFrameCascadedShadow(RenderFrame *frame, const RenderCamera *renderCamera, FrameCamera *frameCamera);
    void                        FindDirectionalShadowCasters(RenderFrame *frame, const RenderCamera *renderCamera, const FrameCascadedShadow *cascadedShadow);
    void                        FindLocalShadowCasters(RenderFrame *frame, const RenderCamera *renderCamera, FrameCamera *frameCamera);
    void                        BuildLocalShadowSurfaceLists(RenderFrame *frame, FrameShadowAtlas *frameShadowAtlas);
    bool                        IsFrameObjectRegisteredInCurrentView(const RenderObject *renderObject) const;

    DebugDrawVertex *           ReserveDebugVertices(DebugDrawPipelineId pipelineId, uint32_t numVerts, const BE1::Color4 &color, int lifeTime);
    DebugDrawVertex *           ReserveDebugLineVertices(uint32_t numVerts, bool depthTest, int lifeTime);
    DebugDrawVertex *           ReserveDebugFillVertices(uint32_t numVerts, bool twoSided, bool depthTest, int lifeTime);
    void                        ExpireDebugPrimitives(uint64_t currentTimeUsec);
    void                        BuildDebugDraw(RenderFrame *frame, FrameCamera *frameCamera);
    const DebugDrawData *       BuildDebugDrawData(RenderFrame *frame);
    void                        PrepareDebugDrawPipelines(FrameCamera *frameCamera);
    void                        PrepareOceanSurfacePipeline(FrameCamera *frameCamera, bool indirectLighting);

    void                        FindFrameLocalFogVolumes(RenderFrame *frame, const RenderCamera *renderCamera, FrameCamera *frameCamera, bool collectVolumes);
    void                        PrepareFog(FrameCamera *frameCamera, RenderCamera *renderCamera, const RenderFrameSettings &frameSettings, bool useHeightFog, bool useVolumetricFog);
    void                        PrepareVolumetricFog(FrameCamera *frameCamera, RenderCamera *renderCamera, const RenderFrameSettings &frameSettings);
    void                        PrepareLocalFogVolumeBounds(RenderFrame *frame, const RenderCamera *renderCamera, FrameCamera *frameCamera);

    bool                        DrawCamera(RenderFrame *frame, RenderCamera *renderCamera, FrameCamera *frameCamera);
    void                        SetupFrameTransparentSSR(RenderFrame *frame, RenderCamera *renderCamera, FrameCamera *frameCamera);
    void                        BuildCameraPasses(RenderFrame *frame, FrameCamera *frameCamera);
    void                        DrawGUICamera(RenderFrame *frame, uint32_t screenWidth, uint32_t screenHeight, GuiMesh &guiMesh);

    const FrameSurf *           AddFrameSurf(RenderFrame *frame, FrameCamera *frameCamera, FrameObject *frameObject, const Material *material, SubMesh *subMesh, FrameSurfFlag flags, uint8_t shadowCascadeMask, int lodLevel = 0);

    BE1::Array<RenderObject *>  renderObjects;      /// The array of pointers to all render objects managed by the world.
    BE1::Array<RenderLight *>   renderLights;       /// The array of pointers to all render lights managed by the world.
    uint32_t                    numLocalLights = 0; /// Number of Point/Spot lights available to each view.
    EnvironmentLight            envLight;
    bool                        hasEnvironmentLight = false;
    HeightFog                   heightFog;
    bool                        hasHeightFog = false;
    SkyAtmosphere               skyAtmosphere;
    bool                        hasSkyAtmosphere = false;
    AtmosphereLUTSettings       atmosphereLUTSettings;
    BE1::Array<LocalFogVolume *> localFogVolumes;
    OceanSurface                oceanSurface;
    bool                        hasOceanSurface = false;

    BE1::Array<FrameLight *>    localShadowLightCandidates = BE1::Array<FrameLight *>(64);  // 현재 카메라의 shadow light 가 될 수 있는 후보
    BE1::Array<LocalShadowCasterRef> localShadowCasterRefs = BE1::Array<LocalShadowCasterRef>(256); // 현재 카메라에서 갱신할 local shadow 의 caster 참조
    BE1::Array<LocalShadowSurfRef> localShadowSurfRefs = BE1::Array<LocalShadowSurfRef>(256); // 현재 카메라에서 갱신할 local shadow 의 surface 참조

    bool                        frameActive = false;
    uint64_t                    frameIndex = 0;
    uint64_t                    viewCount = 0;      ///< Counter used to track how many views (or scene renderings) have been issued.

    SkinningJointBufferBuilder  skinningJointBufferBuilder;

    GuiMesh                     textMesh;           ///< 3D text mesh

    SharedPtr<Material>         skyboxMaterial;
    BE1::Mat3                   skyboxAxis = BE1::Mat3::identity;
    BE1::Color3                 skyboxRadianceScale = BE1::Color3::white;

    RenderPassBuilder           renderPassBuilder;

    BE1::Color4                 debugLineColor;     ///< Current debug line color
    BE1::Color4                 debugFillColor;     ///< Current debug fill color
    DebugPrimitiveBucket        debugPrimitiveBuckets[static_cast<int>(DebugDrawPipelineId::Count)];
    uint32_t                    debugPrimitiveCount = 0;
    uint32_t                    debugPrimitiveVertexCount = 0;
    uint64_t                    debugCapacityWarningFrameIndex = ~uint64_t(0);
};

BE_INLINE bool RenderWorld::IsFrameLightRegisteredInCurrentView(const RenderLight *renderLight) const {
    // 현재 view 에 이미 등록된 FrameLight 인지 체크
    return renderLight->viewCount == viewCount;
}

BE_INLINE bool RenderWorld::IsFrameObjectRegisteredInCurrentView(const RenderObject *renderObject) const {
    // 현재 view 에 이미 등록된 FrameObject 인지 체크
    return renderObject->viewCount == viewCount;
}
