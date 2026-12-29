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
#include "Profiler.h"
#include "Render/RenderSystem.h"
#include "Render/RenderContext.h"
#include "Render/Backend/RenderBackend.h"
#include "Render/RenderCapture.h"
#include "Render/RenderCvars.h"
#include "Render/Frontend/RenderWorld.h"
#include "Render/Frontend/RenderCamera.h"
#include "Render/Material/MaterialManager.h"
#include "Render/ShaderPipeline/ShaderTemplateManager.h"
#include "Render/ShaderPipeline/ShaderPipelineBuildSystem.h"
#include "Render/Texture/TextureManager.h"
#include "Render/Font/FontManager.h"
#include "Physics/Physics.h"
#include "LoadingSystem.h"
#include "Scene/Scene.h"
#include "Scene/SceneRegistry.h"
#include "App.h"

BE1::TCVar<bool>        app_showFps("app_showFps", true, 0, "show FPS");
BE1::TCVar<bool>        app_showStats("app_showStats", false, 0, "show render statistics");
BE1::TRangedCVar<int>   app_convolutionBloomKernelSource("app_convolutionBloomKernelSource", 1, BE1::CVar::Flag::Archive, "convolution bloom kernel source", static_cast<int>(App::ConvolutionBloomKernelSource::Preset), static_cast<int>(App::ConvolutionBloomKernelSource::GenerateFromAperture));
BE1::TRangedCVar<int>   app_convolutionBloomKernelPreset("app_convolutionBloomKernelPreset", 0, BE1::CVar::Flag::Archive, "convolution bloom kernel preset", 0, App::ConvolutionBloomKernelPresetCount - 1);
BE1::TRangedCVar<int>   app_convolutionBloomAperturePreset("app_convolutionBloomAperturePreset", 5, BE1::CVar::Flag::Archive, "convolution bloom aperture preset", static_cast<int>(App::AperturePreset::Triangle), static_cast<int>(App::AperturePreset::Pupil2));

App                     app;

void App::Init(void *mainWindowHandle) {
    PROFILER_INIT();

    loadingSystem.Init();

    renderSystem = new RenderSystem;
    renderSystem->Init(mainWindowHandle);

    BE1::physicsSystem.Init();

    physicsWorld = BE1::physicsSystem.AllocPhysicsWorld();
    physicsWorld->SetGravity(BE1::Vec3(0.0f, 0.0f, -9.81f));
    physicsWorld->Connect(&BE1::PhysicsWorld::SIG_PreStep, this, (BE1::SignalCallback)&App::FixedUpdate);

    mainRenderContext = renderSystem->CreateRenderContext(mainWindowHandle, true);

    mainFont = fontManager.GetFont("Data/EngineFonts/consola.ttf", 22);

    renderWorld = new RenderWorld;
    renderWorld->SetSkyboxMaterial(materialManager.GetMaterial("_defaultSkyboxMaterial"));
    physicsWorld->SetBuoyancySurfaceProvider(renderWorld);

    renderCamera = new RenderCamera;

    SharedPtr<Texture> bloomDirtMaskTexture = textureManager.GetTexture("Data/EngineTextures/LensDirt/LensDirt02.png", Texture::Flag::HighQuality | Texture::Flag::NonPowerOfTwo | Texture::Flag::NoMipmaps | Texture::Flag::Compute, false);
    if (bloomDirtMaskTexture && bloomDirtMaskTexture != textureManager.missingTexture) {
        renderCamera->GetBloomResources().SetBloomDirtMaskTexture(std::move(bloomDirtMaskTexture));
    }

    cameraYaw = targetCameraYaw;
    cameraPitch = targetCameraPitch;
    cameraDistance = targetCameraDistance;
    cameraCenter = targetCameraCenter;

    const BE1::Mat3 targetCameraAxis = BE1::Angles(0.0f, targetCameraPitch, targetCameraYaw).ToMat3();
    targetCameraOrigin = targetCameraCenter - targetCameraAxis[0] * targetCameraDistance;
    cameraOrigin = targetCameraOrigin;

    app_convolutionBloomKernelPreset.SetModified();
    app_convolutionBloomAperturePreset.SetModified();
    app_convolutionBloomKernelSource.SetModified();

    state = State::Bootstrapping;
}

void App::Shutdown() {
    DestroyScene();

    physicsWorld->SetBuoyancySurfaceProvider(nullptr);
    physicsWorld->Disconnect(&BE1::PhysicsWorld::SIG_PreStep, this);
    BE1::physicsSystem.FreePhysicsWorld(physicsWorld);
    physicsWorld = nullptr;
    BE1::physicsSystem.Shutdown();

    SAFE_DELETE(renderCamera);
    SAFE_DELETE(renderWorld);

    convolutionBloomApertureTexture.reset();
    convolutionBloomGeneratedKernelTexture.reset();

    mainFont.reset();

    loadingSystem.Shutdown();

    renderSystem->DestroyRenderContext(mainRenderContext);
    mainRenderContext = nullptr;

    renderSystem->Shutdown();
    SAFE_DELETE(renderSystem);

    PROFILER_SHUTDOWN();
}

