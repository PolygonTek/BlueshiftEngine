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
#include "IBLBaker.h"
#include "ShaderPipeline/ShaderPipelineBootstrap.h"
#include "RenderSystem.h"
#include "Image/Image.h"
#include "ShaderPipeline/ShaderPipeline.h"
#include "ShaderPipeline/ShaderPipelineCache.h"
#include "ShaderPipeline/ShaderTemplateManager.h"
#include "Shaders/ShaderInterop.h"

void IBLBaker::Init() {
    const char *baseDir = "Source/TestD3D12/Shaders";
    const RHI::ShaderModel shaderModel = RHI::Renderer::MinimumShaderModel();
    constexpr bool asyncBuild = true;

    genDiffuseIrradianceShaderTemplate = shaderTemplateManager.CreateComputeShaderTemplate("_genDiffuseIrradianceShader", shaderModel, "PBR/GenDiffuseIrradiance.hlsl", baseDir);
    genLDSumPhongSpecularShaderTemplate = shaderTemplateManager.CreateComputeShaderTemplate("_genLDSumPhongSpecularShader", shaderModel, "PBR/GenLDSumPhongSpecular.hlsl", baseDir);
    genLDSumGGXShaderTemplate = shaderTemplateManager.CreateComputeShaderTemplate("_genLDSumGGXShader", shaderModel, "PBR/GenLDSumGGX.hlsl", baseDir);
    genLDSumGGXWaveShaderTemplate = shaderTemplateManager.CreateComputeShaderTemplate("_genLDSumGGXWaveShader", shaderModel, "PBR/GenLDSumGGX.hlsl", baseDir, "CSMainWave");
    genDFGSumGGXShaderTemplate = shaderTemplateManager.CreateComputeShaderTemplate("_genDFGSumGGXShader", shaderModel, "PBR/GenDFGSumGGX.hlsl", baseDir);

    genDiffuseIrradiancePipeline = shaderPipelineCache.GetComputePipeline(genDiffuseIrradianceShaderTemplate, {}, asyncBuild);
    genLDSumPhongSpecularPipeline = shaderPipelineCache.GetComputePipeline(genLDSumPhongSpecularShaderTemplate, {}, asyncBuild);
    genLDSumGGXPipeline = shaderPipelineCache.GetComputePipeline(genLDSumGGXShaderTemplate, {}, asyncBuild);
    genLDSumGGXWavePipeline = shaderPipelineCache.GetComputePipeline(genLDSumGGXWaveShaderTemplate, {}, asyncBuild);
    genDFGSumGGXPipeline = shaderPipelineCache.GetComputePipeline(genDFGSumGGXShaderTemplate, {}, asyncBuild);
}

void IBLBaker::Shutdown() {
    genDiffuseIrradiancePipeline.reset();
    genLDSumPhongSpecularPipeline.reset();
    genLDSumGGXPipeline.reset();
    genLDSumGGXWavePipeline.reset();
    genDFGSumGGXPipeline.reset();

    genDiffuseIrradianceShaderTemplate.reset();
    genLDSumPhongSpecularShaderTemplate.reset();
    genLDSumGGXShaderTemplate.reset();
    genLDSumGGXWaveShaderTemplate.reset();
    genDFGSumGGXShaderTemplate.reset();
}

void IBLBaker::TrackBootstrapPipelines(ShaderPipelineBootstrap &bootstrap) const {
    static constexpr char groupName[] = "IBLBaker";

    bootstrap.TrackPipeline(groupName, genDiffuseIrradiancePipeline);
    bootstrap.TrackPipeline(groupName, genLDSumPhongSpecularPipeline);
    bootstrap.TrackPipeline(groupName, genLDSumGGXPipeline);
    bootstrap.TrackPipeline(groupName, genLDSumGGXWavePipeline);
    bootstrap.TrackPipeline(groupName, genDFGSumGGXPipeline);
}

