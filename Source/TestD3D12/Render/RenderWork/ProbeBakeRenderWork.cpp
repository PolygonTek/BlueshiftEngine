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
#include "ProbeBakeRenderWork.h"
#include "Render/ProbeBakeSystem.h"
#include "Render/RenderSystem.h"
#include "Render/Texture/Texture.h"

ProbeBakeRenderWork::ProbeBakeRenderWork(const SharedPtr<ProbeBakeJob> &bakeJob, ProbeBakeJob::Slice slice, bool generateRadianceMipChain)
    : bakeJob(bakeJob), slice(slice), generateRadianceMipChain(generateRadianceMipChain) {
}

bool ProbeBakeRenderWork::IsReadyToAttach() const {
    if (bakeJob->IsCancelled()) {
        // 취소된 작업은 리소스가 준비되기를 기다리지 않고 큐에서 소진한다.
        return true;
    }

    const SharedPtr<Texture> &radianceCubeMap = bakeJob->GetRadianceCubeMap();
    return radianceCubeMap && radianceCubeMap->IsReadyForRendering();
}

bool ProbeBakeRenderWork::RecordCommands(RHI::FrameThreadData *frameThreadData, RHI::CommandList *commandList) {
    assert(!renderSystem->IsUsingRenderThread() || RenderSystem::IsInRenderThread());

    if (bakeJob->IsCancelled()) {
        return false;
    }

    if (generateRadianceMipChain) {
        RHI::Texture *radianceRHITexture = bakeJob->GetRadianceCubeMap()->GetReadyRHITexture();
        assert(radianceRHITexture);

        const uint32_t mipLevelCount = radianceRHITexture->GetMipLevelCount();
        RHI::ViewID *mipSRVs = static_cast<RHI::ViewID *>(_alloca(sizeof(RHI::ViewID) * mipLevelCount));
        RHI::ViewID *mipUAVs = static_cast<RHI::ViewID *>(_alloca(sizeof(RHI::ViewID) * mipLevelCount));

        for (uint32_t mipLevel = 0; mipLevel < mipLevelCount; ++mipLevel) {
            mipSRVs[mipLevel] = RHI::renderer->CreateView(radianceRHITexture, RHI::ViewType::SRV, RHI::Format::Auto, 0, radianceRHITexture->GetArraySize(), mipLevel, 1);
            mipUAVs[mipLevel] = RHI::renderer->CreateView(radianceRHITexture, RHI::ViewType::UAV, RHI::Format::Auto, 0, radianceRHITexture->GetArraySize(), mipLevel, 1);

            if (!mipSRVs[mipLevel].IsValid() || !mipUAVs[mipLevel].IsValid()) {
                BE_WARNLOG("ProbeBakeRenderWork::RecordCommands: failed to create radiance cubemap mip views\n");
                bakeJob->Cancel();
                return false;
            }
        }

        // 캡처 경로는 mip 0 만 채우므로 probe 필터링 전에 입력 mip chain 을 생성한다.
        RHI::renderer->GenerateMipChain(commandList, radianceRHITexture, mipSRVs, mipUAVs, false);
    }

    if (!bakeJob->Execute(commandList, slice)) {
        bakeJob->Cancel();
        return false;
    }
    return true;
}

void ProbeBakeRenderWork::OnCompleted(bool commandListSubmitted) {
    // Base 완료 시점에는 렌더 스레드가 나머지 specular mip 을 기록 중일 수 있다.
    if (!commandListSubmitted) {
        bakeJob->Cancel();
    } else if (slice == ProbeBakeJob::Slice::Base) {
        return;
    }
    renderSystem->GetProbeBakeSystem().CompleteBake(*bakeJob, commandListSubmitted);
}