void App::Update(uint64_t frameUsec) {
    PROFILER_CPU_SCOPED_EVENT("App::Update");

    uint64_t updateUsec = 0;
    BE1::ScopedCpuTimer updateTimer(updateUsec, true, [this](uint64_t elapsedUsec) noexcept {
        if (state == State::Running) {
            UpdateGameFrameTime(elapsedUsec);
        }
    });

    loadingSystem.ProcessLoadCompletions();

    shaderPipelineBuildSystem.ProcessBuildCompletions();

    renderSystem->ProcessPendingResourceUpdates();

    shaderTemplateManager.ProcessPendingGlobalDefineChanges();

    if (state == State::BootstrapReady) {
        FinishBootstrap();
    } else if (state == State::Bootstrapping) {
        renderSystem->UpdateShaderPipelineBootstrap();

        switch (renderSystem->GetShaderPipelineBootstrapState()) {
        case ShaderPipelineBootstrap::State::Ready:
            state = State::BootstrapReady;
            break;
        case ShaderPipelineBootstrap::State::Failed:
            state = State::BootstrapFailed;
            break;
        case ShaderPipelineBootstrap::State::Collecting:
        case ShaderPipelineBootstrap::State::Loading:
            break;
        }
    }

    // Bootstrap 이 완료되기 전까지는 Scene 및 관련 런타임 업데이트를 시작하지 않는다.
    if (state != State::Running) {
        return;
    }

    ProcessPendingSceneChange();

    elapsedUsec += frameUsec;

    renderSystem->BeginGameFrame();

    physicsWorld->StepSimulation(static_cast<float>(MICRO2SEC(static_cast<double>(frameUsec))));

    scene->Update(elapsedUsec);

    UpdateCamera(frameUsec);

    CheckModifiedCVars();
}

void App::FixedUpdate(float timeStep) {
    if (scene) {
        scene->FixedUpdate(timeStep);
    }
}

void App::FinishBootstrap() {
    assert(state == State::BootstrapReady);
    assert(renderSystem->GetShaderPipelineBootstrapState() == ShaderPipelineBootstrap::State::Ready);

    ChangeScene(0);

    state = State::Running;
}

void App::RequestSceneChange(int sceneIndex) {
    assert(sceneIndex >= 0 && sceneIndex < SceneRegistry::GetCount());

    pendingSceneIndex = sceneIndex != this->sceneIndex ? sceneIndex : -1;
}

void App::ProcessPendingSceneChange() {
    if (pendingSceneIndex == -1) {
        return;
    }

    const int nextSceneIndex = pendingSceneIndex;
    pendingSceneIndex = -1;

    ChangeScene(nextSceneIndex);
}

void App::ChangeScene(int sceneIndex) {
    assert(sceneIndex >= 0 && sceneIndex < SceneRegistry::GetCount());

    if (sceneIndex == this->sceneIndex) {
        return;
    }

    DestroyScene();

    // 카메라 리소스는 재사용하되 이전 씬의 shadow atlas 는 초기화한다.
    renderCamera->GetShadowAtlas().ResetAllocations();

    if (renderCamera->GetRenderWidth() > 0) {
        renderCamera->InvalidateTemporalHistory();
    }

    ResetCamera();

    scene = SceneRegistry::Create(sceneIndex);
    scene->Init(renderWorld, physicsWorld);

    if (cameraControlMode == CameraControlMode::Fly) {
        const BE1::Mat3 targetCameraAxis = BE1::Angles(0.0f, targetCameraPitch, targetCameraYaw).ToMat3();
        targetCameraOrigin = targetCameraCenter - targetCameraAxis[0] * targetCameraDistance;
    }

    this->sceneIndex = sceneIndex;
}

void App::DestroyScene() {
    if (scene) {
        scene->Shutdown();
    }

    if (physicsWorld) {
        physicsWorld->ClearScene();
    }

    SAFE_DELETE(scene);

    sceneIndex = -1;
}

void App::ResetCamera() {
    targetCameraYaw = 0.0f;
    targetCameraPitch = 45.0f;
    targetCameraDistance = 220.0f;
    SetCameraMaxDistance(DefaultCameraMaxDistance);
    targetCameraCenter = BE1::Vec3::origin;

    const BE1::Mat3 targetCameraAxis = BE1::Angles(0.0f, targetCameraPitch, targetCameraYaw).ToMat3();
    targetCameraOrigin = targetCameraCenter - targetCameraAxis[0] * targetCameraDistance;
}

void App::CheckModifiedCVars() {
    const bool kernelSourceModified = app_convolutionBloomKernelSource.IsModified();
    if (kernelSourceModified) {
        app_convolutionBloomKernelSource.ClearModified();
    }

    const bool kernelPresetModified = app_convolutionBloomKernelPreset.IsModified();
    if (kernelPresetModified) {
        app_convolutionBloomKernelPreset.ClearModified();
    }

    const bool aperturePresetModified = app_convolutionBloomAperturePreset.IsModified();
    if (aperturePresetModified) {
        app_convolutionBloomAperturePreset.ClearModified();
    }

    const bool kernelParamsModified = r_convolutionBloomApertureScale.IsModified() || r_convolutionBloomDiffractionExponent.IsModified() ||
        r_convolutionBloomDispersionAmount.IsModified() || r_convolutionBloomKernelContrast.IsModified();
    if (kernelParamsModified) {
        r_convolutionBloomApertureScale.ClearModified();
        r_convolutionBloomDiffractionExponent.ClearModified();
        r_convolutionBloomDispersionAmount.ClearModified();
        r_convolutionBloomKernelContrast.ClearModified();
    }

    const bool paddingEnergyModified = r_convolutionBloomPaddingEnergy.IsModified();
    if (paddingEnergyModified) {
        r_convolutionBloomPaddingEnergy.ClearModified();
    }

    if (app_convolutionBloomKernelSource.Get() == static_cast<int>(App::ConvolutionBloomKernelSource::Preset) && (kernelSourceModified || kernelPresetModified || paddingEnergyModified)) {
        SetConvolutionBloomKernelPreset(app_convolutionBloomKernelPreset.Get());
    }

    if (app_convolutionBloomKernelSource.Get() == static_cast<int>(App::ConvolutionBloomKernelSource::GenerateFromAperture)) {
        const bool apertureChanged = kernelSourceModified || aperturePresetModified;
        if (apertureChanged) {
            SetConvolutionBloomAperturePreset((App::AperturePreset)app_convolutionBloomAperturePreset.Get());
        }
        if (apertureChanged || kernelParamsModified) {
            RegenerateConvolutionBloomKernel();
        } else if (paddingEnergyModified && convolutionBloomKernelGenerationRequestSerial == 0 && convolutionBloomGeneratedKernelTexture) {
            // 생성 중이면 결과를 받을 때 최신 보존율이 적용된다. 보존율만 바뀌면 기존 커널의 경계만 갱신한다.
            BE1::Image kernelImage;
            if (renderSystem->GetConvolutionBloomKernelGenerator().ReadKernelImage(kernelImage)) {
                renderCamera->GetBloomResources().SetConvolutionBloomKernelTexture(convolutionBloomGeneratedKernelTexture, kernelImage, true);
            } else {
                BE_WARNLOG("App::CheckModifiedCVars: failed to read convolution bloom kernel for padding\n");
            }
        }
    }

    BE1::physicsSystem.CheckModifiedCVars();
}

