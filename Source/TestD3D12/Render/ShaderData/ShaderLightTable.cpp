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
#include "ShaderLightTable.h"
#include "Shaders/ShaderInterop.h"
#include "Render/RenderFrame.h"
#include "Render/RenderInternal.h"
#include "Render/RenderUtils.h"

bool ShaderLightTable::Init(uint32_t initialPointLightCapacity, uint32_t initialSpotLightCapacity) {
    if (!EnsureBufferCapacity(initialPointLightCapacity, initialSpotLightCapacity)) {
        Shutdown();
        return false;
    }

    return true;
}

void ShaderLightTable::Shutdown() {
    DestroyBuffer(pointLightBuffer);
    DestroyBuffer(spotLightBuffer);
}

void ShaderLightTable::Clear() {
}

bool ShaderLightTable::EnsureBufferCapacity(uint32_t pointLightCount, uint32_t spotLightCount) {
    if (!EnsureBufferCapacity(pointLightBuffer, pointLightCount, sizeof(ShaderPointLight), "shaderPointLightTableBuffer")) {
        return false;
    }
    if (!EnsureBufferCapacity(spotLightBuffer, spotLightCount, sizeof(ShaderSpotLight), "shaderSpotLightTableBuffer")) {
        return false;
    }
    return true;
}

template<typename T>
static bool AllocShaderLightUploadBuffer(RHI::FrameThreadData *frameThreadData, uint32_t count, RHI::Buffer *&uploadBuffer, T *&shaderLights) {
    uploadBuffer = nullptr;
    shaderLights = nullptr;

    if (count == 0) {
        return true;
    }

    uploadBuffer = frameThreadData->AllocStructuredBuffer(sizeof(T), count, nullptr);
    if (!uploadBuffer) {
        return false;
    }

    shaderLights = reinterpret_cast<T *>(uploadBuffer->mappedPtr);
    return shaderLights != nullptr;
}

bool ShaderLightTable::Upload(RHI::FrameThreadData *frameThreadData, RHI::CommandList *commandList, const RenderFrame *frame, bool allowResize) {
    PROFILER_CPU_SCOPED_EVENT("ShaderLightTable::Upload");

    const uint32_t pointLightCount = frame->NumFramePointLights();
    const uint32_t spotLightCount = frame->NumFrameSpotLights();

    if (pointLightCount == 0 && spotLightCount == 0) {
        Clear();
        return true;
    }

    if (pointLightCount > pointLightBuffer.capacity || spotLightCount > spotLightBuffer.capacity) {
        assert(allowResize);
        if (!allowResize || !EnsureBufferCapacity(pointLightCount, spotLightCount)) {
            return false;
        }
    }

    RHI::Buffer *pointLightUploadBuffer;
    RHI::Buffer *spotLightUploadBuffer;

    ShaderPointLight *shaderPointLights;
    ShaderSpotLight *shaderSpotLights;

    if (!AllocShaderLightUploadBuffer(frameThreadData, pointLightCount, pointLightUploadBuffer, shaderPointLights) ||
        !AllocShaderLightUploadBuffer(frameThreadData, spotLightCount, spotLightUploadBuffer, shaderSpotLights)) {
        return false;
    }

    for (const FrameLight &frameLight : frame->GetFrameLights()) {
        switch (frameLight.type) {
        case RenderLight::Type::Point:
            assert(frameLight.typeIndex < pointLightCount);
            Build(frameLight, shaderPointLights[frameLight.typeIndex]);
            break;
        case RenderLight::Type::Spot:
            assert(frameLight.typeIndex < spotLightCount);
            Build(frameLight, shaderSpotLights[frameLight.typeIndex]);
            break;
        case RenderLight::Type::Directional:
            break;
        default:
            assert(0);
            break;
        }
    }

    UploadBuffer(commandList, pointLightBuffer, pointLightUploadBuffer, pointLightCount * sizeof(ShaderPointLight));
    UploadBuffer(commandList, spotLightBuffer, spotLightUploadBuffer, spotLightCount * sizeof(ShaderSpotLight));
    return true;
}

