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
#include "Render/GpuFFT.h"

class Texture;
class ShaderPipeline;
class ShaderTemplate;
class ShaderPipelineBootstrap;

/*
---------------------------------------------------------------------------------------------------

    Convolution Bloom Kernel Generator

---------------------------------------------------------------------------------------------------
*/

class ConvolutionBloomKernelGenerator {
public:
    static constexpr uint32_t       KernelSize = 2048;

    void                            Init();
    void                            Shutdown();

    void                            TrackBootstrapPipelines(ShaderPipelineBootstrap &bootstrap) const;

    void                            SetApertureTexture(const SharedPtr<Texture> &texture);
    const SharedPtr<Texture> &      GetApertureTexture() const { return apertureSourceTexture; }

    void                            SetApertureScale(float scale);
    float                           GetApertureScale() const { return apertureScale; }

    void                            SetDiffractionExponent(float exponent);
    float                           GetDiffractionExponent() const { return diffractionExponent; }

    void                            SetDispersionAmount(float amount);
    float                           GetDispersionAmount() const { return dispersionAmount; }

    void                            SetKernelContrast(float contrast);
    float                           GetKernelContrast() const { return kernelContrast; }

    bool                            GenerateKernel(RHI::CommandList *commandList);
    bool                            ReadKernelImage(BE1::Image &outImage) const;

    bool                            EnsureResources();
    void                            DestroyResources();
    bool                            HasResources() const;

    bool                            IsKernelDirty() const { return diffractionDirty || dispersionDirty; }
    void                            MarkKernelClean() { diffractionDirty = false; dispersionDirty = false; }

    uint32_t                        GetKernelSize() const { return KernelSize; }
                                    // FFT 의 transpose 단계에서 원본 aperture 데이터를 덮어쓴다.
    RHI::Buffer *                   GetApertureSpatialBuffer() const { return apertureSpatialBuffer; }
    RHI::Buffer *                   GetApertureSpectrumBuffer() const { return apertureSpectrumBuffer; }
    RHI::Buffer *                   GetApertureEnergyBuffer0() const { return apertureEnergyBuffer0; }
    RHI::Buffer *                   GetApertureEnergyBuffer1() const { return apertureEnergyBuffer1; }
    RHI::Texture *                  GetDiffractionPSFTexture() const { return diffractionPSFTexture; }
    RHI::Texture *                  GetKernelTexture() const { return kernelTexture; }

private:
    bool                            DispatchAperturePrepare(RHI::CommandList *commandList);
    bool                            DispatchReduceApertureEnergy(RHI::CommandList *commandList, RHI::Buffer **outEnergyBuffer);
    bool                            DispatchReduceApertureEnergyPass(RHI::CommandList *commandList, RHI::Buffer *inputBuffer, RHI::Buffer *outputBuffer, uint32_t inputElementCount, bool inputIsPartialEnergy, RHI::GPUResourceState inputState);
    bool                            DispatchResolveDiffractionPSF(RHI::CommandList *commandList, RHI::Buffer *apertureEnergyBuffer);
    bool                            DispatchApplyDispersion(RHI::CommandList *commandList);

    SharedPtr<Texture>              apertureSourceTexture;
    bool                            diffractionDirty = true;
    bool                            dispersionDirty = true;
    float                           apertureScale = 0.2f;
    float                           diffractionExponent = 2.0f;
    float                           dispersionAmount = 1.0f;
    float                           kernelContrast = 0.0f;
    GpuFFT::FFTSize                 fftSizeEnum = GpuFFT::FFTSize::Count;

    RHI::Buffer *                   apertureSpatialBuffer = nullptr;
    RHI::Buffer *                   apertureSpectrumBuffer = nullptr;
    RHI::Buffer *                   apertureEnergyBuffer0 = nullptr;
    RHI::Buffer *                   apertureEnergyBuffer1 = nullptr;
    RHI::Texture *                  diffractionPSFTexture = nullptr;
    RHI::Texture *                  kernelTexture = nullptr;

    SharedPtr<ShaderTemplate>       aperturePrepareShaderTemplate;
    SharedPtr<ShaderTemplate>       reduceApertureEnergyShaderTemplate;
    SharedPtr<ShaderTemplate>       resolveDiffractionPSFShaderTemplate;
    SharedPtr<ShaderTemplate>       applyDispersionShaderTemplate;

    SharedPtr<ShaderPipeline>       aperturePreparePipeline;
    SharedPtr<ShaderPipeline>       reduceApertureEnergyPipeline;
    SharedPtr<ShaderPipeline>       resolveDiffractionPSFPipeline;
    SharedPtr<ShaderPipeline>       applyDispersionPipeline;
};