void App::Render(uint64_t frameUsec) {
    PROFILER_CPU_SCOPED_EVENT("App::Render");

    if (state == State::Running) {
        RenderRunningFrame(frameUsec);
    } else {
        RenderBootstrapFrame(frameUsec);
    }
}

void App::RenderRunningFrame(uint64_t frameUsec) {
    PROFILER_CPU_SCOPED_EVENT("App::RenderRunningFrame");

    const float frameTime = (float)MICRO2SEC((double)frameUsec);
    const float elapsedTime = (float)MICRO2SEC((double)elapsedUsec);
    const float elapsedPrevTime = (float)MICRO2SEC((double)(elapsedUsec - frameUsec));

    ProcessConvolutionBloomKernelGenerationResult();
    RenderPendingCaptureRequests();

    bool statEnabled = app_showStats.Get();
#ifdef ENABLE_IMGUI
    statEnabled |= imguiShowStatsPlotWindow;
#endif

    RenderContext::FrameOptions frameOptions;
    frameOptions.frameTime = frameTime;
    frameOptions.elapsedTime = elapsedTime;
    frameOptions.elapsedPrevTime = elapsedPrevTime;
    frameOptions.useStats = statEnabled;
    frameOptions.useGpuTiming = statEnabled;
    frameOptions.useTextureStreamingFeedback = true;
    frameOptions.useSwapChainOutput = true;
    frameOptions.renderWorld = renderWorld;

    mainRenderContext->BeginFrame(frameOptions);

    if (pendingDFGSumGGXGeneration) {
        pendingDFGSumGGXGeneration = false;

        const BE1::Str documentDir = BE1::fileSystem.GetUserDocumentDir();

        char path[BE1::MaxAbsolutePath];
        BE1::Str::snPrintf(path, sizeof(path), "%s/Screenshots/DFGSumGGX.dds", documentDir.c_str());

        if (!renderSystem->GetIBLBaker().GenerateDFGSumGGXToFile(mainRenderContext->GetCurrentFrontendFrame()->GetThreadData(0), 128, path)) {
            BE_WARNLOG("App::Render: failed to generate GGX DFG LUT\n");
        }
    }

    uint64_t renderFrontendUsec = 0;
    BE1::ScopedCpuTimer renderFrontendTimer(renderFrontendUsec, true, [this](uint64_t elapsedUsec) noexcept {
        UpdateRenderFrontendFrameTime(elapsedUsec);
    });

    renderSystem->UpdateFrame();

    renderWorld->BeginFrame();

    RenderScene();
    RenderGUI();

    renderWorld->EndFrame();

#ifdef ENABLE_IMGUI
    // 현재 프레임의 카메라별 atlas snapshot 을 UI 에서 읽을 수 있도록 장면 구성 후 캡처한다.
    mainRenderContext->RenderImGui([this]() {
        BuildImGuiOverlay();
    });
#endif

    mainRenderContext->EndFrame();
}

void App::RenderBootstrapFrame(uint64_t frameUsec) {
    PROFILER_CPU_SCOPED_EVENT("App::RenderBootstrapFrame");

    RenderContext::FrameOptions frameOptions;
    frameOptions.frameTime = (float)MICRO2SEC((double)frameUsec);
    frameOptions.elapsedTime = 0.0f;
    frameOptions.elapsedPrevTime = 0.0f;
    frameOptions.useStats = false;
    frameOptions.useGpuTiming = false;
    frameOptions.useTextureStreamingFeedback = false;
    frameOptions.useSwapChainOutput = true;
    frameOptions.renderWorld = renderWorld;

    mainRenderContext->BeginFrame(frameOptions);

    renderSystem->UpdateFrame();

    renderWorld->BeginFrame();

    RenderBootstrapScreen();

    renderWorld->EndFrame();

    mainRenderContext->EndFrame();
}

void App::UpdateFrameTime(uint64_t frameUsec) {
    static constexpr uint64_t StatUpdateIntervalUsec = 500000;

    statFrameElapsedUsec += frameUsec;
    statFrameCount++;

    if (statFrameElapsedUsec >= StatUpdateIntervalUsec) {
        statFrameAverageMsec = (float)statFrameElapsedUsec / statFrameCount * 0.001f;

        statFrameCount = 0;
        statFrameElapsedUsec = 0;
    }
}

void App::UpdateGameFrameTime(uint64_t frameUsec) {
    static constexpr uint32_t StatUpdateFrameCount = 60;

    statGameElapsedUsec += frameUsec;
    statGameFrameCount++;

    if (statGameFrameCount >= StatUpdateFrameCount) {
        statGameAverageMsec = (float)statGameElapsedUsec / statGameFrameCount * 0.001f;

        statGameElapsedUsec = 0;
        statGameFrameCount = 0;
    }
}

void App::UpdateRenderFrontendFrameTime(uint64_t frameUsec) {
    static constexpr uint32_t StatUpdateFrameCount = 60;

    statRenderFrontendElapsedUsec += frameUsec;
    statRenderFrontendFrameCount++;

    if (statRenderFrontendFrameCount >= StatUpdateFrameCount) {
        statRenderFrontendAverageMsec = (float)statRenderFrontendElapsedUsec / statRenderFrontendFrameCount * 0.001f;

        statRenderFrontendElapsedUsec = 0;
        statRenderFrontendFrameCount = 0;
    }
}

void App::OnResize(int width, int height) {
    if (mainRenderContext) {
        mainRenderContext->OnResize(width, height);
    }
}