bool ShaderLightTable::EnsureBufferCapacity(TableBuffer &tableBuffer, uint32_t count, uint32_t elementSize, const char *name) {
    if (count <= tableBuffer.capacity) {
        return true;
    }

    uint32_t newCapacity = tableBuffer.capacity > 0 ? tableBuffer.capacity : 1;
    while (newCapacity < count) {
        newCapacity <<= 1;
    }

    DestroyBuffer(tableBuffer);

    const uint32_t bufferSize = newCapacity * elementSize;

    // GPU 디폴트 버퍼를 생성한다.
    tableBuffer.buffer = RHI::renderer->CreateBuffer(RHI::BufferUsage::Default, RHI::BufferFlag::ShaderResource, bufferSize, nullptr);
    if (!tableBuffer.buffer) {
        DestroyBuffer(tableBuffer);
        return false;
    }

    RHI::renderer->SetName(tableBuffer.buffer, name);

    tableBuffer.view = RHI::renderer->CreateView(tableBuffer.buffer, RHI::ViewType::SRV, RHI::Format::Unknown, elementSize, 0, bufferSize);
    if (!tableBuffer.view.IsValid()) {
        DestroyBuffer(tableBuffer);
        return false;
    }

    tableBuffer.capacity = newCapacity;
    tableBuffer.state = RHI::GPUResourceState::Undefined;
    tableBuffer.bindlessIndex = tableBuffer.buffer->GetBindlessIndex(RHI::ViewType::SRV, tableBuffer.view);
    return true;
}

void ShaderLightTable::UploadBuffer(RHI::CommandList *commandList, TableBuffer &tableBuffer, RHI::Buffer *uploadBuffer, uint32_t uploadSize) {
    if (uploadSize == 0) {
        return;
    }

    RHI::renderer->Barrier(commandList, RHI::Renderer::MakeBufferBarrier(tableBuffer.buffer, tableBuffer.state, RHI::GPUResourceState::CopyDst));
    RHI::renderer->CopyBuffer(commandList, tableBuffer.buffer, 0, uploadBuffer, 0, uploadSize);
    RHI::renderer->Barrier(commandList, RHI::Renderer::MakeBufferBarrier(tableBuffer.buffer, RHI::GPUResourceState::CopyDst, RHI::GPUResourceState::ShaderResource));

    tableBuffer.state = RHI::GPUResourceState::ShaderResource;
}

void ShaderLightTable::DestroyBuffer(TableBuffer &tableBuffer) {
    if (tableBuffer.buffer) {
        RHI::renderer->DestroyBuffer(tableBuffer.buffer);
        tableBuffer.buffer = nullptr;
    }

    tableBuffer.view = RHI::ViewID::InvalidID;
    tableBuffer.state = RHI::GPUResourceState::Undefined;
    tableBuffer.capacity = 0;
    tableBuffer.bindlessIndex = 0;
}

static uint32_t PackShaderLocalShadowIndexAndFlags(const FrameLight &frameLight) {
    assert(frameLight.localShadowIndex == ~0u || frameLight.localShadowIndex < ShaderLocalShadowIndexInvalid);
    return (frameLight.localShadowIndex & ShaderLocalShadowIndexMask) | (static_cast<uint32_t>(frameLight.flags) << ShaderLocalLightFlagsShift);
}

void ShaderLightTable::Build(const FrameLight &frameLight, ShaderPointLight &shaderLight) const {
    BE1::simdProcessor->Memcpy(&shaderLight.worldToProjectionU, &frameLight.viewProjScaleBiasMatrix[0], sizeof(shaderLight.worldToProjectionU) * 2);

    const float invRadius = 1.0f / frameLight.range;
    shaderLight.origin = float3(frameLight.origin);
    shaderLight.invRadiusSquared = invRadius * invRadius;
    shaderLight.intensityRGB = float3(frameLight.intensityRGB);
    shaderLight.shadowIndexAndFlags = PackShaderLocalShadowIndexAndFlags(frameLight);
    shaderLight.fogScatteringIntensity = frameLight.fogScatteringIntensity;
}

void ShaderLightTable::Build(const FrameLight &frameLight, ShaderSpotLight &shaderLight) const {
    // 방사형 거리 감쇠와 원형 콘의 각도 감쇠를 각각 전달한다.
    const float invRadius = 1.0f / frameLight.range;
    shaderLight.origin = float3(frameLight.origin);
    shaderLight.invRadiusSquared = invRadius * invRadius;
    const BE1::Vec3 &direction = frameLight.axis[EngineAxis::Forward];
    shaderLight.direction = float3(direction);
    shaderLight.cosOuterCone = frameLight.spotCosCone.y;
    shaderLight.intensityRGB = float3(frameLight.intensityRGB);
    shaderLight.invCosConeDifference = frameLight.spotInvCosConeDifference;
    shaderLight.shadowIndexAndFlags = PackShaderLocalShadowIndexAndFlags(frameLight);
    shaderLight.fogScatteringIntensity = frameLight.fogScatteringIntensity;
}
