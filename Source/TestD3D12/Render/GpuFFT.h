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

class ShaderPipeline;
class ShaderTemplate;
class ShaderPipelineBootstrap;

/*
---------------------------------------------------------------------------------------------------

    GPU FFT

    * Complex FFT:
      - N-point complex spectrum 은 N 개의 float2 로 저장한다.

    * Real FFT spectrum as packed complex:
      - 1D/2D 모두 실수 신호 한 행을 N/2 개의 float2 로 읽고 쓴다. 각 원소는 (x[2n], x[2n+1]) 이다.
      - N-point real FFT 결과 X[0..N-1] 는 켤레 대칭이므로 N/2 개의 float2 만 저장한다.
      - packedX[0].x = X[0]   (DC)
      - packedX[0].y = X[N/2] (Nyquist)
      - packedX[1..N/2-1] = X[1..N/2-1]

    * Dual-real FFT spectrum as packed complex:
      - 두 real 입력 a, b 를 z = a + bi 로 하나의 complex FFT 로 처리하여 Z[0..N-1] 를 만든 뒤,
        packed real spectrum 두 벌로 분리한다. (분리하지 않는다면 그냥 Complex FFT 를 사용하면 된다)
      - 한 FFT block 은 N 개의 float2 를 사용한다.
      - packed[0..N/2-1] = A spectrum
      - packed[N/2..N-1] = B spectrum
      - A[0].x = A_DC, A[0].y = A_Nyquist, A[1..N/2-1]
      - B[0].x = B_DC, B[0].y = B_Nyquist, B[1..N/2-1]

    * 1D FFT
      - 1D 함수는 fftBlockCount 개의 독립적인 FFT/IFFT 를 수행한다.

    * 2D FFT:
      - inputBuffer 와 outputBuffer 는 크기가 같은 별개의 버퍼여야 하며, 둘 다 float2 SRV/UAV 가 필요하다.
      - 첫 번째 축을 변환한 뒤 transpose 결과로 inputBuffer 를 덮어쓴다. 최종 결과는 outputBuffer 에 남는다.
      - FFT/IFFT 와 spectrum 곱셈에는 항상 원본의 가로 W, 세로 H 순서로 크기를 전달한다.
      - FFT 는 한 번 전치해 spectrum 을 출력하고, IFFT 는 전치된 spectrum 을 입력으로 받아 원래 방향으로 복원한다.
      - 전치된 spectrum 의 한 행은 길이 H 이다. plane 당 Complex/Dual-real 은 W 행, Real 은 W/2 행의 float2 를 사용한다.
      - 2D 함수는 planeCount 개의 독립적인 2D FFT/IFFT 를 수행한다.
      - plane 은 planeCount 개만큼 버퍼에 연속 배치되며, transpose 도 plane 별로 독립적으로 수행한다.

---------------------------------------------------------------------------------------------------
*/

class GpuFFT {
public:
    enum class FFTSize : uint8_t {
        FFT256,
        FFT512,
        FFT1024,
        FFT2048,
        Count
    };

    void                        Init();
    void                        Shutdown();

    void                        TrackBootstrapPipelines(ShaderPipelineBootstrap &bootstrap) const;

    static bool                 GetGpuFFTSize(uint32_t fftSizeValue, GpuFFT::FFTSize &fftSizeEnum);
    static uint32_t             GetGpuFFTSizeValue(GpuFFT::FFTSize fftSizeEnum);

                                // fftSize-point complex buffers -> fftSize-point complex buffers (256/512/1024/2048)
    bool                        DispatchFFTComplex1D(RHI::CommandList *commandList, RHI::Buffer *inputBuffer, RHI::Buffer *outputBuffer, FFTSize fftSize, uint32_t fftBlockCount);

                                // inverse fftSize-point complex buffers -> fftSize-point complex buffers (256/512/1024/2048)
    bool                        DispatchIFFTComplex1D(RHI::CommandList *commandList, RHI::Buffer *inputBuffer, RHI::Buffer *outputBuffer, FFTSize fftSize, uint32_t fftBlockCount);

