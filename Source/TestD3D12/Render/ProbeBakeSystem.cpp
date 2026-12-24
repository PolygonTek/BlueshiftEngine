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
#include "ProbeBakeSystem.h"
#include "RenderWork/ProbeBakeRenderWork.h"
#include "RenderCapture.h"
#include "RenderContext.h"
#include "RenderSystem.h"
#include "Frontend/RenderCamera.h"
#include "Frontend/RenderWorld.h"
#include "Texture/Texture.h"
#include "Image/Image.h"

void ProbeBakeSystem::Init() {
    skyLightRequests.Clear();
    activeSkyLightRequest = {};
    activeBakeJob.reset();
}

void ProbeBakeSystem::Shutdown() {
    SAFE_DELETE(skyCaptureCamera);
    skyLightRequests.Clear();
    activeSkyLightRequest = {};
    activeBakeJob.reset();
}

void ProbeBakeSystem::ScheduleSkyLightProbeBake(RenderWorld *renderWorld, BakeMode bakeMode) {
    assert(BE1::Engine::IsInMainThread());

    // 동일한 입력은 중복 예약하지 않되, TimeSliced 진행 중에 들어온 Full 요청은 유지한다.
    if (activeBakeJob && activeSkyLightRequest.renderWorld == renderWorld &&
        (bakeMode == BakeMode::TimeSliced || activeSkyLightRequest.bakeMode == BakeMode::Full)) {
        if (bakeStage == BakeStage::PendingCapture) {
            return;
        }

        const SkyLight *skyLight = renderWorld ? renderWorld->GetSkyLight() : nullptr;
        if (skyLight && activeSkyLightRequest.bakeInputRevision == skyLight->GetBakeInputRevision()) {
            return;
        }
    }

    // 같은 renderWorld 의 대기 요청은 하나로 합치고 Full 을 우선한다.
    for (SkyLightBakeRequest &request : skyLightRequests) {
        if (request.renderWorld == renderWorld) {
            if (bakeMode == BakeMode::Full) {
                request.bakeMode = BakeMode::Full;
            }
            return;
        }
    }

    SkyLightBakeRequest request;
    request.renderWorld = renderWorld;
    request.bakeMode = bakeMode;
    skyLightRequests.Append(request);
}

void ProbeBakeSystem::CancelSkyLightProbeBake(RenderWorld *renderWorld) {
    assert(BE1::Engine::IsInMainThread());

    for (int32_t index = skyLightRequests.Count() - 1; index >= 0; --index) {
        if (skyLightRequests[index].renderWorld == renderWorld) {
            skyLightRequests.RemoveIndex(index);
        }
    }

    if (activeBakeJob && activeSkyLightRequest.renderWorld == renderWorld) {
        activeBakeJob->Cancel();
        activeBakeJob.reset();
        activeSkyLightRequest = {};
    }
}

static bool CreateRadianceCubemap(int32_t size, bool useHDR, SharedPtr<Texture> &outTexture) {
    const BE1::Image::Format format = useHDR ? BE1::Image::Format::R11G11B10_FLOAT : BE1::Image::Format::R8G8B8A8;

    // radiance cubemap 은 항상 linear 포맷을 사용한다.
    SharedPtr<BE1::Image> textureImage = MakeShared<BE1::Image>();
    textureImage->InitCubeFromMemory(size, 1, format, BE1::Image::GammaSpace::Linear, nullptr);

    const Texture::Flag textureFlags = Texture::Flag::RenderTarget | Texture::Flag::UnorderedAccess | Texture::Flag::AllocateEmptyMipmaps | Texture::Flag::HighQuality | Texture::Flag::NonPowerOfTwo;
    SharedPtr<Texture> texture = MakeShared<Texture>();
    if (!texture->CreateCube(textureImage, textureFlags)) {
        return false;
    }

    outTexture = std::move(texture);
    return true;
}