static bool GetOutputMipViewInfo(RHI::Texture *texture, RHI::ViewID outputUAV, uint32_t mipLevel, uint32_t requiredSliceCount, RHI::TextureViewInfo &outViewInfo) {
    if (!texture || texture->GetStatus() != RHI::GPUResourceStatus::Ready || !outputUAV.IsValid()) {
        return false;
    }

    if (!texture->GetViewInfo(RHI::ViewType::UAV, outputUAV, outViewInfo)) {
        return false;
    }

    if (outViewInfo.viewType != RHI::ViewType::UAV ||
        outViewInfo.firstMipLevel != mipLevel || outViewInfo.mipCount != 1 ||
        outViewInfo.firstSlice != 0 || outViewInfo.sliceCount != requiredSliceCount ||
        outViewInfo.width == 0 || outViewInfo.height == 0) {
        return false;
    }
    return true;
}

bool IBLBaker::GenerateDiffuseIrradiance(RHI::CommandList *commandList, const RHI::Texture *radianceCubeMap, RHI::Texture *outputCubeMap, RHI::ViewID outputUAV) {
    PROFILER_CPU_SCOPED_EVENT("IBLBaker::GenerateDiffuseIrradiance");

    if (!radianceCubeMap || !outputCubeMap || radianceCubeMap == outputCubeMap ||
        radianceCubeMap->GetStatus() != RHI::GPUResourceStatus::Ready || outputCubeMap->GetStatus() != RHI::GPUResourceStatus::Ready ||
        radianceCubeMap->type != RHI::TextureType::TextureCube || outputCubeMap->type != RHI::TextureType::TextureCube ||
        radianceCubeMap->GetArraySize() != 6 || outputCubeMap->GetArraySize() != 6 ||
        radianceCubeMap->GetWidth() == 0 || outputCubeMap->GetWidth() == 0 ||
        outputCubeMap->GetSampleCount() != 1) {
        return false;
    }

    RHI::TextureViewInfo outputViewInfo;
    if (!GetOutputMipViewInfo(outputCubeMap, outputUAV, 0, 6, outputViewInfo) ||
        outputViewInfo.width != outputCubeMap->GetWidth() || outputViewInfo.height != outputCubeMap->GetHeight()) {
        return false;
    }

    RHI::PipelineState *pso = ShaderPipeline::GetReadyPSO(genDiffuseIrradiancePipeline);
    if (!pso) {
        return false;
    }

    // Mip UAV 가 참조하는 6개 face(array slice) 만 개별적으로 transition 한다.
    RHI::GPUBarrier startBarriers[1 + 6];
    startBarriers[0] = RHI::Renderer::MakeTextureBarrier(radianceCubeMap, RHI::GPUResourceState::ShaderResource, RHI::GPUResourceState::ShaderResourceCompute);
    for (uint32_t faceIndex = 0; faceIndex < 6; faceIndex++) {
        startBarriers[1 + faceIndex] = RHI::Renderer::MakeTextureBarrier(outputCubeMap, RHI::GPUResourceState::ShaderResource, RHI::GPUResourceState::UnorderedAccess, faceIndex, 0);
    }
    RHI::renderer->Barrier(commandList, startBarriers, COUNT_OF(startBarriers));

    RHI::renderer->SetPSO(commandList, pso);
    RHI::renderer->SetTexture(commandList, 0, false, radianceCubeMap);
    RHI::renderer->SetTexture(commandList, 0, true, outputCubeMap, outputUAV);

    const uint32_t threadGroupCountX = BE1::DivCeil(outputViewInfo.width, IBLIntegrationBlockSizeX);
    const uint32_t threadGroupCountY = BE1::DivCeil(outputViewInfo.height, IBLIntegrationBlockSizeY);
    RHI::renderer->Dispatch(commandList, threadGroupCountX, threadGroupCountY, 6);

    RHI::GPUBarrier endBarriers[1 + 6];
    endBarriers[0] = RHI::Renderer::MakeTextureBarrier(radianceCubeMap, RHI::GPUResourceState::ShaderResourceCompute, RHI::GPUResourceState::ShaderResource);
    for (uint32_t faceIndex = 0; faceIndex < 6; faceIndex++) {
        endBarriers[1 + faceIndex] = RHI::Renderer::MakeTextureBarrier(outputCubeMap, RHI::GPUResourceState::UnorderedAccess, RHI::GPUResourceState::ShaderResource, faceIndex, 0);
    }
    RHI::renderer->Barrier(commandList, endBarriers, COUNT_OF(endBarriers));
    return true;
}