                                // W x H complex planes -> transposed H x W complex planes (256/512/1024/2048 per axis)
    bool                        DispatchFFTComplex2D(RHI::CommandList *commandList, RHI::Buffer *inputBuffer, RHI::Buffer *outputBuffer, FFTSize fftSizeX, FFTSize fftSizeY, uint32_t planeCount);
    bool                        DispatchFFTComplex2D(RHI::CommandList *commandList, RHI::Buffer *inputBuffer, RHI::Buffer *outputBuffer, FFTSize fftSize, uint32_t planeCount);

                                // transposed H x W complex planes -> W x H complex planes (256/512/1024/2048 per axis)
    bool                        DispatchIFFTComplex2D(RHI::CommandList *commandList, RHI::Buffer *inputBuffer, RHI::Buffer *outputBuffer, FFTSize fftSizeX, FFTSize fftSizeY, uint32_t planeCount);
    bool                        DispatchIFFTComplex2D(RHI::CommandList *commandList, RHI::Buffer *inputBuffer, RHI::Buffer *outputBuffer, FFTSize fftSize, uint32_t planeCount);

                                // fftSize-point real buffers -> fftSize/2-point packed complex buffers (512/1024/2048)
    bool                        DispatchFFTReal1D(RHI::CommandList *commandList, RHI::Buffer *inputBuffer, RHI::Buffer *outputBuffer, FFTSize fftSize, uint32_t fftBlockCount);

                                // inverse fftSize/2-point packed complex buffers -> fftSize-point real buffers (512/1024/2048)
    bool                        DispatchIFFTReal1D(RHI::CommandList *commandList, RHI::Buffer *inputBuffer, RHI::Buffer *outputBuffer, FFTSize fftSize, uint32_t fftBlockCount);

                                // W x H real planes -> transposed H x W/2 packed complex planes (W: 512/1024/2048, H: 256/512/1024/2048)
    bool                        DispatchFFTReal2D(RHI::CommandList *commandList, RHI::Buffer *inputBuffer, RHI::Buffer *outputBuffer, FFTSize fftSizeX, FFTSize fftSizeY, uint32_t planeCount);
    bool                        DispatchFFTReal2D(RHI::CommandList *commandList, RHI::Buffer *inputBuffer, RHI::Buffer *outputBuffer, FFTSize fftSize, uint32_t planeCount);

                                // transposed H x W/2 packed complex planes -> W x H real planes (W: 512/1024/2048, H: 256/512/1024/2048)
    bool                        DispatchIFFTReal2D(RHI::CommandList *commandList, RHI::Buffer *inputBuffer, RHI::Buffer *outputBuffer, FFTSize fftSizeX, FFTSize fftSizeY, uint32_t planeCount);
    bool                        DispatchIFFTReal2D(RHI::CommandList *commandList, RHI::Buffer *inputBuffer, RHI::Buffer *outputBuffer, FFTSize fftSize, uint32_t planeCount);

                                // fftSize-point dual-real buffers -> fftSize-point packed complex buffers (256/512/1024/2048)
    bool                        DispatchFFTDualReal1D(RHI::CommandList *commandList, RHI::Buffer *inputBuffer, RHI::Buffer *outputBuffer, FFTSize fftSize, uint32_t fftBlockCount);

                                // inverse fftSize-point packed complex buffers -> fftSize-point dual-real buffers (256/512/1024/2048)
    bool                        DispatchIFFTDualReal1D(RHI::CommandList *commandList, RHI::Buffer *inputBuffer, RHI::Buffer *outputBuffer, FFTSize fftSize, uint32_t fftBlockCount);

                                // W x H dual-real planes -> transposed H x W packed complex planes (256/512/1024/2048 per axis)
    bool                        DispatchFFTDualReal2D(RHI::CommandList *commandList, RHI::Buffer *inputBuffer, RHI::Buffer *outputBuffer, FFTSize fftSizeX, FFTSize fftSizeY, uint32_t planeCount);
    bool                        DispatchFFTDualReal2D(RHI::CommandList *commandList, RHI::Buffer *inputBuffer, RHI::Buffer *outputBuffer, FFTSize fftSize, uint32_t planeCount);