void App::OnDisplayChange() {
    if (mainRenderContext) {
        mainRenderContext->OnDisplayChange();
    }
}

void App::UpdateCamera(uint64_t frameUsec) {
    constexpr float CameraSmoothingSpeed = 18.0f;
    constexpr float CameraFlyFastSpeedScale = 4.0f;

    float dt = (float)MICRO2SEC((double)frameUsec);
    float alpha = 1.0f - BE1::Math::ExpFast(-CameraSmoothingSpeed * dt);

    if (cameraControlMode == CameraControlMode::Fly) {
        const BE1::Mat3 targetCameraAxis = BE1::Angles(0.0f, targetCameraPitch, targetCameraYaw).ToMat3();
        BE1::Vec3 moveDir = BE1::Vec3::zero;

        if (IsCameraMoveFlagSet(CameraMoveFlag::Forward)) {
            moveDir = moveDir + targetCameraAxis[0];
        }
        if (IsCameraMoveFlagSet(CameraMoveFlag::Backward)) {
            moveDir = moveDir - targetCameraAxis[0];
        }
        if (IsCameraMoveFlagSet(CameraMoveFlag::Left)) {
            moveDir = moveDir + targetCameraAxis[1];
        }
        if (IsCameraMoveFlagSet(CameraMoveFlag::Right)) {
            moveDir = moveDir - targetCameraAxis[1];
        }
        if (IsCameraMoveFlagSet(CameraMoveFlag::Up)) {
            moveDir = moveDir + targetCameraAxis[2];
        }
        if (IsCameraMoveFlagSet(CameraMoveFlag::Down)) {
            moveDir = moveDir - targetCameraAxis[2];
        }

        const float moveDirLengthSqr = moveDir.LengthSqr();
        if (moveDirLengthSqr > 0.0f) {
            const float speedScale = IsCameraMoveFlagSet(CameraMoveFlag::Fast) ? CameraFlyFastSpeedScale : 1.0f;
            moveDir = moveDir * BE1::Math::InvSqrtFast(moveDirLengthSqr);
            targetCameraOrigin = targetCameraOrigin + moveDir * (cameraFlySpeed * speedScale * dt);
        }
    }

    cameraYaw += (targetCameraYaw - cameraYaw) * alpha;
    cameraPitch += (targetCameraPitch - cameraPitch) * alpha;
    cameraDistance += (targetCameraDistance - cameraDistance) * alpha;

    if (cameraControlMode == CameraControlMode::Fly) {
        cameraOrigin = cameraOrigin + (targetCameraOrigin - cameraOrigin) * alpha;
    } else {
        cameraCenter = cameraCenter + (targetCameraCenter - cameraCenter) * alpha;
    }
}

void App::SetCameraControlMode(CameraControlMode mode) {
    if (cameraControlMode == mode) {
        return;
    }

    const BE1::Mat3 cameraAxis = BE1::Angles(0.0f, cameraPitch, cameraYaw).ToMat3();
    const BE1::Mat3 targetCameraAxis = BE1::Angles(0.0f, targetCameraPitch, targetCameraYaw).ToMat3();

    if (mode == CameraControlMode::Fly) {
        cameraOrigin = cameraCenter - cameraAxis[0] * cameraDistance;
        targetCameraOrigin = targetCameraCenter - targetCameraAxis[0] * targetCameraDistance;
    } else {
        cameraCenter = cameraOrigin + cameraAxis[0] * cameraDistance;
        targetCameraCenter = targetCameraOrigin + targetCameraAxis[0] * targetCameraDistance;
    }

    cameraControlMode = mode;
}

bool App::IsCameraMoveFlagSet(CameraMoveFlag flag) const {
    return (cameraMoveFlags & static_cast<uint32_t>(flag)) != 0;
}

void App::SetCameraMoveFlag(CameraMoveFlag flag, bool enabled) {
    const uint32_t flagBit = static_cast<uint32_t>(flag);
    if (enabled) {
        cameraMoveFlags |= flagBit;
    } else {
        cameraMoveFlags &= ~flagBit;
    }
}

void App::ClearCameraMoveFlags() {
    cameraMoveFlags = 0;
}

void App::AddCameraMouseDelta(int deltaX, int deltaY) {
    constexpr float MouseSensitivity = 0.16f;

    targetCameraYaw -= deltaX * MouseSensitivity;
    targetCameraPitch += deltaY * MouseSensitivity;
    targetCameraPitch = BE1::Clamp(targetCameraPitch, -90.0f, 90.0f);
}

void App::AddCameraPanDelta(int deltaX, int deltaY) {
    if (!mainRenderContext || mainRenderContext->GetWidth() <= 0 || mainRenderContext->GetHeight() <= 0) {
        return;
    }

    const float width = static_cast<float>(mainRenderContext->GetWidth());
    const float height = static_cast<float>(mainRenderContext->GetHeight());
    const float aspectRatio = width / height;

    float fovX;
    float fovY;
    RenderCamera::CalculateFov(cameraReferenceFovX, CameraReferenceAspectRatio, aspectRatio, &fovX, &fovY);

    const float unitsPerPixelX = 2.0f * targetCameraDistance * BE1::Math::Tan(DEG2RAD(fovX * 0.5f)) / width;
    const float unitsPerPixelY = 2.0f * targetCameraDistance * BE1::Math::Tan(DEG2RAD(fovY * 0.5f)) / height;
    const BE1::Mat3 cameraAxis = BE1::Angles(0.0f, targetCameraPitch, targetCameraYaw).ToMat3();

    targetCameraCenter = targetCameraCenter + cameraAxis[1] * (deltaX * unitsPerPixelX) + cameraAxis[2] * (deltaY * unitsPerPixelY);
}

void App::AddCameraDistance(int delta) {
    constexpr float MouseWheelDelta = 120.0f;
    constexpr float MouseWheelZoomRatio = 0.08f;

    const float wheelSteps = (float)delta / MouseWheelDelta;
    SetCameraDistance(targetCameraDistance * BE1::Math::Pow(1.0f - MouseWheelZoomRatio, wheelSteps));
}