bool IBLBaker::GenerateDiffuseIrradianceSH(RHI::CommandList *commandList, const RHI::Texture *radianceCubeMap, RHI::Texture *outputCubeMap, RHI::ViewID outputUAV) {
    PROFILER_CPU_SCOPED_EVENT("IBLBaker::GenerateDiffuseIrradianceSH");

    if (!radianceCubeMap || !outputCubeMap || radianceCubeMap == outputCubeMap ||
        radianceCubeMap->GetStatus() != RHI::GPUResourceStatus::Ready || outputCubeMap->GetStatus() != RHI::GPUResourceStatus::Ready ||
        radianceCubeMap->type != RHI::TextureType::TextureCube || outputCubeMap->type != RHI::TextureType::TextureCube ||
        radianceCubeMap->GetArraySize() != 6 || outputCubeMap->GetArraySize() != 6 ||
        radianceCubeMap->GetWidth() == 0 || outputCubeMap->GetWidth() == 0 ||
        outputCubeMap->GetSampleCount() != 1) {
        return false;
    }

    RHI::TextureViewInfo outputViewInfo;
    if (!GetOutputMipViewInfo(outputCubeMap, outputUAV, 0, 6, outputViewInfo) ||
        outputViewInfo.width != outputCubeMap->GetWidth() || outputViewInfo.height != outputCubeMap->GetHeight()) {
        return false;
    }

    RHI::GPUBarrier filterBarriers[1 + 6];
    filterBarriers[0] = RHI::Renderer::MakeTextureBarrier(radianceCubeMap, RHI::GPUResourceState::ShaderResource, RHI::GPUResourceState::ShaderResourceCompute);
    for (uint32_t faceIndex = 0; faceIndex < 6; faceIndex++) {
        filterBarriers[1 + faceIndex] = RHI::Renderer::MakeTextureBarrier(outputCubeMap, RHI::GPUResourceState::ShaderResource, RHI::GPUResourceState::UnorderedAccess, faceIndex, 0);
    }
    RHI::renderer->Barrier(commandList, filterBarriers, COUNT_OF(filterBarriers));

    // radiance cubemap 을 3-band SH 로 투영하고 Lambert convolution 하여 diffuse irradiance cubemap 으로 재구성한다.
    // clamped cosine / PI 커널의 투영 ZH 계수에 sqrt(4 PI / (2l + 1)) 를 곱한 band 별 SH convolution factor.
    // xyz 는 각각 l = 0, 1, 2 에 대응하며 값은 1, 2/3, 1/4 이다.
    const BE1::Vec3 lambertBandFactors(1.0f, 2.0f / 3.0f, 1.0f / 4.0f);
    const bool filtered = renderSystem->GetGpuSphericalHarmonics().FilterCubemapSH3(commandList, radianceCubeMap, outputCubeMap, outputUAV, lambertBandFactors);

    RHI::GPUBarrier endBarriers[1 + 6];
    endBarriers[0] = RHI::Renderer::MakeTextureBarrier(radianceCubeMap, RHI::GPUResourceState::ShaderResourceCompute, RHI::GPUResourceState::ShaderResource);
    for (uint32_t faceIndex = 0; faceIndex < 6; faceIndex++) {
        endBarriers[1 + faceIndex] = RHI::Renderer::MakeTextureBarrier(outputCubeMap, RHI::GPUResourceState::UnorderedAccess, RHI::GPUResourceState::ShaderResource, faceIndex, 0);
    }
    RHI::renderer->Barrier(commandList, endBarriers, COUNT_OF(endBarriers));

    return filtered;
}