                                // transposed H x W packed complex planes -> W x H dual-real planes (256/512/1024/2048 per axis)
    bool                        DispatchIFFTDualReal2D(RHI::CommandList *commandList, RHI::Buffer *inputBuffer, RHI::Buffer *outputBuffer, FFTSize fftSizeX, FFTSize fftSizeY, uint32_t planeCount);
    bool                        DispatchIFFTDualReal2D(RHI::CommandList *commandList, RHI::Buffer *inputBuffer, RHI::Buffer *outputBuffer, FFTSize fftSize, uint32_t planeCount);

                                // transposed H x W complex spectra -> transposed H x W complex spectra
    bool                        DispatchMultiplyComplexSpectrum2D(RHI::CommandList *commandList, RHI::Buffer *lhsSpectrumBuffer, RHI::Buffer *rhsSpectrumBuffer, RHI::Buffer *outputSpectrumBuffer, uint32_t fftWidth, uint32_t fftHeight, uint32_t planeCount, float scale);
    bool                        DispatchMultiplyComplexSpectrum2D(RHI::CommandList *commandList, RHI::Buffer *lhsSpectrumBuffer, RHI::Buffer *rhsSpectrumBuffer, RHI::Buffer *outputSpectrumBuffer, uint32_t fftSize, uint32_t planeCount, float scale);

                                // transposed H x W/2 packed real spectra -> transposed H x W/2 packed real spectra
    bool                        DispatchMultiplyPackedRealSpectrum2D(RHI::CommandList *commandList, RHI::Buffer *lhsSpectrumBuffer, RHI::Buffer *rhsSpectrumBuffer, RHI::Buffer *outputSpectrumBuffer, uint32_t fftWidth, uint32_t fftHeight, uint32_t planeCount, float scale);
    bool                        DispatchMultiplyPackedRealSpectrum2D(RHI::CommandList *commandList, RHI::Buffer *lhsSpectrumBuffer, RHI::Buffer *rhsSpectrumBuffer, RHI::Buffer *outputSpectrumBuffer, uint32_t fftSize, uint32_t planeCount, float scale);

                                // transposed H x W packed dual-real spectra -> transposed H x W packed dual-real spectra
    bool                        DispatchMultiplyPackedDualRealSpectrum2D(RHI::CommandList *commandList, RHI::Buffer *lhsSpectrumBuffer, RHI::Buffer *rhsSpectrumBuffer, RHI::Buffer *outputSpectrumBuffer, uint32_t fftWidth, uint32_t fftHeight, uint32_t planeCount, float scale);
    bool                        DispatchMultiplyPackedDualRealSpectrum2D(RHI::CommandList *commandList, RHI::Buffer *lhsSpectrumBuffer, RHI::Buffer *rhsSpectrumBuffer, RHI::Buffer *outputSpectrumBuffer, uint32_t fftSize, uint32_t planeCount, float scale);

private:
    RHI::Buffer *               CreateRealFFTTwiddleBuffer(uint32_t fftSize);

                                // complex to complex shader templates
    SharedPtr<ShaderTemplate>   fftComplex256ShaderTemplate;
    SharedPtr<ShaderTemplate>   fftComplex512ShaderTemplate;
    SharedPtr<ShaderTemplate>   fftComplex1024ShaderTemplate;
    SharedPtr<ShaderTemplate>   fftComplex2048ShaderTemplate;

                                // inverse complex to complex shader templates
    SharedPtr<ShaderTemplate>   ifftComplex256ShaderTemplate;
    SharedPtr<ShaderTemplate>   ifftComplex512ShaderTemplate;
    SharedPtr<ShaderTemplate>   ifftComplex1024ShaderTemplate;
    SharedPtr<ShaderTemplate>   ifftComplex2048ShaderTemplate;

                                // real to packed complex shader templates
    SharedPtr<ShaderTemplate>   fftReal512ShaderTemplate;
    SharedPtr<ShaderTemplate>   fftReal1024ShaderTemplate;
    SharedPtr<ShaderTemplate>   fftReal2048ShaderTemplate;

