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
#include "DrawSurfSorter.h"
#include "Render/RenderFrame.h"
#include "Render/RenderInternal.h"

static constexpr uint32_t MinRadixSortDrawSurfs = 128;

DrawSurfSorter::DrawSurfSorter() {
#ifdef USE_RENDER_TASK
    sortGroupId = BE1::Engine::taskManager->CreateGroup();
#endif
}

DrawSurfSorter::~DrawSurfSorter() {
#ifdef USE_RENDER_TASK
    const bool destroyed = BE1::Engine::taskManager->DestroyGroup(sortGroupId);
    BE_ASSERT(destroyed);
#endif
}

template <uint32_t BitsPerPass, typename Counter>
static void RadixSortDrawSurfs(const DrawSurf2 **drawSurfs, uint32_t numDrawSurfs, const DrawSurf2 **tempDrawSurfs) {
    constexpr uint32_t NumBuckets = 1u << BitsPerPass;
    constexpr uint32_t BucketMask = NumBuckets - 1;
    constexpr uint32_t NumPasses = (64 + BitsPerPass - 1) / BitsPerPass;

    assert(numDrawSurfs > 0 && numDrawSurfs <= std::numeric_limits<Counter>::max());

    Counter buckets[NumPasses][NumBuckets] = {};
    for (uint32_t i = 0; i < numDrawSurfs; ++i) {
        const uint64_t key = drawSurfs[i]->sortKey;
        for (uint32_t pass = 0; pass < NumPasses; ++pass) {
            ++buckets[pass][(key >> (pass * BitsPerPass)) & BucketMask];
        }
    }

    const DrawSurf2 **src = drawSurfs;
    const DrawSurf2 **dst = tempDrawSurfs;
    for (uint32_t pass = 0; pass < NumPasses; ++pass) {
        const uint32_t shift = pass * BitsPerPass;
        Counter *offsets = buckets[pass];

        // 모든 키가 같은 버킷에 속하면 현재 순서를 그대로 유지한다.
        if (offsets[(src[0]->sortKey >> shift) & BucketMask] == numDrawSurfs) {
            continue;
        }

        uint32_t sum = 0;
        for (uint32_t i = 0; i < NumBuckets; ++i) {
            const uint32_t count = offsets[i];
            offsets[i] = static_cast<Counter>(sum);
            sum += count;
        }

        for (uint32_t i = 0; i < numDrawSurfs; ++i) {
            const DrawSurf2 *drawSurf = src[i];
            const uint32_t bucket = (drawSurf->sortKey >> shift) & BucketMask;
            dst[offsets[bucket]++] = drawSurf;
        }
        std::swap(src, dst);
    }

    // 실제 정렬 횟수가 홀수이면 최종 목록이 임시 버퍼에 남는다.
    if (src != drawSurfs) {
        memcpy(drawSurfs, src, numDrawSurfs * sizeof(drawSurfs[0]));
    }
}

static void SortDrawSurfPointers(const RenderPass *renderPass, const DrawSurf2 **tempDrawSurfs) {
    const uint32_t numDrawSurfs = renderPass->numDrawSurfs;
    const DrawSurf2 **drawSurfs = renderPass->drawSurfs;

    if (numDrawSurfs < MinRadixSortDrawSurfs) {
        std::sort(drawSurfs, drawSurfs + numDrawSurfs, [](const DrawSurf2 *lhs, const DrawSurf2 *rhs) {
            return lhs->sortKey < rhs->sortKey;
        });
    } else if (numDrawSurfs < 2048) {
        RadixSortDrawSurfs<8, uint32_t>(drawSurfs, numDrawSurfs, tempDrawSurfs);
    } else if (numDrawSurfs <= UINT16_MAX) {
        RadixSortDrawSurfs<12, uint16_t>(drawSurfs, numDrawSurfs, tempDrawSurfs);
    } else {
        RadixSortDrawSurfs<12, uint32_t>(drawSurfs, numDrawSurfs, tempDrawSurfs);
    }
}

static const DrawSurf2 **AllocSortBuffer(RenderFrame *frame, uint32_t numDrawSurfs) {
    if (numDrawSurfs < MinRadixSortDrawSurfs) {
        return nullptr;
    }
    return static_cast<const DrawSurf2 **>(frame->MemAlloc(numDrawSurfs * sizeof(const DrawSurf2 *)));
}

void DrawSurfSorter::SortSinglePass(RenderFrame *frame, const RenderPass *renderPass) {
    if (!renderPass || renderPass->numDrawSurfs <= 1) {
        return;
    }

    PROFILER_CPU_SCOPED_EVENT("DrawSurfSorter::SortSinglePass");

    const DrawSurf2 **tempDrawSurfs = AllocSortBuffer(frame, renderPass->numDrawSurfs);
    SortDrawSurfPointers(renderPass, tempDrawSurfs);
}