bool IBLBaker::GenerateDiffuseIrradianceFromSH(RHI::CommandList *commandList, const RHI::Buffer *inputCoefficients, RHI::Texture *outputCubeMap, RHI::ViewID inputSRV, RHI::ViewID outputUAV) {
    PROFILER_CPU_SCOPED_EVENT("IBLBaker::GenerateDiffuseIrradianceFromSH");

    if (!inputCoefficients || !outputCubeMap || outputCubeMap->type != RHI::TextureType::TextureCube ||
        outputCubeMap->GetArraySize() != 6 || outputCubeMap->GetSampleCount() != 1) {
        return false;
    }

    RHI::TextureViewInfo outputViewInfo;
    if (!GetOutputMipViewInfo(outputCubeMap, outputUAV, 0, 6, outputViewInfo) ||
        outputViewInfo.width != outputCubeMap->GetWidth() || outputViewInfo.height != outputCubeMap->GetHeight()) {
        return false;
    }

    RHI::GPUBarrier startBarriers[6];
    for (uint32_t faceIndex = 0; faceIndex < 6; faceIndex++) {
        startBarriers[faceIndex] = RHI::Renderer::MakeTextureBarrier(outputCubeMap, RHI::GPUResourceState::ShaderResource, RHI::GPUResourceState::UnorderedAccess, faceIndex, 0);
    }
    RHI::renderer->Barrier(commandList, startBarriers, COUNT_OF(startBarriers));

    // 원본 계수는 유지하고 재구성할 때만 clamped cosine / PI 커널의 band factor 를 적용한다.
    const BE1::Vec3 lambertBandFactors(1.0f, 2.0f / 3.0f, 1.0f / 4.0f);
    const bool reconstructed = renderSystem->GetGpuSphericalHarmonics().ReconstructCubemapSH3(commandList, inputCoefficients, inputSRV, outputCubeMap, outputUAV, lambertBandFactors);

    RHI::GPUBarrier endBarriers[6];
    for (uint32_t faceIndex = 0; faceIndex < 6; faceIndex++) {
        endBarriers[faceIndex] = RHI::Renderer::MakeTextureBarrier(outputCubeMap, RHI::GPUResourceState::UnorderedAccess, RHI::GPUResourceState::ShaderResource, faceIndex, 0);
    }
    RHI::renderer->Barrier(commandList, endBarriers, COUNT_OF(endBarriers));
    return reconstructed;
}

bool IBLBaker::GenerateLDSumPhongSpecular(RHI::CommandList *commandList, const RHI::Texture *radianceCubeMap, int32_t maxSpecularPower, RHI::Texture *outputCubeMap, const RHI::ViewID *outputMipUAVs) {
    if (!outputCubeMap || !outputMipUAVs || maxSpecularPower <= 0) {
        return false;
    }

    const uint32_t mipLevelCount = outputCubeMap->GetMipLevelCount();
    for (uint32_t mipLevel = 0; mipLevel < mipLevelCount; mipLevel++) {
        if (!GenerateLDSumPhongSpecularMip(commandList, radianceCubeMap, maxSpecularPower, outputCubeMap, outputMipUAVs[mipLevel], mipLevel)) {
            return false;
        }
    }
    return true;
}