                                // packed complex to real shader templates
    SharedPtr<ShaderTemplate>   ifftReal512ShaderTemplate;
    SharedPtr<ShaderTemplate>   ifftReal1024ShaderTemplate;
    SharedPtr<ShaderTemplate>   ifftReal2048ShaderTemplate;

                                // dual real to 2 packed complex shader templates
    SharedPtr<ShaderTemplate>   fftDualReal256ShaderTemplate;
    SharedPtr<ShaderTemplate>   fftDualReal512ShaderTemplate;
    SharedPtr<ShaderTemplate>   fftDualReal1024ShaderTemplate;
    SharedPtr<ShaderTemplate>   fftDualReal2048ShaderTemplate;

                                // 2 packed complex to dual real shader templates
    SharedPtr<ShaderTemplate>   ifftDualReal256ShaderTemplate;
    SharedPtr<ShaderTemplate>   ifftDualReal512ShaderTemplate;
    SharedPtr<ShaderTemplate>   ifftDualReal1024ShaderTemplate;
    SharedPtr<ShaderTemplate>   ifftDualReal2048ShaderTemplate;

                                // packed spectrum shader templates
    SharedPtr<ShaderTemplate>   multiplyComplexSpectrum2DShaderTemplate;
    SharedPtr<ShaderTemplate>   multiplyPackedRealSpectrum2DShaderTemplate;
    SharedPtr<ShaderTemplate>   multiplyPackedDualRealSpectrum2DShaderTemplate;

                                // transpose complex shader template
    SharedPtr<ShaderTemplate>   transposeComplexShaderTemplate;

                                // complex to complex (fused)
    SharedPtr<ShaderPipeline>   fftComplex256Pipeline;
    SharedPtr<ShaderPipeline>   fftComplex512Pipeline;
    SharedPtr<ShaderPipeline>   fftComplex1024Pipeline;
    SharedPtr<ShaderPipeline>   fftComplex2048Pipeline;

                                // inverse complex to complex (fused)
    SharedPtr<ShaderPipeline>   ifftComplex256Pipeline;
    SharedPtr<ShaderPipeline>   ifftComplex512Pipeline;
    SharedPtr<ShaderPipeline>   ifftComplex1024Pipeline;
    SharedPtr<ShaderPipeline>   ifftComplex2048Pipeline;

                                // real to packed complex (fused)
    SharedPtr<ShaderPipeline>   fftReal512Pipeline;
    SharedPtr<ShaderPipeline>   fftReal1024Pipeline;
    SharedPtr<ShaderPipeline>   fftReal2048Pipeline;

                                // packed complex to real (fused)
    SharedPtr<ShaderPipeline>   ifftReal512Pipeline;
    SharedPtr<ShaderPipeline>   ifftReal1024Pipeline;
    SharedPtr<ShaderPipeline>   ifftReal2048Pipeline;

                                // dual real to 2 packed complex (fused)
    SharedPtr<ShaderPipeline>   fftDualReal256Pipeline;
    SharedPtr<ShaderPipeline>   fftDualReal512Pipeline;
    SharedPtr<ShaderPipeline>   fftDualReal1024Pipeline;
    SharedPtr<ShaderPipeline>   fftDualReal2048Pipeline;

                                // 2 packed complex to dual real (fused)
    SharedPtr<ShaderPipeline>   ifftDualReal256Pipeline;
    SharedPtr<ShaderPipeline>   ifftDualReal512Pipeline;
    SharedPtr<ShaderPipeline>   ifftDualReal1024Pipeline;
    SharedPtr<ShaderPipeline>   ifftDualReal2048Pipeline;

                                // packed spectrum ops
    SharedPtr<ShaderPipeline>   multiplyComplexSpectrum2DPipeline;
    SharedPtr<ShaderPipeline>   multiplyPackedRealSpectrum2DPipeline;
    SharedPtr<ShaderPipeline>   multiplyPackedDualRealSpectrum2DPipeline;

                                // transpose complex
    SharedPtr<ShaderPipeline>   transposeComplexPipeline;