void ProbeBakeSystem::Prepare(RenderContext *renderContext, RenderWorld *mainWorld) {
    assert(BE1::Engine::IsInMainThread());
    assert(!RenderContext::activeContext);

    if (activeBakeJob) {
        if (activeBakeJob->IsCancelled()) {
            return;
        }

        // 각 slice 는 같은 그래픽스 큐에서 순서대로 실행되므로 이전 프레임의 GPU 완료를 기다리지 않는다.
        if (bakeStage == BakeStage::Captured) {
            EnqueueBakeSlice(ProbeBakeJob::Slice::Base, true);
        } else if (bakeStage == BakeStage::BaseSubmitted) {
            EnqueueBakeSlice(ProbeBakeJob::Slice::RemainingMips, false);
        }
        return;
    }

    SkyLightBakeRequest request;
    int32_t requestIndex = -1;
    bool colorClear = false;

    for (int32_t index = 0; index < skyLightRequests.Count(); ) {
        const SkyLightBakeRequest &candidate = skyLightRequests[index];
        const SkyLight *skyLight = candidate.renderWorld ? candidate.renderWorld->GetSkyLight() : nullptr;

        if (!skyLight) {
            skyLightRequests.RemoveIndex(index);
            continue;
        }

        const SharedPtr<Texture> &radianceCubeMap = skyLight->GetDesc().radianceCubeMap;
        if (radianceCubeMap) {
            const RHI::Texture *rhiTexture = radianceCubeMap->GetRHITexture();
            const bool preparationPending = radianceCubeMap->GetState() == Texture::State::Loading || (rhiTexture && rhiTexture->GetStatus() == RHI::GPUResourceStatus::Pending);

            // 외부 radiance cubemap 가 아직 GPU 에서 준비가 되지 않았다면, 스킵하고 다음 요청을 처리한다.
            if (preparationPending) {
                ++index;
                continue;
            }
        } else {
            // RenderWorld sky 를 캡처할 때는 하늘 resource 가 모두 준비될 때까지 요청을 큐에 유지한다.
            const RenderWorld::SkyState skyState = candidate.renderWorld->GetSkyState();
            if (skyState == RenderWorld::SkyState::Pending) {
                ++index;
                continue;
            }
            colorClear = skyState == RenderWorld::SkyState::None;
        }

        request = candidate;
        requestIndex = index;
        break;
    }

    if (requestIndex < 0) {
        return;
    }

    const SkyLight *skyLight = request.renderWorld->GetSkyLight();
    SharedPtr<Texture> radianceCubeMap = skyLight->GetDesc().radianceCubeMap;
    const bool needsCapture = !radianceCubeMap;
    const bool fullBake = request.bakeMode == BakeMode::Full;
    const bool captureInMainFrame = needsCapture && !fullBake && request.renderWorld == mainWorld;
    if (needsCapture) {
        static constexpr int32_t radianceCubemapSize = 256;
        if (!CreateRadianceCubemap(radianceCubemapSize, true, radianceCubeMap)) {
            skyLightRequests.RemoveIndex(requestIndex);
            ApplySkyLightBakeResult(request, nullptr);
            BE_WARNLOG("ProbeBakeSystem::Prepare: failed to create sky light radiance cubemap\n");
            return;
        }
    }

    // Full 이거나 main world 가 아닌 경우 여기서 즉시 radiance cubemap 을 캡처한다.
    // main world 의 time sliced bake 는 BeginFrame 에서 최신 설정으로 캡처한다.
    if (needsCapture && !captureInMainFrame) {
        RenderCamera camera;
        if (!RenderCapture::CaptureSkyCubemap(request.renderWorld, camera, skyLight->GetDesc().bakeSettings, colorClear, radianceCubeMap, renderContext)) {
            skyLightRequests.RemoveIndex(requestIndex);
            ApplySkyLightBakeResult(request, nullptr);
            BE_WARNLOG("ProbeBakeSystem::Prepare: sky light radiance capture failed\n");
            return;
        }
    }

    request.bakeInputRevision = skyLight->GetBakeInputRevision();
    skyLightRequests.RemoveIndex(requestIndex);

    ProbeBakeJob::Desc bakeJobDesc;
    bakeJobDesc.radianceCubeMap = std::move(radianceCubeMap);
    bakeJobDesc.outputFlags = ProbeBakeJob::OutputFlag::All;
    activeSkyLightRequest = request;
    activeBakeJob = MakeShared<ProbeBakeJob>(std::move(bakeJobDesc));

    if (fullBake) {
        EnqueueBakeSlice(ProbeBakeJob::Slice::Full, needsCapture);
    } else if (!needsCapture) {
        // 외부 radiance cubemap 은 이미 mip chain 을 가지고 있다.
        EnqueueBakeSlice(ProbeBakeJob::Slice::Base, false);
    } else if (captureInMainFrame) {
        bakeStage = BakeStage::PendingCapture;
    } else {
        bakeStage = BakeStage::Captured;
    }
}