bool IBLBaker::GenerateLDSumPhongSpecularMip(RHI::CommandList *commandList, const RHI::Texture *radianceCubeMap, int32_t maxSpecularPower, RHI::Texture *outputCubeMap, RHI::ViewID outputMipUAV, uint32_t mipLevel) {
    PROFILER_CPU_SCOPED_EVENT("IBLBaker::GenerateLDSumPhongSpecularMip");

    if (!radianceCubeMap || !outputCubeMap || radianceCubeMap == outputCubeMap || maxSpecularPower <= 0 ||
        radianceCubeMap->GetStatus() != RHI::GPUResourceStatus::Ready || outputCubeMap->GetStatus() != RHI::GPUResourceStatus::Ready ||
        radianceCubeMap->type != RHI::TextureType::TextureCube || outputCubeMap->type != RHI::TextureType::TextureCube ||
        radianceCubeMap->GetArraySize() != 6 || outputCubeMap->GetArraySize() != 6 ||
        radianceCubeMap->GetWidth() == 0 || outputCubeMap->GetWidth() == 0 ||
        outputCubeMap->GetSampleCount() != 1 || mipLevel >= outputCubeMap->GetMipLevelCount()) {
        return false;
    }

    RHI::TextureViewInfo outputViewInfo;
    if (!GetOutputMipViewInfo(outputCubeMap, outputMipUAV, mipLevel, 6, outputViewInfo)) {
        return false;
    }

    const uint32_t expectedMipSize = BE1::Max(outputCubeMap->GetWidth() >> mipLevel, 1u);
    if (outputViewInfo.width != expectedMipSize || outputViewInfo.height != expectedMipSize) {
        return false;
    }

    RHI::PipelineState *pso = ShaderPipeline::GetReadyPSO(genLDSumPhongSpecularPipeline);
    if (!pso) {
        return false;
    }

    const uint32_t mipLevelCount = outputCubeMap->GetMipLevelCount();
    const float maxPower = static_cast<float>(maxSpecularPower);

    // 레거시와 동일하게 매 mip 마다 일정 비율로 power 를 낮춘다.
    const float powerDropOnMip = BE1::Math::Pow(maxPower, -1.0f / static_cast<float>(mipLevelCount));

    GenLDSumPhongSpecularParams params = {};
    params.specularPower = maxPower * BE1::Math::Pow(powerDropOnMip, static_cast<float>(mipLevel));

    // Mip UAV 가 참조하는 6개 face(array slice) 만 개별적으로 transition 한다.
    RHI::GPUBarrier startBarriers[1 + 6];
    startBarriers[0] = RHI::Renderer::MakeTextureBarrier(radianceCubeMap, RHI::GPUResourceState::ShaderResource, RHI::GPUResourceState::ShaderResourceCompute);
    for (uint32_t faceIndex = 0; faceIndex < 6; faceIndex++) {
        startBarriers[1 + faceIndex] = RHI::Renderer::MakeTextureBarrier(outputCubeMap, RHI::GPUResourceState::ShaderResource, RHI::GPUResourceState::UnorderedAccess, faceIndex, mipLevel);
    }
    RHI::renderer->Barrier(commandList, startBarriers, COUNT_OF(startBarriers));

    RHI::renderer->SetPSO(commandList, pso);
    RHI::renderer->SetTexture(commandList, 0, false, radianceCubeMap);
    RHI::renderer->SetTexture(commandList, 0, true, outputCubeMap, outputMipUAV);
    RHI::renderer->SetConstants(commandList, 0, &params, sizeof(params), 0);

    const uint32_t threadGroupCountX = BE1::DivCeil(outputViewInfo.width, IBLIntegrationBlockSizeX);
    const uint32_t threadGroupCountY = BE1::DivCeil(outputViewInfo.height, IBLIntegrationBlockSizeY);
    RHI::renderer->Dispatch(commandList, threadGroupCountX, threadGroupCountY, 6);

    RHI::GPUBarrier endBarriers[1 + 6];
    endBarriers[0] = RHI::Renderer::MakeTextureBarrier(radianceCubeMap, RHI::GPUResourceState::ShaderResourceCompute, RHI::GPUResourceState::ShaderResource);
    for (uint32_t faceIndex = 0; faceIndex < 6; faceIndex++) {
        endBarriers[1 + faceIndex] = RHI::Renderer::MakeTextureBarrier(outputCubeMap, RHI::GPUResourceState::UnorderedAccess, RHI::GPUResourceState::ShaderResource, faceIndex, mipLevel);
    }
    RHI::renderer->Barrier(commandList, endBarriers, COUNT_OF(endBarriers));
    return true;
}

