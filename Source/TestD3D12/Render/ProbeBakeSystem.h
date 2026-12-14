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

#include "ProbeBakeJob.h"

class RenderCamera;
class RenderContext;
class RenderWorld;
class ProbeBakeRenderWork;

/*
---------------------------------------------------------------------------------------------------

    Probe Bake System

    베이크 모드에 따라서 Full 은 한 번에 처리하고, TimeSliced 는 Capture, Base, 나머지 specular mip 을 프레임별로 처리한다.
    외부 radiance cubemap 은 캡처를 생략한다.
    RenderWorld 는 베이크가 끝날 때까지 기존 cubemap 과 원본 radiance SH 계수를 유지한다.

---------------------------------------------------------------------------------------------------
*/

class ProbeBakeSystem {
    friend class ProbeBakeRenderWork;

public:
    enum class BakeMode : uint8_t {
        Full,
        TimeSliced
    };

    void                            Init();
    void                            Shutdown();

    void                            ScheduleEnvironmentLightProbeBake(RenderWorld *renderWorld, BakeMode bakeMode);
    void                            CancelEnvironmentLightProbeBake(RenderWorld *renderWorld);

    void                            Prepare(RenderContext *renderContext, RenderWorld *mainWorld);
    void                            CapturePendingSky(RenderWorld *renderWorld);

private:
    enum class BakeStage : uint8_t {
        PendingCapture,
        Captured,
        BaseSubmitted,
        AwaitingCompletion
    };

    struct EnvironmentLightBakeRequest {
        RenderWorld *               renderWorld = nullptr;
        uint64_t                    bakeInputRevision = 0;
        BakeMode                    bakeMode = BakeMode::Full;
    };

    void                            EnqueueBakeSlice(ProbeBakeJob::Slice slice, bool generateRadianceMipChain);
    void                            CompleteBake(const ProbeBakeJob &job, bool succeeded);
    void                            ApplyEnvironmentLightBakeResult(const EnvironmentLightBakeRequest &request, const ProbeBakeJob *result);

    BE1::Array<EnvironmentLightBakeRequest> envLightRequests;
    EnvironmentLightBakeRequest     activeEnvironmentLightRequest;
    SharedPtr<ProbeBakeJob>         activeBakeJob;
    RenderCamera *                  skyCaptureCamera = nullptr;
    BakeStage                       bakeStage = BakeStage::AwaitingCompletion;
};