                                // twiddle buffer for real FFT/IFFT
    RHI::Buffer *               fftRealTwiddle512Buffer = nullptr;
    RHI::Buffer *               fftRealTwiddle1024Buffer = nullptr;
    RHI::Buffer *               fftRealTwiddle2048Buffer = nullptr;
};

BE_INLINE bool GpuFFT::DispatchFFTComplex2D(RHI::CommandList *commandList, RHI::Buffer *inputBuffer, RHI::Buffer *outputBuffer, FFTSize fftSize, uint32_t planeCount) {
    return DispatchFFTComplex2D(commandList, inputBuffer, outputBuffer, fftSize, fftSize, planeCount);
}

BE_INLINE bool GpuFFT::DispatchIFFTComplex2D(RHI::CommandList *commandList, RHI::Buffer *inputBuffer, RHI::Buffer *outputBuffer, FFTSize fftSize, uint32_t planeCount) {
    return DispatchIFFTComplex2D(commandList, inputBuffer, outputBuffer, fftSize, fftSize, planeCount);
}

BE_INLINE bool GpuFFT::DispatchFFTReal2D(RHI::CommandList *commandList, RHI::Buffer *inputBuffer, RHI::Buffer *outputBuffer, FFTSize fftSize, uint32_t planeCount) {
    return DispatchFFTReal2D(commandList, inputBuffer, outputBuffer, fftSize, fftSize, planeCount);
}

BE_INLINE bool GpuFFT::DispatchIFFTReal2D(RHI::CommandList *commandList, RHI::Buffer *inputBuffer, RHI::Buffer *outputBuffer, FFTSize fftSize, uint32_t planeCount) {
    return DispatchIFFTReal2D(commandList, inputBuffer, outputBuffer, fftSize, fftSize, planeCount);
}

BE_INLINE bool GpuFFT::DispatchFFTDualReal2D(RHI::CommandList *commandList, RHI::Buffer *inputBuffer, RHI::Buffer *outputBuffer, FFTSize fftSize, uint32_t planeCount) {
    return DispatchFFTDualReal2D(commandList, inputBuffer, outputBuffer, fftSize, fftSize, planeCount);
}

BE_INLINE bool GpuFFT::DispatchIFFTDualReal2D(RHI::CommandList *commandList, RHI::Buffer *inputBuffer, RHI::Buffer *outputBuffer, FFTSize fftSize, uint32_t planeCount) {
    return DispatchIFFTDualReal2D(commandList, inputBuffer, outputBuffer, fftSize, fftSize, planeCount);
}

BE_INLINE bool GpuFFT::DispatchMultiplyComplexSpectrum2D(RHI::CommandList *commandList, RHI::Buffer *lhsSpectrumBuffer, RHI::Buffer *rhsSpectrumBuffer, RHI::Buffer *outputSpectrumBuffer, uint32_t fftSize, uint32_t planeCount, float scale) {
    return DispatchMultiplyComplexSpectrum2D(commandList, lhsSpectrumBuffer, rhsSpectrumBuffer, outputSpectrumBuffer, fftSize, fftSize, planeCount, scale);
}

BE_INLINE bool GpuFFT::DispatchMultiplyPackedRealSpectrum2D(RHI::CommandList *commandList, RHI::Buffer *lhsSpectrumBuffer, RHI::Buffer *rhsSpectrumBuffer, RHI::Buffer *outputSpectrumBuffer, uint32_t fftSize, uint32_t planeCount, float scale) {
    return DispatchMultiplyPackedRealSpectrum2D(commandList, lhsSpectrumBuffer, rhsSpectrumBuffer, outputSpectrumBuffer, fftSize, fftSize, planeCount, scale);
}

BE_INLINE bool GpuFFT::DispatchMultiplyPackedDualRealSpectrum2D(RHI::CommandList *commandList, RHI::Buffer *lhsSpectrumBuffer, RHI::Buffer *rhsSpectrumBuffer, RHI::Buffer *outputSpectrumBuffer, uint32_t fftSize, uint32_t planeCount, float scale) {
    return DispatchMultiplyPackedDualRealSpectrum2D(commandList, lhsSpectrumBuffer, rhsSpectrumBuffer, outputSpectrumBuffer, fftSize, fftSize, planeCount, scale);
}