bool IBLBaker::GenerateLDSumGGX(RHI::CommandList *commandList, const RHI::Texture *radianceCubeMap, RHI::Texture *outputCubeMap, const RHI::ViewID *outputMipUAVs) {
    if (!outputCubeMap || !outputMipUAVs) {
        return false;
    }

    const uint32_t mipLevelCount = outputCubeMap->GetMipLevelCount();
    for (uint32_t mipLevel = 0; mipLevel < mipLevelCount; mipLevel++) {
        if (!GenerateLDSumGGXMip(commandList, radianceCubeMap, outputCubeMap, outputMipUAVs[mipLevel], mipLevel)) {
            return false;
        }
    }
    return true;
}

bool IBLBaker::GenerateLDSumGGXMip(RHI::CommandList *commandList, const RHI::Texture *radianceCubeMap, RHI::Texture *outputCubeMap, RHI::ViewID outputMipUAV, uint32_t mipLevel) {
    PROFILER_CPU_SCOPED_EVENT("IBLBaker::GenerateLDSumGGXMip");

    if (!radianceCubeMap || !outputCubeMap || radianceCubeMap == outputCubeMap ||
        radianceCubeMap->GetStatus() != RHI::GPUResourceStatus::Ready || outputCubeMap->GetStatus() != RHI::GPUResourceStatus::Ready ||
        radianceCubeMap->type != RHI::TextureType::TextureCube || outputCubeMap->type != RHI::TextureType::TextureCube ||
        radianceCubeMap->GetArraySize() != 6 || outputCubeMap->GetArraySize() != 6 ||
        radianceCubeMap->GetWidth() == 0 || outputCubeMap->GetWidth() == 0 ||
        outputCubeMap->GetSampleCount() != 1 || mipLevel >= outputCubeMap->GetMipLevelCount()) {
        return false;
    }

    // GGX 적분 시 sample solid angle 에 따라 source LOD 를 선택하므로 전체 mip chain 이 필요하다.
    const int32_t fullMipLevelCount = BE1::Image::MaxMipLevels(radianceCubeMap->GetWidth(), radianceCubeMap->GetHeight(), 1);
    if (radianceCubeMap->GetMipLevelCount() < fullMipLevelCount) {
        return false;
    }

    RHI::TextureViewInfo outputViewInfo;
    if (!GetOutputMipViewInfo(outputCubeMap, outputMipUAV, mipLevel, 6, outputViewInfo)) {
        return false;
    }

    const uint32_t expectedMipSize = BE1::Max(outputCubeMap->GetWidth() >> mipLevel, 1u);
    if (outputViewInfo.width != expectedMipSize || outputViewInfo.height != expectedMipSize) {
        return false;
    }

    return DispatchGenerateLDMip(commandList, radianceCubeMap, outputCubeMap, outputMipUAV, outputViewInfo, mipLevel);
}

bool IBLBaker::GenerateDFGSumGGX(RHI::CommandList *commandList, RHI::Texture *outputTexture, RHI::ViewID outputUAV) {
    PROFILER_CPU_SCOPED_EVENT("IBLBaker::GenerateDFGSumGGX");

    if (!outputTexture || outputTexture->type != RHI::TextureType::Texture2D || outputTexture->GetSampleCount() != 1) {
        return false;
    }

    RHI::TextureViewInfo outputViewInfo;
    if (!GetOutputMipViewInfo(outputTexture, outputUAV, 0, 1, outputViewInfo) || outputViewInfo.format != RHI::Format::R16G16_FLOAT) {
        return false;
    }

    RHI::PipelineState *pso = ShaderPipeline::GetReadyPSO(genDFGSumGGXPipeline);
    if (!pso) {
        return false;
    }

    RHI::renderer->Barrier(commandList, RHI::Renderer::MakeTextureBarrier(outputTexture, RHI::GPUResourceState::ShaderResource, RHI::GPUResourceState::UnorderedAccess, 0, 0));

    RHI::renderer->SetPSO(commandList, pso);
    RHI::renderer->SetTexture(commandList, 0, true, outputTexture, outputUAV);

    const uint32_t threadGroupCountX = BE1::DivCeil(outputViewInfo.width, IBLIntegrationBlockSizeX);
    const uint32_t threadGroupCountY = BE1::DivCeil(outputViewInfo.height, IBLIntegrationBlockSizeY);
    RHI::renderer->Dispatch(commandList, threadGroupCountX, threadGroupCountY, 1);

    RHI::renderer->Barrier(commandList, RHI::Renderer::MakeTextureBarrier(outputTexture, RHI::GPUResourceState::UnorderedAccess, RHI::GPUResourceState::ShaderResource, 0, 0));
    return true;
}