void App::SetCameraPitchYaw(float pitch, float yaw) {
    targetCameraPitch = BE1::Clamp(pitch, -90.0f, 90.0f);
    targetCameraYaw = yaw;
}

void App::SetCameraDistance(float distance) {
    targetCameraDistance = BE1::Clamp(distance, CameraMinDistance, cameraMaxDistance);
}

void App::SetCameraOrbit(const BE1::Vec3 &center, float distance) {
    SetCameraControlMode(CameraControlMode::Orbit);
    targetCameraCenter = center;
    SetCameraDistance(distance);
}

void App::SetCameraMaxDistance(float maxDistance) {
    cameraMaxDistance = BE1::Max(maxDistance, CameraMinDistance);
    // 최대 거리를 줄이면 보간 중인 카메라도 즉시 제한한다.
    cameraDistance = BE1::Min(cameraDistance, cameraMaxDistance);
    targetCameraDistance = BE1::Min(targetCameraDistance, cameraMaxDistance);
}

BE1::Vec3 App::GetCameraOrigin() const {
    if (cameraControlMode == CameraControlMode::Fly) {
        return cameraOrigin;
    }

    return cameraCenter - BE1::Angles(0.0f, cameraPitch, cameraYaw).ToXAxis() * cameraDistance;
}

BE1::Mat3 App::GetCameraAxis() const {
    return BE1::Angles(0.0f, cameraPitch, cameraYaw).ToMat3();
}

void App::GetCameraOriginAxis(BE1::Vec3 &outOrigin, BE1::Mat3 &outAxis) const {
    outAxis = GetCameraAxis();

    if (cameraControlMode == CameraControlMode::Fly) {
        outOrigin = cameraOrigin;
    } else {
        outOrigin = cameraCenter - outAxis[0] * cameraDistance;
    }
}

void App::TakeScreenshot() {
    BE1::cmdSystem.BufferCommandText(BE1::CmdSystem::Execution::Now, "screenshot");
}

void App::RenderPendingCaptureRequests() {
    if (!pendingScreenshotCapture && !pendingEnvShotCapture && !pendingDiffuseIrradianceEnvShotCapture && !pendingSpecularPrefilteredEnvShotCapture) {
        return;
    }

    BE1::Vec3 cameraOrigin;
    BE1::Mat3 cameraAxis;
    GetCameraOriginAxis(cameraOrigin, cameraAxis);

    const BE1::Str documentDir = BE1::fileSystem.GetUserDocumentDir();

    if (pendingScreenshotCapture) {
        pendingScreenshotCapture = false;

        char path[BE1::MaxAbsolutePath];
        int fileIndex;
        for (fileIndex = 0; fileIndex < 1000; ++fileIndex) {
            BE1::Str::snPrintf(path, sizeof(path), "%s/Screenshots/scene_capture_%03i.png", documentDir.c_str(), fileIndex);
            if (!BE1::fileSystem.FileExists(path)) {
                break;
            }
        }

        if (fileIndex < 1000) {
            RenderCapture::CaptureSceneToFile(mainRenderContext, renderWorld, ~0u, false, BE1::Color4::black, cameraOrigin, cameraAxis, 60.0f, false, static_cast<int>(mainRenderContext->GetWidth()), static_cast<int>(mainRenderContext->GetHeight()), path);
        } else {
            BE_WARNLOG("App::RenderPendingCaptureRequests: too many scene capture files exist\n");
        }
    }

    if (pendingEnvShotCapture) {
        pendingEnvShotCapture = false;

        char path[BE1::MaxAbsolutePath];
        int fileIndex;
        for (fileIndex = 0; fileIndex < 1000; ++fileIndex) {
            BE1::Str::snPrintf(path, sizeof(path), "%s/Screenshots/env_capture_%03i.dds", documentDir.c_str(), fileIndex);
            if (!BE1::fileSystem.FileExists(path)) {
                break;
            }
        }

        if (fileIndex < 1000) {
            RenderCapture::CaptureEnvCubeToFile(mainRenderContext, renderWorld, ~0u, false, false, BE1::Color4::black, cameraOrigin, BE1::CmToUnit(5.0f), BE1::MeterToUnit(100.0f), true, 256, path);
        } else {
            BE_WARNLOG("App::RenderPendingCaptureRequests: too many environment capture files exist\n");
        }
    }

    if (pendingDiffuseIrradianceEnvShotCapture) {
        pendingDiffuseIrradianceEnvShotCapture = false;

        char path[BE1::MaxAbsolutePath];
        int fileIndex;
        for (fileIndex = 0; fileIndex < 1000; ++fileIndex) {
            BE1::Str::snPrintf(path, sizeof(path), "%s/Screenshots/diffuse_irradiance_capture_%03i.dds", documentDir.c_str(), fileIndex);
            if (!BE1::fileSystem.FileExists(path)) {
                break;
            }
        }

        if (fileIndex < 1000) {
            RenderCapture::CaptureDiffuseIrradianceEnvCubeToFile(mainRenderContext, renderWorld, ~0u, false, cameraOrigin, BE1::CmToUnit(5.0f), BE1::MeterToUnit(100.0f), true, 16, 256, path);
        } else {
            BE_WARNLOG("App::RenderPendingCaptureRequests: too many diffuse irradiance environment capture files exist\n");
        }
    }

    if (pendingSpecularPrefilteredEnvShotCapture) {
        pendingSpecularPrefilteredEnvShotCapture = false;

        char path[BE1::MaxAbsolutePath];
        int fileIndex;
        for (fileIndex = 0; fileIndex < 1000; ++fileIndex) {
            BE1::Str::snPrintf(path, sizeof(path), "%s/Screenshots/specular_prefiltered_capture_%03i.dds", documentDir.c_str(), fileIndex);
            if (!BE1::fileSystem.FileExists(path)) {
                break;
            }
        }

        if (fileIndex < 1000) {
            RenderCapture::CaptureSpecularPrefilteredEnvCubeToFile(mainRenderContext, renderWorld, ~0u, false, cameraOrigin, BE1::CmToUnit(5.0f), BE1::MeterToUnit(100.0f), true, 256, 256, path);
        } else {
            BE_WARNLOG("App::RenderPendingCaptureRequests: too many specular prefiltered environment capture files exist\n");
        }
    }
}