void ProbeBakeSystem::CapturePendingSky(RenderWorld *renderWorld) {
    assert(BE1::Engine::IsInMainThread());

    if (bakeStage != BakeStage::PendingCapture || activeSkyLightRequest.renderWorld != renderWorld) {
        return;
    }

    // 카메라의 렌더 타겟을 각 면과 이후 갱신에서 재사용한다.
    if (!skyCaptureCamera) {
        skyCaptureCamera = new RenderCamera;
    }

    const SkyLight *skyLight = renderWorld->GetSkyLight();
    activeSkyLightRequest.bakeInputRevision = skyLight->GetBakeInputRevision();
    const bool colorClear = renderWorld->GetSkyState() == RenderWorld::SkyState::None;
    if (!RenderCapture::CaptureSkyCubemap(renderWorld, *skyCaptureCamera, skyLight->GetDesc().bakeSettings, colorClear, activeBakeJob->GetRadianceCubeMap())) {
        CompleteBake(*activeBakeJob, false);
        return;
    }

    // 캡처한 프레임에는 베이크를 제출하지 않는다.
    bakeStage = BakeStage::Captured;
}

void ProbeBakeSystem::EnqueueBakeSlice(ProbeBakeJob::Slice slice, bool generateRadianceMipChain) {
    renderSystem->EnqueueRenderWork(MakeUnique<ProbeBakeRenderWork>(activeBakeJob, slice, generateRadianceMipChain));
    bakeStage = slice == ProbeBakeJob::Slice::Base ? BakeStage::BaseSubmitted : BakeStage::AwaitingCompletion;
}

void ProbeBakeSystem::CompleteBake(const ProbeBakeJob &job, bool succeeded) {
    assert(BE1::Engine::IsInMainThread());

    // 취소되었거나 새로운 bake 가 시작되었다면 완료 결과를 무시한다.
    if (activeBakeJob.get() != &job) {
        return;
    }

    ApplySkyLightBakeResult(activeSkyLightRequest, succeeded ? &job : nullptr);
    activeSkyLightRequest = {};
    activeBakeJob.reset();

    if (!succeeded) {
        BE_WARNLOG("ProbeBakeSystem::CompleteBake: sky light cubemap regeneration failed\n");
    }
}

void ProbeBakeSystem::ApplySkyLightBakeResult(const SkyLightBakeRequest &request, const ProbeBakeJob *result) {
    RenderWorld *renderWorld = request.renderWorld;
    if (!renderWorld || !renderWorld->hasSkyLight) {
        return;
    }

    if (result) {
        renderWorld->skyLight.ApplyBakeResult(request.bakeInputRevision, true, result->GetDiffuseIrradianceCubeMap(), result->GetSpecularPrefilteredCubeMap(), result->GetRadianceSHCoefficients());
    } else {
        renderWorld->skyLight.ApplyBakeResult(request.bakeInputRevision, false, nullptr, nullptr, nullptr);
    }
}