#ifdef USE_RENDER_TASK
void DrawSurfSorter::SortDrawSurfsTask(void *data) {
    PROFILER_CPU_SCOPED_EVENT("DrawSurfSorter::SortDrawSurfsTask");

    const SortTaskDesc *taskDesc = static_cast<const SortTaskDesc *>(data);

    for (const SortPassEntry *entry = taskDesc->firstPass; entry; entry = entry->next) {
        SortDrawSurfPointers(entry->pass, taskDesc->tempDrawSurfs);
    }
}

void DrawSurfSorter::SortPassesWithTask(RenderFrame *frame, SortPassEntry *sortPasses, uint32_t numPasses, uint32_t numTasks) {
    PROFILER_CPU_SCOPED_EVENT("DrawSurfSorter::SortPassesWithTask");

    // sortPasses 를 DrawSurf 개수가 많은 순으로 정렬한다.
    std::sort(sortPasses, sortPasses + numPasses, [](const SortPassEntry &a, const SortPassEntry &b) {
        return a.pass->numDrawSurfs > b.pass->numDrawSurfs;
    });

    SortTaskDesc *tasks = static_cast<SortTaskDesc *>(_alloca(numTasks * sizeof(SortTaskDesc)));

    // 먼저 DrawSurf 개수가 많은 Pass 순으로 SortTaskDesc 를 설정한다.
    for (uint32_t i = 0; i < numTasks; ++i) {
        SortTaskDesc &task = tasks[i];
        task.firstPass = task.lastPass = &sortPasses[i];
        task.numDrawSurfs = sortPasses[i].pass->numDrawSurfs;
        task.tempDrawSurfs = AllocSortBuffer(frame, sortPasses[i].pass->numDrawSurfs);
    }

    if (numPasses > numTasks) {
        // 남은 Pass 는 누적 DrawSurf 개수가 가장 적은 태스크에 배정한다.
        for (uint32_t i = numTasks; i < numPasses; ++i) {
            SortTaskDesc *minTask = std::min_element(tasks, tasks + numTasks, [](const SortTaskDesc &a, const SortTaskDesc &b) {
                return a.numDrawSurfs < b.numDrawSurfs;
            });
            minTask->lastPass->next = &sortPasses[i];
            minTask->lastPass = &sortPasses[i];
            minTask->numDrawSurfs += sortPasses[i].pass->numDrawSurfs;
        }

        // 배정을 마치고 가장 큰 작업은 메인 스레드에서 처리하기 위해서 DrawSurf 개수가 많은 순으로 다시 정렬한다.
        std::sort(tasks, tasks + numTasks, [](const SortTaskDesc &a, const SortTaskDesc &b) {
            return a.numDrawSurfs > b.numDrawSurfs;
        });
    }

    for (uint32_t i = 1; i < numTasks; ++i) {
        if (!BE1::Engine::taskManager->AddTask(SortDrawSurfsTask, &tasks[i], sortGroupId)) {
            SortDrawSurfsTask(&tasks[i]);
        }
    }

    SortDrawSurfsTask(&tasks[0]);

    BE1::Engine::taskManager->WaitFinish(sortGroupId);
}
#endif

void DrawSurfSorter::SortPasses(RenderFrame *frame, const RenderPass *const *passes, uint32_t numPasses) {
    PROFILER_CPU_SCOPED_EVENT("DrawSurfSorter::SortPasses");
    assert(numPasses <= FrameCamera::MaxRenderPasses);

    if (!passes || numPasses == 0) {
        return;
    }

#ifdef USE_RENDER_TASK
    SortPassEntry sortPasses[FrameCamera::MaxRenderPasses];
    uint32_t numSortPasses = 0;
    uint64_t numDrawSurfs = 0;

    // 정렬할 RenderPass 목록을 만들면서 전체 DrawSurf 개수를 센다.
    for (uint32_t i = 0; i < numPasses; ++i) {
        const RenderPass *pass = passes[i];
        if (pass && pass->numDrawSurfs > 1) {
            sortPasses[numSortPasses++] = { pass, nullptr };
            numDrawSurfs += pass->numDrawSurfs;
        }
    }

    // 메인 스레드가 처리할 작업을 포함해 전체 DrawSurf 개수로 태스크 수를 정한다.
    static constexpr uint32_t DrawSurfsPerTask = 2048;
    const uint32_t maxTasks = BE1::Min(frame->NumRenderTaskThreads(), numSortPasses);
    const uint32_t numTasks = static_cast<uint32_t>(std::min<uint64_t>(maxTasks, numDrawSurfs / DrawSurfsPerTask));

    if (numTasks > 1) {
        SortPassesWithTask(frame, sortPasses, numSortPasses, numTasks);
        return;
    }
#endif

    for (uint32_t i = 0; i < numPasses; ++i) {
        SortSinglePass(frame, passes[i]);
    }
}