void App::RenderBootstrapScreen() {
    const float width = static_cast<float>(mainRenderContext->GetWidth());
    const float height = static_cast<float>(mainRenderContext->GetHeight());
    const float progress = BE1::Clamp(renderSystem->GetShaderPipelineBootstrapProgress(), 0.0f, 1.0f);
    const bool bootstrapFailed = state == State::BootstrapFailed;

    const float barWidth = BE1::Clamp(width * 0.8f, 8.0f, 960.0f);
    constexpr float barHeight = 8.0f;
    constexpr float barPadding = 2.0f;
    const float x = (width - barWidth) * 0.5f;
    const float y = height * 0.75f;

    // GUI camera 는 render target 을 clear 하지 않으므로, 불투명 사각형으로 화면 전체를 덮는다.
    mainRenderContext->SetColor(BE1::Color4::black);
    mainRenderContext->DrawBar(0.0f, 0.0f, width, height);

    mainRenderContext->SetColor(BE1::Color4(0.14f, 0.14f, 0.07f, 1.0f));
    mainRenderContext->DrawBar(x, y, barWidth, barHeight);

    const BE1::Color4 fillColor = bootstrapFailed ? BE1::Color4(0.8f, 0.1f, 0.1f, 1.0f) : BE1::Color4(0.63f, 0.63f, 0.03f, 1.0f);
    const float fillWidth = (barWidth - barPadding * 2.0f) * progress;
    if (fillWidth > 0.0f) {
        mainRenderContext->SetColor(fillColor);
        mainRenderContext->DrawBar(x + barPadding, y + barPadding, fillWidth, barHeight - barPadding * 2.0f);
    }

    const int progressPercent = static_cast<int>(progress * 100.0f + 0.5f);
    const char *statusText = bootstrapFailed ? "Shader pipeline build failed" : BE1::va("Building shader pipelines... %d%%", progressPercent);

    mainRenderContext->SetFont(fontManager.defaultFont);
    mainRenderContext->SetTextScale(1.0f);
    mainRenderContext->SetTextShadowColor(BE1::Color4::black);
    mainRenderContext->SetTextShadowOffset(1.0f, 1.0f);
    mainRenderContext->SetColor(bootstrapFailed ? BE1::Color4(1.0f, 0.35f, 0.35f, 1.0f) : BE1::Color4::white);
    mainRenderContext->DrawString(0.0f, BE1::Max(y - 32.0f, 0.0f), statusText, DrawTextFlag::Center | DrawTextFlag::DropShadows);

    renderWorld->RenderGUI(mainRenderContext->GetGuiMesh());
}

void App::RenderScene() {
    uint32_t w = mainRenderContext->GetWidth();
    uint32_t h = mainRenderContext->GetHeight();
    float aspectRatio = (float)w / h;

    RenderCamera::Desc cameraDesc;
    //cameraDesc.flags |= RenderCamera::Flag::DisableAsyncPSOBuild;
    cameraDesc.projectionPolicy = RHI::renderer->GetProjectionPolicy();
    cameraDesc.infiniteZFar = true;
    cameraDesc.clearMethod = RenderCamera::ClearMethod::Sky;
    //cameraDesc.clearColorMode = RenderCamera::ClearColorMode::RenderTargetDefault;
    cameraDesc.orthogonal = false;
    cameraDesc.outputRect.Set(0, 0, w, h);
    cameraDesc.renderWidth = w;
    cameraDesc.renderHeight = h;
    GetCameraOriginAxis(cameraDesc.origin, cameraDesc.axis);
    RenderCamera::CalculateFov(cameraReferenceFovX, CameraReferenceAspectRatio, aspectRatio, &cameraDesc.fovX, &cameraDesc.fovY);
    cameraDesc.zNear = BE1::MeterToUnit(0.1f);
    cameraDesc.zFar = BE1::MeterToUnit(2000.0f);
    if (scene) {
        cameraDesc.zFar = BE1::Max(cameraDesc.zFar, scene->GetMinCameraFarDistance(cameraDesc.origin));
    }
    if (cameraDesc.orthogonal) {
        cameraDesc.sizeX = cameraDistance * BE1::Math::Tan(cameraDesc.fovX * 0.5f) * 0.5f;
        cameraDesc.sizeY = cameraDesc.sizeX / aspectRatio;
    }
    renderCamera->Update(cameraDesc);

    renderWorld->RenderScene(renderCamera);
}