bool IBLBaker::GenerateDFGSumGGXToImage(RHI::FrameThreadData *frameThreadData, int32_t size, BE1::Image &outImage) {
    PROFILER_CPU_SCOPED_EVENT("IBLBaker::GenerateDFGSumGGXToImage");

    outImage.Clear();

    if (size <= 0) {
        return false;
    }

    static constexpr BE1::Image::Format DFGImageFormat = BE1::Image::Format::R16G16_FLOAT;

    // CreateTexture 에 필요한 metadata 만 준비하고 CPU pixel memory 는 할당하지 않는다.
    SharedPtr<BE1::Image> textureImage = MakeShared<BE1::Image>();
    textureImage->Init2DFromMemory(size, size, 1, DFGImageFormat, BE1::Image::GammaSpace::Linear, nullptr);

    RHI::Texture *texture = RHI::renderer->CreateTexture(RHI::TextureType::Texture2D, RHI::TextureFlag::ShaderResource | RHI::TextureFlag::UnorderedAccess, textureImage, RHI::TextureMipInitMode::FromImage, {}, 1, RHI::GPUResourceState::ShaderResource);
    if (!texture) {
        return false;
    }
    RHI::renderer->SetName(texture, "IBLBaker::DFGSumGGXTexture");

    // 이 함수가 생성한 command list 만 닫고 제출하므로 호출자의 recording scope 에 영향을 주지 않는다.
    RHI::CommandList *commandList = frameThreadData->BeginCommandList(RHI::CommandQueueType::Graphics);
    const bool generated = GenerateDFGSumGGX(commandList, texture);
    commandList->CloseAndExecute();
    if (!generated) {
        RHI::renderer->DestroyTexture(texture);
        return false;
    }

    BE1::Image image;
    image.Create2D(size, size, 1, DFGImageFormat, BE1::Image::GammaSpace::Linear, nullptr);
    if (!RHI::renderer->GetTextureImage2D(texture, 0, DFGImageFormat, image.GetPixels())) {
        RHI::renderer->DestroyTexture(texture);
        return false;
    }

    // 성공한 GetTextureImage2D 는 graphics queue 완료를 기다리므로 immediate destroy 가 안전하다.
    RHI::renderer->DestroyTexture(texture, true);
    outImage = std::move(image);
    return true;
}

bool IBLBaker::GenerateDFGSumGGXToFile(RHI::FrameThreadData *frameThreadData, int32_t size, const char *filename) {
    if (!filename || !filename[0]) {
        return false;
    }

    BE1::Image image;
    if (!GenerateDFGSumGGXToImage(frameThreadData, size, image)) {
        return false;
    }

    BE1::Str outputPath = filename;
    outputPath.SetFileExtension(".dds");
    if (!image.WriteDDS(outputPath.c_str())) {
        BE_WARNLOG("IBLBaker::GenerateDFGSumGGXToFile: failed to write \"%s\"\n", outputPath.c_str());
        return false;
    }

    BE_LOG("Generated GGX integration LUT to \"%s\"\n", outputPath.c_str());
    return true;
}

