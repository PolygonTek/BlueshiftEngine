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

class RenderFrame;
struct FrameCamera;

/*
---------------------------------------------------------------------------------------------------

    Shader Aerial Perspective Ray Marching Params Table

    - 레이마칭 방식으로 AP 직접 적분을 사용하는 카메라에 필요한 셰이더 파라미터를 기록한다.
    - RenderFrame::MaxFrameCameras 개수만큼 업로드 버퍼에 미리 할당하고, 필요한 카메라에 대해서만 기록한다.

---------------------------------------------------------------------------------------------------
*/

class ShaderAPRayMarchingParamsTable {
public:
    void                            Shutdown();

    void                            Clear() { requested = false; }

    void                            Request() { requested = true; }
    uint32_t                        Prepare();

    uint32_t                        Upload(const RenderFrame &frame, const FrameCamera &frameCamera);

private:
    RHI::Buffer *                   buffer = nullptr;
    uint32_t                        bindlessIndex = 0;
    bool                            requested = false;
};