void App::RenderGUI() {
    mainRenderContext->SetFont(mainFont);
    mainRenderContext->SetColor(BE1::Color4::white);
    mainRenderContext->SetTextShadowColor(BE1::Color4::black);
    mainRenderContext->SetTextShadowOffset(1, 1);

    constexpr int textLineHeight = 30;
    int x = 4;
    int y = 4;

    if (app_showFps.Get()) {
        const float statFps = statFrameAverageMsec > 0.0f ? 1000.0f / statFrameAverageMsec : 0.0f;

        mainRenderContext->DrawString(x, y, BE1::va("FPS: %.1f", statFps), DrawTextFlag::Right | DrawTextFlag::AddOutlines); y += textLineHeight;
    }

    if (app_showStats.Get()) {
        const uint64_t videoMemBudgetBytes = renderSystem->GetVideoMemoryUsage().budgetBytes;
        const uint64_t videoMemUsageBytes = renderSystem->GetVideoMemoryUsage().usageBytes;

        const uint64_t textureStreamingBudgetBytes = textureManager.GetStreamingTextureMemoryBudgetBytes();
        const uint64_t textureStreamingUsageBytes = textureManager.GetStreamingTextureMemoryUsageBytes();

        const float statRenderFrontendMsec = statRenderFrontendAverageMsec;
        const float statRenderBackendMsec = renderSystem->GetBackend()->GetStatRenderAverageMsec();
        const float statGpuMsec = mainRenderContext->GetStatGpuAverageMsec();

        const RenderContext::Stats renderStats = mainRenderContext->GetStats();

        const uint64_t statLightCullingZBinBytes = static_cast<uint64_t>(renderStats.lightCullingZBinCount) * sizeof(uint32_t);
        const uint64_t statLightCullingWordBytes = static_cast<uint64_t>(renderStats.lightCullingWordCount) * sizeof(uint32_t);

        mainRenderContext->DrawString(x, y, BE1::va("Frame: %.2f ms", statFrameAverageMsec), DrawTextFlag::Right | DrawTextFlag::AddOutlines); y += textLineHeight;
        mainRenderContext->DrawString(x, y, BE1::va("Game: %.2f ms", statGameAverageMsec), DrawTextFlag::Right | DrawTextFlag::AddOutlines); y += textLineHeight;
        mainRenderContext->DrawString(x, y, BE1::va("Render Frontend: %.2f ms", statRenderFrontendMsec), DrawTextFlag::Right | DrawTextFlag::AddOutlines); y += textLineHeight;
        mainRenderContext->DrawString(x, y, BE1::va("Render Backend: %.2f ms", statRenderBackendMsec), DrawTextFlag::Right | DrawTextFlag::AddOutlines); y += textLineHeight;
        mainRenderContext->DrawString(x, y, BE1::va("GPU: %.2f ms", statGpuMsec), DrawTextFlag::Right | DrawTextFlag::AddOutlines); y += textLineHeight;

        mainRenderContext->DrawString(x, y, BE1::va("Objects: %u, Draws: %u, Tris: %llu", renderStats.visibleObjectCount, renderStats.drawCount, renderStats.drawTriangleCount), DrawTextFlag::Right | DrawTextFlag::AddOutlines); y += textLineHeight;
        mainRenderContext->DrawString(x, y, BE1::va("Instance Tables: %u, Upload: %s", renderStats.instanceTableAllocCount, BE1::Str::FormatBytes(renderStats.instanceTableUploadBytes).c_str()), DrawTextFlag::Right | DrawTextFlag::AddOutlines); y += textLineHeight;
        mainRenderContext->DrawString(x, y, BE1::va("Dynamic Buffer Used: %s", BE1::Str::FormatBytes(renderStats.dynamicBufferUsedBytes).c_str()), DrawTextFlag::Right | DrawTextFlag::AddOutlines); y += textLineHeight;

        mainRenderContext->DrawString(x, y, BE1::va("Lights: %u (Point: %u, Spot: %u, Directional: %u)", renderStats.visibleLightCount, renderStats.visiblePointLightCount, renderStats.visibleSpotLightCount, renderStats.visibleDirectionalLightCount), DrawTextFlag::Right | DrawTextFlag::AddOutlines); y += textLineHeight;
        mainRenderContext->DrawString(x, y, BE1::va("Light Culling Thread Groups: %llu", renderStats.lightCullingThreadGroupCount), DrawTextFlag::Right | DrawTextFlag::AddOutlines); y += textLineHeight;
        mainRenderContext->DrawString(x, y, BE1::va("Light Culling Z-bins: %u, Memory: %s", renderStats.lightCullingZBinCount, BE1::Str::FormatBytes(statLightCullingZBinBytes).c_str()), DrawTextFlag::Right | DrawTextFlag::AddOutlines); y += textLineHeight;
        mainRenderContext->DrawString(x, y, BE1::va("Light Culling Tile Masks: %u words, Memory: %s", renderStats.lightCullingWordCount, BE1::Str::FormatBytes(statLightCullingWordBytes).c_str()), DrawTextFlag::Right | DrawTextFlag::AddOutlines); y += textLineHeight;

        mainRenderContext->DrawString(x, y, BE1::va("Shadow Atlas Lights Candidates: %u, Skipped: %u, Downgraded: %u, Failed: %u", renderStats.shadowAtlasCandidateCount, renderStats.shadowAtlasSkippedLightCount, renderStats.shadowAtlasResolutionDowngradeCount, renderStats.shadowAtlasAllocationFailureCount), DrawTextFlag::Right | DrawTextFlag::AddOutlines); y += textLineHeight;
        mainRenderContext->DrawString(x, y, BE1::va("Shadow Atlas Views Update: %u, Reused: %u, Rendered: %u", renderStats.shadowAtlasUpdateViewCount, renderStats.shadowAtlasReusedViewCount, renderStats.shadowAtlasRenderedViewCount), DrawTextFlag::Right | DrawTextFlag::AddOutlines); y += textLineHeight;

        mainRenderContext->DrawString(x, y, BE1::va("Video Memory: %s / %s", BE1::Str::FormatBytes(videoMemUsageBytes).c_str(), BE1::Str::FormatBytes(videoMemBudgetBytes).c_str()), DrawTextFlag::Right | DrawTextFlag::AddOutlines); y += textLineHeight;
        mainRenderContext->DrawString(x, y, BE1::va("Mipmap Streaming: %s / %s", BE1::Str::FormatBytes(textureStreamingUsageBytes).c_str(), BE1::Str::FormatBytes(textureStreamingBudgetBytes).c_str()), DrawTextFlag::Right | DrawTextFlag::AddOutlines); y += textLineHeight;
    }

    renderWorld->RenderGUI(mainRenderContext->GetGuiMesh());
}

