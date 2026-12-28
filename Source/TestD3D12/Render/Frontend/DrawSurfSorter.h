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

#include <cstdint>

class RenderFrame;
struct RenderPass;
struct DrawSurf2;

class DrawSurfSorter {
public:
    DrawSurfSorter();
    ~DrawSurfSorter();
    DrawSurfSorter(const DrawSurfSorter &) = delete;
    DrawSurfSorter &operator=(const DrawSurfSorter &) = delete;

    static void                     SortSinglePass(RenderFrame *frame, const RenderPass *renderPass);

                                    // 서로 독립적인 RenderPass 들의 DrawSurf 를 정렬한다.
    void                            SortPasses(RenderFrame *frame, const RenderPass *const *passes, uint32_t numPasses);

private:
#ifdef USE_RENDER_TASK
    struct SortPassEntry {
        const RenderPass *          pass;
        SortPassEntry *             next;
    };

    struct SortTaskDesc {
        SortPassEntry *             firstPass;
        SortPassEntry *             lastPass;
        uint64_t                    numDrawSurfs;
        const DrawSurf2 **          tempDrawSurfs;
    };

    static void                     SortDrawSurfsTask(void *data);
    void                            SortPassesWithTask(RenderFrame *frame, SortPassEntry *sortPasses, uint32_t numPasses, uint32_t numTasks);

    int32_t                         sortGroupId;
#endif
};