bool IBLBaker::DispatchGenerateLDMip(RHI::CommandList *commandList, const RHI::Texture *radianceCubeMap, RHI::Texture *outputCubeMap, RHI::ViewID outputMipUAV, const RHI::TextureViewInfo &outputViewInfo, uint32_t mipLevel) {
    static constexpr uint32_t sampleCounts[] = { 1, 128, 128, 256, 512, 1024 };

    // 단일 샘플인 mip 0 을 제외하고 32x32 이하에서는 한 thread group 이 한 texel 의 샘플을 Wave 로 나눠서 적분한다.
    const bool useWaveReduction = mipLevel > 0 && outputViewInfo.width <= 32;

    RHI::PipelineState *pso = ShaderPipeline::GetReadyPSO(useWaveReduction ? genLDSumGGXWavePipeline : genLDSumGGXPipeline);
    if (!pso) {
        return false;
    }

    const uint32_t mipLevelCount = outputCubeMap->GetMipLevelCount();
    GenLDSumGGXParams params = {};
    params.radianceCubeMapSize = radianceCubeMap->GetWidth();
    params.roughness = mipLevelCount > 1 ? static_cast<float>(mipLevel) / static_cast<float>(mipLevelCount - 1) : 0.0f;
    params.minRadianceMipLevel = BE1::Max(BE1::Math::Log2(static_cast<float>(params.radianceCubeMapSize) / static_cast<float>(outputViewInfo.width)), 0.0f);
    params.sampleCount = sampleCounts[BE1::Min(mipLevel, static_cast<uint32_t>(COUNT_OF(sampleCounts) - 1))];

    // Mip UAV 가 참조하는 6개 face (array slice) 만 개별적으로 transition 한다.
    RHI::GPUBarrier startBarriers[1 + 6];
    startBarriers[0] = RHI::Renderer::MakeTextureBarrier(radianceCubeMap, RHI::GPUResourceState::ShaderResource, RHI::GPUResourceState::ShaderResourceCompute);
    for (uint32_t faceIndex = 0; faceIndex < 6; faceIndex++) {
        startBarriers[1 + faceIndex] = RHI::Renderer::MakeTextureBarrier(outputCubeMap, RHI::GPUResourceState::ShaderResource, RHI::GPUResourceState::UnorderedAccess, faceIndex, mipLevel);
    }
    RHI::renderer->Barrier(commandList, startBarriers, COUNT_OF(startBarriers));

    RHI::renderer->SetPSO(commandList, pso);
    RHI::renderer->SetTexture(commandList, 0, false, radianceCubeMap);
    RHI::renderer->SetTexture(commandList, 0, true, outputCubeMap, outputMipUAV);
    RHI::renderer->SetConstants(commandList, 0, &params, sizeof(params), 0);

    if (useWaveReduction) {
        RHI::renderer->Dispatch(commandList, outputViewInfo.width, outputViewInfo.height, 6);
    } else {
        const uint32_t threadGroupCountX = BE1::DivCeil(outputViewInfo.width, IBLIntegrationBlockSizeX);
        const uint32_t threadGroupCountY = BE1::DivCeil(outputViewInfo.height, IBLIntegrationBlockSizeY);
        RHI::renderer->Dispatch(commandList, threadGroupCountX, threadGroupCountY, 6);
    }

    RHI::GPUBarrier endBarriers[1 + 6];
    endBarriers[0] = RHI::Renderer::MakeTextureBarrier(radianceCubeMap, RHI::GPUResourceState::ShaderResourceCompute, RHI::GPUResourceState::ShaderResource);
    for (uint32_t faceIndex = 0; faceIndex < 6; faceIndex++) {
        endBarriers[1 + faceIndex] = RHI::Renderer::MakeTextureBarrier(outputCubeMap, RHI::GPUResourceState::UnorderedAccess, RHI::GPUResourceState::ShaderResource, faceIndex, mipLevel);
    }
    RHI::renderer->Barrier(commandList, endBarriers, COUNT_OF(endBarriers));
    return true;
}