void App::SetConvolutionBloomAperturePreset(App::AperturePreset aperturePreset) {
    char filename[128];
    switch (aperturePreset) {
    case App::AperturePreset::Triangle:
        BE1::Str::snPrintf(filename, sizeof(filename), "EngineTextures/Apertures/Triangle.png");
        break;
    case App::AperturePreset::Square:
        BE1::Str::snPrintf(filename, sizeof(filename), "EngineTextures/Apertures/Square.png");
        break;
    case App::AperturePreset::HorzRectangle:
        BE1::Str::snPrintf(filename, sizeof(filename), "EngineTextures/Apertures/RectangleHorz.png");
        break;
    case App::AperturePreset::VertRectangle:
        BE1::Str::snPrintf(filename, sizeof(filename), "EngineTextures/Apertures/RectangleVert.png");
        break;
    case App::AperturePreset::DoubleSlit:
        BE1::Str::snPrintf(filename, sizeof(filename), "EngineTextures/Apertures/Double Slit.png");
        break;
    case App::AperturePreset::Pentagon:
        BE1::Str::snPrintf(filename, sizeof(filename), "EngineTextures/Apertures/Pentagon.png");
        break;
    case App::AperturePreset::Hexagon:
        BE1::Str::snPrintf(filename, sizeof(filename), "EngineTextures/Apertures/Hexagon.png");
        break;
    case App::AperturePreset::Heptagon:
        BE1::Str::snPrintf(filename, sizeof(filename), "EngineTextures/Apertures/Heptagon.png");
        break;
    case App::AperturePreset::Octagon:
        BE1::Str::snPrintf(filename, sizeof(filename), "EngineTextures/Apertures/Octagon.png");
        break;
    case App::AperturePreset::Circle1:
        BE1::Str::snPrintf(filename, sizeof(filename), "EngineTextures/Apertures/Circle 1.png");
        break;
    case App::AperturePreset::Circle2:
        BE1::Str::snPrintf(filename, sizeof(filename), "EngineTextures/Apertures/Circle 2.png");
        break;
    case App::AperturePreset::Pupil:
        BE1::Str::snPrintf(filename, sizeof(filename), "EngineTextures/Apertures/Pupil.png");
        break;
    case App::AperturePreset::Pupil2:
        BE1::Str::snPrintf(filename, sizeof(filename), "EngineTextures/Apertures/Pupil 2.png");
        break;
    default:
        return;
    }

    convolutionBloomApertureTexture = textureManager.GetTexture(filename, Texture::Flag::HighQuality | Texture::Flag::LinearColorSpace);
}

void App::RegenerateConvolutionBloomKernel() {
    if (app_convolutionBloomKernelSource.Get() != static_cast<int>(App::ConvolutionBloomKernelSource::GenerateFromAperture)) {
        return;
    }

    if (convolutionBloomKernelGenerationRequestSerial != 0) {
        convolutionBloomKernelNeedsRegeneration = true;
        return;
    }

    const uint64_t requestSerial = renderSystem->RequestConvolutionBloomKernelGeneration(convolutionBloomApertureTexture,
        r_convolutionBloomApertureScale.Get(), r_convolutionBloomDiffractionExponent.Get(),
        r_convolutionBloomDispersionAmount.Get(), r_convolutionBloomKernelContrast.Get());
    if (requestSerial == 0) {
        return;
    }

    convolutionBloomKernelNeedsRegeneration = false;
    convolutionBloomKernelGenerationRequestSerial = requestSerial;
}

void App::ProcessConvolutionBloomKernelGenerationResult() {
    if (convolutionBloomKernelGenerationRequestSerial == 0) {
        return;
    }

    if (app_convolutionBloomKernelSource.Get() != static_cast<int>(App::ConvolutionBloomKernelSource::GenerateFromAperture)) {
        convolutionBloomKernelNeedsRegeneration = false;
        convolutionBloomKernelGenerationRequestSerial = 0;
        return;
    }

    bool generationSucceeded = false;
    if (!renderSystem->GetConvolutionBloomKernelGenerationResult(convolutionBloomKernelGenerationRequestSerial, generationSucceeded)) {
        return;
    }
    convolutionBloomKernelGenerationRequestSerial = 0;

    // 결과를 받기 전에 다시 RegenerateConvolutionBloomKernel 이 호출되었으면, 다시 요청을 넣는다.
    if (convolutionBloomKernelNeedsRegeneration) {
        RegenerateConvolutionBloomKernel();
        return;
    }

    if (!generationSucceeded) {
        BE_WARNLOG("App::ProcessConvolutionBloomKernelGenerationResult: failed to generate convolution bloom kernel\n");
        return;
    }

    // 생성된 kernel 이미지를 CPU 로 읽는다.
    BE1::Image kernelImage;
    if (!renderSystem->GetConvolutionBloomKernelGenerator().ReadKernelImage(kernelImage)) {
        BE_WARNLOG("App::ProcessConvolutionBloomKernelGenerationResult: failed to read generated convolution bloom kernel\n");
        return;
    }

    char kernelTextureName[128];
    BE1::Str::snPrintf(kernelTextureName, sizeof(kernelTextureName), "_Generated/ConvolutionBloom/ApertureKernel_%u", ++convolutionBloomGeneratedKernelSerial);
    if (renderCamera->GetBloomResources().SetConvolutionBloomKernelFromImage(kernelTextureName, kernelImage, true)) {
        convolutionBloomGeneratedKernelTexture = renderCamera->GetBloomResources().GetFFTBloomKernelTexture();
    } else {
        BE_WARNLOG("App::ProcessConvolutionBloomKernelGenerationResult: failed to create generated convolution bloom kernel texture\n");
    }
}

void App::GetConvolutionBloomKernelPresetName(int presetIndex, char *buffer, int bufferSize) const {
    BE1::Str::snPrintf(buffer, bufferSize, "CGV_Bloom_%02i.EXR", presetIndex + 1);
}

void App::SetConvolutionBloomKernelPreset(int presetIndex) {
    char filename[128];
    GetConvolutionBloomKernelPresetName(presetIndex, filename, sizeof(filename));

    BE1::Str filePath;
    filePath.AppendPath("BloomKernels");
    filePath.AppendPath(filename);

    if (renderCamera->GetBloomResources().SetConvolutionBloomKernelFromFile(filePath)) {
        convolutionBloomGeneratedKernelTexture.reset();
    }
}
