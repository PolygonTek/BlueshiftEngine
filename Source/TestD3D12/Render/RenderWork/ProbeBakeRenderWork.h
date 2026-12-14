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

#include "Render/ProbeBakeJob.h"
#include "RenderWork.h"

/*
---------------------------------------------------------------------------------------------------

    Probe Bake Render Work

    Probe 베이크의 한 단계 (ProbeBakeJob::Slice) 에 필요한 GPU 명령을 기록하고 완료 결과를 처리한다.

---------------------------------------------------------------------------------------------------
*/

class ProbeBakeRenderWork : public RenderWork {
public:
    ProbeBakeRenderWork(const SharedPtr<ProbeBakeJob> &bakeJob, ProbeBakeJob::Slice slice, bool generateRadianceMipChain);

    virtual const char *            GetDebugName() const override { return "ProbeBakeRenderWork"; }
    virtual bool                    IsReadyToAttach() const override;
    virtual bool                    RecordCommands(RHI::FrameThreadData *frameThreadData, RHI::CommandList *commandList) override;
    virtual void                    OnCompleted(bool commandListSubmitted) override;

private:
    SharedPtr<ProbeBakeJob>         bakeJob;
    ProbeBakeJob::Slice             slice;
    bool                            generateRadianceMipChain = false;
};
