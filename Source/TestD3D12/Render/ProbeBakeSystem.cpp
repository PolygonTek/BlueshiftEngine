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
#include "Frontend/RenderWorld.h"
#include "Texture/Texture.h"
#include "Image/Image.h"

void ProbeBakeSystem::Init() {
    envLightRequests.Clear();
    activeEnvironmentLightRequest = {};

    nextBakeSerial = 0;
    activeBakeSerial = 0;
}

void ProbeBakeSystem::Shutdown() {
    envLightRequests.Clear();
    activeEnvironmentLightRequest = {};

    nextBakeSerial = 0;
    activeBakeSerial = 0;
}

void ProbeBakeSystem::ScheduleEnvironmentLightProbeBake(RenderWorld *renderWorld) {
    assert(BE1::Engine::IsInMainThread());

    // 동일한 입력의 요청이라면, 이미 진행 중인 베이크를 중복 예약하지 않는다.
    if (activeBakeSerial != 0 && activeEnvironmentLightRequest.renderWorld == renderWorld) {
        const EnvironmentLight *envLight = renderWorld ? renderWorld->GetEnvironmentLight() : nullptr;
        if (envLight && activeEnvironmentLightRequest.bakeInputRevision == envLight->GetBakeInputRevision()) {
            return;
        }
    }

    // 같은 renderWorld 의 대기 요청은 하나만 유지한다. 최신 입력은 베이크 시작 시 읽는다.
    for (const EnvironmentLightBakeRequest &request : envLightRequests) {
        if (request.renderWorld == renderWorld) {
            return;
        }
    }

    EnvironmentLightBakeRequest request;
    request.renderWorld = renderWorld;
    envLightRequests.Append(request);
}

void ProbeBakeSystem::CancelEnvironmentLightProbeBake(RenderWorld *renderWorld) {
    assert(BE1::Engine::IsInMainThread());

    for (int32_t index = envLightRequests.Count() - 1; index >= 0; --index) {
        if (envLightRequests[index].renderWorld == renderWorld) {
            envLightRequests.RemoveIndex(index);
        }
    }

    if (activeBakeSerial != 0 && activeEnvironmentLightRequest.renderWorld == renderWorld) {
        activeEnvironmentLightRequest = {};
        activeBakeSerial = 0;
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

void ProbeBakeSystem::Prepare(RenderContext *renderContext) {
    assert(BE1::Engine::IsInMainThread());
    assert(!RenderContext::activeContext);

    if (activeBakeSerial != 0) {
        return;
    }

    EnvironmentLightBakeRequest request;
    int32_t requestIndex = -1;
    bool colorClear = false;

    for (int32_t index = 0; index < envLightRequests.Count(); ) {
        const EnvironmentLightBakeRequest &candidate = envLightRequests[index];
        const EnvironmentLight *envLight = candidate.renderWorld ? candidate.renderWorld->GetEnvironmentLight() : nullptr;

        if (!envLight) {
            envLightRequests.RemoveIndex(index);
            continue;
        }

        const SharedPtr<Texture> &radianceCubeMap = envLight->GetDesc().radianceCubeMap;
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

    const EnvironmentLight *envLight = request.renderWorld->GetEnvironmentLight();
    SharedPtr<Texture> radianceCubeMap = envLight->GetDesc().radianceCubeMap;
    bool radiancePrepared = true;
    bool generateRadianceMipChain = false;

    // 준비된 radianceCubemap 이 없다면 새로 캡처한다.
    if (!radianceCubeMap) {
        static constexpr int32_t radianceCubemapSize = 256;

        radiancePrepared = CreateRadianceCubemap(radianceCubemapSize, true, radianceCubeMap);
        if (radiancePrepared) {
            // 환경광 색, 밝기와 회전은 셰이딩에서 적용하므로, sky 표시용 보정은 베이크에서 제외한다.
            radiancePrepared = RenderCapture::RenderEnvCubeToTexture(renderContext, request.renderWorld, 0, true, false, false, colorClear, BE1::Color4::black, BE1::Vec3::origin, BE1::CmToUnit(5.0f), BE1::MeterToUnit(100.0f), radianceCubeMap, true);
        }
        generateRadianceMipChain = radiancePrepared;
    }

    // Sky 캡처의 BeginFrame 에서 LUT 품질이 바뀔 수 있으므로 실제 캡처에 적용된 입력 버전을 기록한다.
    request.bakeInputRevision = envLight->GetBakeInputRevision();

    envLightRequests.RemoveIndex(requestIndex);

    if (!radiancePrepared) {
        ApplyEnvironmentLightBakeResult(request, false, nullptr, nullptr, nullptr);
        BE_WARNLOG("ProbeBakeSystem::Prepare: environment light radiance capture failed\n");
        return;
    }

    // probe bake 는 render work 로 등록한다.
    ProbeBakeJob::Desc bakeJobDesc;
    bakeJobDesc.radianceCubeMap = std::move(radianceCubeMap);
    bakeJobDesc.outputFlags = ProbeBakeJob::OutputFlag::All;

    const uint64_t bakeSerial = ++nextBakeSerial;
    UniquePtr<RenderWork> renderWork = MakeUnique<ProbeBakeRenderWork>(bakeSerial, std::move(bakeJobDesc), generateRadianceMipChain);

    activeEnvironmentLightRequest = request;
    activeBakeSerial = bakeSerial;

    renderSystem->EnqueueRenderWork(std::move(renderWork));
}

void ProbeBakeSystem::CompleteBake(uint64_t bakeSerial, bool succeeded, const SharedPtr<Texture> &diffuseCubeMap, const SharedPtr<Texture> &specularCubeMap, const SharedPtr<RHI::Buffer> &radianceSHCoefficients) {
    assert(BE1::Engine::IsInMainThread());

    // 취소되었거나 새로운 bake 가 시작되었다면 완료 결과를 무시한다.
    if (activeBakeSerial != bakeSerial) {
        return;
    }

    const EnvironmentLightBakeRequest request = activeEnvironmentLightRequest;
    activeEnvironmentLightRequest = {};
    activeBakeSerial = 0;

    ApplyEnvironmentLightBakeResult(request, succeeded, diffuseCubeMap, specularCubeMap, radianceSHCoefficients);
    if (!succeeded) {
        BE_WARNLOG("ProbeBakeSystem::CompleteBake: environment light cubemap regeneration failed\n");
    }
}

void ProbeBakeSystem::ApplyEnvironmentLightBakeResult(const EnvironmentLightBakeRequest &request, bool succeeded, const SharedPtr<Texture> &diffuseCubeMap, const SharedPtr<Texture> &specularCubeMap, const SharedPtr<RHI::Buffer> &radianceSHCoefficients) {
    RenderWorld *renderWorld = request.renderWorld;
    if (!renderWorld || !renderWorld->hasEnvironmentLight) {
        return;
    }

    renderWorld->envLight.ApplyBakeResult(request.bakeInputRevision, succeeded, diffuseCubeMap, specularCubeMap, radianceSHCoefficients);
}
