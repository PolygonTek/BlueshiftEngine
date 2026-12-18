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
#include "ShaderAPRayMarchingParamsTable.h"
#include "Render/Atmosphere/AtmosphereAerialPerspective.h"
#include "Render/RenderFrame.h"
#include "Render/RenderInternal.h"

void ShaderAPRayMarchingParamsTable::Shutdown() {
    if (buffer) {
        RHI::renderer->DestroyBuffer(buffer);
        buffer = nullptr;
    }

    bindlessIndex = 0;
    requested = false;
}

uint32_t ShaderAPRayMarchingParamsTable::Prepare() {
    if (!requested) {
        return 0;
    }

    if (buffer) {
        return bindlessIndex;
    }

    // 프레임 펜스를 기다린 뒤 재사용하는 작은 업로드 버퍼 하나를 모든 카메라가 공유한다.
    constexpr uint32_t size = RenderFrame::MaxFrameCameras * sizeof(AerialPerspectiveRayMarchingParams);
    buffer = RHI::renderer->CreateBuffer(RHI::BufferUsage::Upload, RHI::BufferFlag::ShaderResource, size, nullptr);
    if (!buffer || !buffer->mappedPtr) {
        Shutdown();
        return 0;
    }

    const RHI::ViewID srvID = RHI::renderer->CreateView(buffer, RHI::ViewType::SRV, RHI::Format::Unknown, 0, 0, size);
    bindlessIndex = srvID.IsValid() ? buffer->GetBindlessIndex(RHI::ViewType::SRV, srvID) : 0;
    if (bindlessIndex == 0) {
        Shutdown();
        return 0;
    }

    RHI::renderer->SetName(buffer, "AerialPerspectiveRayMarchingParamsTable");
    return bindlessIndex;
}

uint32_t ShaderAPRayMarchingParamsTable::Upload(const RenderFrame &frame, const FrameCamera &frameCamera) {
    if (!requested || !buffer || frameCamera.index >= frame.NumFrameCameras()) {
        return AerialPerspectiveInvalidOffset;
    }

    // 업로드 메모리에서 계수를 다시 읽지 않도록 로컬에서 완성한 뒤 한 번에 기록한다.
    AerialPerspectiveRayMarchingParams params;
    if (!BuildAerialPerspectiveRayMarchingParams(frameCamera.atmosphereSky, frame.GetRenderFrameSettings().aerialPerspectiveRayMarchingSettings, params)) {
        return AerialPerspectiveInvalidOffset;
    }

    const uint32_t offset = frameCamera.index * sizeof(params);
    BE1::simdProcessor->Memcpy(static_cast<byte *>(buffer->mappedPtr) + offset, &params, sizeof(params));
    return offset;
}
