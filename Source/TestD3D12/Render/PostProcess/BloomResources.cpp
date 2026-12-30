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
#include "BloomResources.h"
#include "Render/RenderCvars.h"
#include "Render/RenderFrame.h"
#include "Render/RenderFrameSettings.h"
#include "Render/RenderInternal.h"
#include "Render/Texture/TextureManager.h"

BloomResources::~BloomResources() {
    Destroy();
}

void BloomResources::Ensure(uint32_t renderWidth, uint32_t renderHeight, const RenderFrameSettings &renderFrameSettings) {
    const RenderBloomMode mode = renderFrameSettings.bloomMode;
    if (renderWidth == 0 || renderHeight == 0 || (mode != RenderBloomMode::Pyramid && mode != RenderBloomMode::Convolution)) {
        Destroy();
        return;
    }

    if (this->renderWidth != renderWidth || this->renderHeight != renderHeight) {
        // 화면이 리사이즈돼도 양 축의 FFT 크기가 같으면 버퍼는 재사용한다.
        if (mode == RenderBloomMode::Pyramid) {
            DestroyPyramidBloomTextures();
        }
        fftBloomMappingDirty = true;
        this->renderWidth = renderWidth;
        this->renderHeight = renderHeight;
    }

    if (mode == RenderBloomMode::Pyramid) {
        EnsurePyramidResources(renderFrameSettings.pyramidBloomMipMaxLevelCount);
    } else {
        EnsureConvolutionResources(renderFrameSettings);
    }
}

void BloomResources::PrepareFrame(RenderFrame &frame, FrameBloom &outBloom) {
    Texture *dirtMaskTexture = frame.RetainTexture(bloomDirtMaskTexture);
    outBloom.bloomDirtMaskTexture = dirtMaskTexture ? dirtMaskTexture->GetRHITexture() : nullptr;

    const RenderBloomMode mode = frame.GetRenderFrameSettings().bloomMode;
    if (mode == RenderBloomMode::Pyramid) {
        PreparePyramidFrame(outBloom);
    } else if (mode == RenderBloomMode::Convolution) {
        PrepareConvolutionFrame(frame, outBloom);
    }
}

void BloomResources::PreparePyramidFrame(FrameBloom &outBloom) const {
    if (bloomMipCount < 2) {
        return;
    }

    outBloom.bloomDownTexture = bloomDownTexture;
    outBloom.bloomUpTexture = bloomUpTexture;
    outBloom.bloomMipCount = bloomMipCount;

    for (uint32_t mipLevel = 0; mipLevel < RenderPyramidBloomMaxLevelCount; ++mipLevel) {
        outBloom.bloomMipWidths[mipLevel] = bloomMipWidths[mipLevel];
        outBloom.bloomMipHeights[mipLevel] = bloomMipHeights[mipLevel];
        outBloom.bloomDownMipSRVs[mipLevel] = bloomDownMipSRVs[mipLevel];
        outBloom.bloomDownMipUAVs[mipLevel] = bloomDownMipUAVs[mipLevel];
        outBloom.bloomUpMipSRVs[mipLevel] = bloomUpMipSRVs[mipLevel];
        outBloom.bloomUpMipUAVs[mipLevel] = bloomUpMipUAVs[mipLevel];
    }

    outBloom.outputTexture = bloomUpTexture;
    outBloom.outputViewID = bloomUpMipSRVs[0];
}

void BloomResources::PrepareConvolutionFrame(RenderFrame &frame, FrameBloom &outBloom) {
    if (fftBloomWidth == 0 || fftBloomHeight == 0 || !fftBloomConvolutionOutputTexture ||
        fftBloomConvolutionOutputWidth == 0 || fftBloomConvolutionOutputHeight == 0) {
        return;
    }

    // 비동기 생성 중에는 이전 커널을 계속 쓰므로 실제 적용된 커널에 맞춰 매 프레임 Gain 을 선택한다.
    const RenderFrameSettings &settings = frame.GetRenderFrameSettings();
    const float kernelGain = fftBloomKernelFromAperture ? settings.convolutionBloomApertureGain : settings.convolutionBloomPresetGain;
    const float scatterFraction = GetFFTBloomScatterFraction();
    outBloom.fftBloomScatterGain = scatterFraction * kernelGain;
    // 산란광이 없으면 원본을 그대로 유지한다. 아래 FFT 갱신 플래그는 다음 유효한 프레임까지 보존한다.
    if (outBloom.fftBloomScatterGain <= 0.0f) {
        return;
    }

    const bool updateFFTBloomKernelBuffer = fftBloomKernelDirty;

    RHI::Texture *kernelSourceRHITexture = nullptr;
    if (updateFFTBloomKernelBuffer) {
        Texture *kernelSourceTexture = frame.RetainTexture(fftBloomKernelSourceTexture);
        if (!kernelSourceTexture || !kernelSourceTexture->IsReadyForRendering()) {
            return;
        }
        kernelSourceRHITexture = kernelSourceTexture->GetRHITexture();
    }

    outBloom.fftBloomWidth = fftBloomWidth;
    outBloom.fftBloomHeight = fftBloomHeight;
    outBloom.fftBloomScratchBufferA = fftBloomScratchBufferA;
    outBloom.fftBloomScratchBufferB = fftBloomScratchBufferB;
    outBloom.fftBloomKernelSourceTexture = kernelSourceRHITexture;
    outBloom.fftBloomKernelSpectrumBuffer = fftBloomKernelSpectrumBuffer;
    outBloom.fftBloomConvolutionOutputTexture = fftBloomConvolutionOutputTexture;
    outBloom.fftBloomConvolutionOutputWidth = fftBloomConvolutionOutputWidth;
    outBloom.fftBloomConvolutionOutputHeight = fftBloomConvolutionOutputHeight;
    outBloom.fftBloomConvolutionOutputMipCount = fftBloomConvolutionOutputMipCount;

    for (uint32_t mipLevel = 0; mipLevel < RenderConvolutionBloomMaxMipLevelCount; ++mipLevel) {
        outBloom.fftBloomConvolutionOutputMipSRVs[mipLevel] = fftBloomConvolutionOutputMipSRVs[mipLevel];
        outBloom.fftBloomConvolutionOutputMipUAVs[mipLevel] = fftBloomConvolutionOutputMipUAVs[mipLevel];
    }

    outBloom.fftBloomKernelRotation = fftBloomKernelRotation;
    outBloom.fftBloomKernelScale = fftBloomKernelScale;
    outBloom.fftBloomPaddingTrim = fftBloomPaddingTrim;
    outBloom.fftBloomKernelNormalizedExtents = fftBloomKernelNormalizedExtents;
    outBloom.fftBloomMappedContentRect = fftBloomMappedContentRect;
    outBloom.fftBloomMappedKernelSize = fftBloomMappedKernelSize;
    outBloom.fftBloomKernelDirty = updateFFTBloomKernelBuffer;

    if (updateFFTBloomKernelBuffer) {
        outBloom.fftBloomKernelCenterUv = fftBloomKernelCenterUv;
        // FFT 는 산란광만 단위 에너지로 정규화한다. Glow 가 전체 커널에서 차지하는 비율은 유지한다.
        outBloom.fftBloomRadialGlowWeight = fftBloomRadialGlowWeight / scatterFraction;
        if (fftBloomRadialGlowWeight > 0.0f) {
            outBloom.fftBloomApertureKernelMeanLuminance = fftBloomScatterEnergy / static_cast<float>(fftBloomKernelImage->NumPixels());
        }
        outBloom.fftBloomRadialGlowSigma = fftBloomRadialGlowSigma;
        fftBloomKernelDirty = false;
    }

    outBloom.outputTexture = fftBloomConvolutionOutputTexture;
}

void BloomResources::EnsurePyramidResources(uint32_t requestedBloomMipMaxLevelCount) {
    DestroyConvolutionBloomResources();
    DestroyConvolutionBloomOutputTexture();

    const bool hasReusablePyramidBloomTextures = bloomDownTexture && bloomUpTexture && bloomMipCount > 0 && bloomMipMaxLevelCount == requestedBloomMipMaxLevelCount;

    if (!hasReusablePyramidBloomTextures) {
        if (!CreatePyramidBloomTextures(renderWidth, renderHeight, requestedBloomMipMaxLevelCount)) {
            DestroyPyramidBloomTextures();
        }
    }
}

void BloomResources::EnsureConvolutionResources(const RenderFrameSettings &frameSettings) {
    DestroyPyramidBloomTextures();

    SetConvolutionBloomKernelRotation(frameSettings.convolutionBloomKernelRotation);
    SetConvolutionBloomKernelScale(frameSettings.convolutionBloomKernelScale);
    SetConvolutionBloomPaddingTrim(frameSettings.convolutionBloomPaddingTrim);

    // 비동기 생성 중에는 이전 커널을 계속 쓰므로 실제 적용된 조리개 커널에만 Glow 를 섞는다.
    const float glowWeight = fftBloomKernelFromAperture ? frameSettings.convolutionBloomRadialGlowWeight : 0.0f;
    const float glowScale = glowWeight > 0.0f ? frameSettings.convolutionBloomRadialGlowScale : 0.0f;

    if (fftBloomRadialGlowWeight != glowWeight) {
        fftBloomRadialGlowWeight = glowWeight;
        fftBloomKernelDirty = true;
    }

    if (fftBloomRadialGlowScale != glowScale) {
        fftBloomRadialGlowScale = glowScale;
        fftBloomMappingDirty = true;
    }

    const float screenScale = frameSettings.convolutionBloomScreenScale;
    const uint32_t maxFFTSize = frameSettings.convolutionBloomFFTMaxSize;
    const float paddingEnergy = frameSettings.convolutionBloomPaddingEnergy;
    if (fftBloomCenterSeparation != frameSettings.convolutionBloomCenterSeparation || fftBloomPaddingEnergy != paddingEnergy) {
        fftBloomCenterSeparation = frameSettings.convolutionBloomCenterSeparation;
        fftBloomMappingDirty = true;
    }

    if (fftBloomMappingDirty || fftBloomScreenScale != screenScale || fftBloomMaxSize != maxFFTSize) {
        if (!fftBloomKernelImage || !UpdateConvolutionBloomMapping(screenScale, maxFFTSize, paddingEnergy)) {
            DestroyConvolutionBloomOutputTexture();
            return;
        }
        fftBloomScreenScale = screenScale;
        fftBloomMaxSize = maxFFTSize;
        fftBloomMappingDirty = false;
    }

    const uint32_t requestedConvolutionBloomWidth = renderWidth > 1 ? renderWidth >> 1 : 1;
    const uint32_t requestedConvolutionBloomHeight = renderHeight > 1 ? renderHeight >> 1 : 1;
    const bool hasReusableConvolutionBloomTexture = fftBloomConvolutionOutputTexture && fftBloomConvolutionOutputWidth == requestedConvolutionBloomWidth && fftBloomConvolutionOutputHeight == requestedConvolutionBloomHeight;

    if (!hasReusableConvolutionBloomTexture && !CreateConvolutionBloomOutputTexture(requestedConvolutionBloomWidth, requestedConvolutionBloomHeight)) {
        DestroyConvolutionBloomOutputTexture();
    }
}

void BloomResources::Destroy() {
    DestroyPyramidBloomTextures();
    DestroyConvolutionBloomResources();
    DestroyConvolutionBloomOutputTexture();
    renderWidth = 0;
    renderHeight = 0;
}

static void WriteConvolutionBloomKernelBoundsDebugImage(const BE1::Image &kernelImage, const BE1::Rect &bounds) {
    BE1::Image debugImage;
    if (!kernelImage.ConvertFormat(BE1::Image::Format::R32G32B32A32_FLOAT, debugImage, BE1::Image::GammaSpace::Linear)) {
        BE_WARNLOG("WriteConvolutionBloomKernelBoundsDebugImage: failed to convert kernel image\n");
        return;
    }

    const int width = debugImage.GetWidth();
    const int height = debugImage.GetHeight();
    float *debugPixels = reinterpret_cast<float *>(debugImage.GetPixels());
    const size_t debugPixelCount = static_cast<size_t>(width) * static_cast<size_t>(height);

    float boundsColorScale = 1.0f;
    for (size_t pixelIndex = 0; pixelIndex < debugPixelCount; pixelIndex++) {
        const float *pixel = debugPixels + pixelIndex * 4;
        for (int componentIndex = 0; componentIndex < 3; componentIndex++) {
            if (std::isfinite(pixel[componentIndex])) {
                boundsColorScale = BE1::Max(boundsColorScale, pixel[componentIndex]);
            }
        }
    }

    auto SetBoundsPixel = [debugPixels, width, boundsColorScale](int x, int y) {
        float *pixel = debugPixels + (static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x)) * 4;
        pixel[0] = boundsColorScale;
        pixel[1] = 0.0f;
        pixel[2] = 0.0f;
        pixel[3] = 1.0f;
    };

    const int minX = bounds.x;
    const int minY = bounds.y;
    const int maxX = bounds.x + bounds.w - 1;
    const int maxY = bounds.y + bounds.h - 1;
    const int boundsThickness = BE1::Max(BE1::Min(width, height) / 512, 1);

    for (int thicknessOffset = 0; thicknessOffset < boundsThickness; thicknessOffset++) {
        const int x0 = minX + thicknessOffset;
        const int y0 = minY + thicknessOffset;
        const int x1 = maxX - thicknessOffset;
        const int y1 = maxY - thicknessOffset;

        if (x0 > x1 || y0 > y1) {
            break;
        }

        for (int x = x0; x <= x1; x++) {
            SetBoundsPixel(x, y0);
            SetBoundsPixel(x, y1);
        }

        for (int y = y0 + 1; y < y1; y++) {
            SetBoundsPixel(x0, y);
            SetBoundsPixel(x1, y);
        }
    }

    const BE1::Str documentDir = BE1::fileSystem.GetUserDocumentDir();
    char path[BE1::MaxAbsolutePath];
    BE1::Str::snPrintf(path, sizeof(path), "%s/Screenshots/convolution_bloom_kernel_bounds.hdr", documentDir.c_str());

    if (!debugImage.WriteHDR(path)) {
        BE_WARNLOG("WriteConvolutionBloomKernelBoundsDebugImage: failed to write \"%s\"\n", path);
        return;
    }

    BE_LOG("Convolution bloom kernel bounds debug image saved to \"%s\"\n", path);
}

static BE1::Color3 SampleBloomKernelTexel(const BE1::Image &image, const BE1::Vec2 &uv) {
    BE1::Color3 rgb = image.Sample2D(uv, BE1::Image::SampleWrapMode::Clamp, BE1::Image::SampleWrapMode::Clamp, BE1::Image::SampleFilter::Nearest).ToColor3();
    // 일부 EXR 의 중심에 무한대인 채널이 있어 유효한 RGB 성분만 비교한다.
    for (int c = 0; c < 3; ++c) {
        if (!std::isfinite(rgb[c])) {
            rgb[c] = 0.0f;
        }
    }
    return rgb;
}

static BE1::Vec2 CalcConvolutionBloomKernelCenterUv(const BE1::Image &kernelImage, bool fromAperture) {
    const int width = kernelImage.GetWidth();
    const int height = kernelImage.GetHeight();
    if (kernelImage.IsEmpty() || width <= 0 || height <= 0 || kernelImage.IsCompressed()) {
        return BE1::Vec2(0.5f, 0.5f);
    }

    const BE1::Vec2 texelSize(1.0f / width, 1.0f / height);
    if (fromAperture) {
        // 조리개 커널은 분산의 기준인 DC texel 을 FFT 원점에 맞춘다.
        return BE1::Vec2((width / 2 + 0.5f) * texelSize.x, (height / 2 + 0.5f) * texelSize.y);
    }

    // 프리셋마다 중앙 2x2 중 가장 밝은 texel 의 위치가 다르다. 홀수 크기인 축은 가운데 한 칸만 검사한다.
    BE1::Vec2 centerUv(0.5f, 0.5f);
    float peakLuminance = 0.0f;
    for (int y = (height - 1) / 2; y <= height / 2; y++) {
        for (int x = (width - 1) / 2; x <= width / 2; x++) {
            const BE1::Vec2 uv((x + 0.5f) * texelSize.x, (y + 0.5f) * texelSize.y);
            const float luminance = SampleBloomKernelTexel(kernelImage, uv).GetLuminance();
            if (luminance > peakLuminance) {
                peakLuminance = luminance;
                centerUv = uv;
            }
        }
    }
    return centerUv;
}

// 중심광을 포함한 원본 커널에서 FFT 패딩에 필요한 normalized extents 와 전체 에너지를 함께 계산한다.
static BE1::Vec2 CalcConvolutionBloomKernelExtents(const BE1::Image &kernelImage, float retainedKernelEnergyFraction, float &kernelEnergy) {
    const int width = kernelImage.GetWidth();
    const int height = kernelImage.GetHeight();

    // 지정한 비율의 luminance 에너지를 보존하는 대칭 바운딩 박스를 계산한다.
    BE1::Rect bounds;
    if (!kernelImage.ComputeLuminanceEnergyBounds(0, 0, retainedKernelEnergyFraction, true, bounds, kernelEnergy) || kernelEnergy <= 1.0e-6f) {
        kernelEnergy = 0.0f;
        return BE1::Vec2(0.0f, 0.0f);
    }

    if (r_convolutionBloomDebug.Get()) {
        // 계산된 kernel bounds 를 원본 HDR 범위를 유지한 채 확인할 수 있도록 디버그 이미지에 표시한다.
        WriteConvolutionBloomKernelBoundsDebugImage(kernelImage, bounds);
    }

    const float centerX = static_cast<float>(width) * 0.5f;
    const float centerY = static_cast<float>(height) * 0.5f;
    const float minX = (static_cast<float>(bounds.x) + 0.5f - centerX) / centerX;
    const float minY = (static_cast<float>(bounds.y) + 0.5f - centerY) / centerY;
    const float maxX = (static_cast<float>(bounds.x + bounds.w - 1) + 0.5f - centerX) / centerX;
    const float maxY = (static_cast<float>(bounds.y + bounds.h - 1) + 0.5f - centerY) / centerY;

    // 한 texel 여유를 준다.
    const float texelSizeX = 1.0f / static_cast<float>(width);
    const float texelSizeY = 1.0f / static_cast<float>(height);

    const float kernelExtentX = BE1::AbsMax(minX, maxX) + texelSizeX;
    const float kernelExtentY = BE1::AbsMax(minY, maxY) + texelSizeY;

    // normalized extents 를 계산한다.
    return BE1::Vec2(BE1::Min(kernelExtentX, 1.0f), BE1::Min(kernelExtentY, 1.0f));
}

bool BloomResources::SetConvolutionBloomKernelFromImage(BE1::Image &&kernelImage, bool fromAperture) {
    if (kernelImage.IsEmpty() || kernelImage.GetDepth() != 1 || kernelImage.GetArraySize() != 1) {
        return false;
    }

    // EXR 과 조리개 커널은 linear RGB(A) float 이다. 다른 포맷도 같은 경로에서 처리한다.
    using Format = BE1::Image::Format;
    const Format format = kernelImage.GetFormat();
    if (kernelImage.GetGammaSpace() != BE1::Image::GammaSpace::Linear ||
        (format != Format::R16G16B16_FLOAT && format != Format::R16G16B16A16_FLOAT &&
         format != Format::R32G32B32_FLOAT && format != Format::R32G32B32A32_FLOAT)) {
        if (!kernelImage.ConvertFormatSelf(Format::R32G32B32A32_FLOAT, BE1::Image::GammaSpace::Linear)) {
            return false;
        }
    }

    fftBloomKernelCenterUv = CalcConvolutionBloomKernelCenterUv(kernelImage, fromAperture);
    fftBloomKernelFromAperture = fromAperture;
    fftBloomKernelImage = MakeShared<BE1::Image>(std::move(kernelImage));
    fftBloomPaddingEnergy = 0.0f;
    fftBloomScatterLimit = -1.0f;
    fftBloomMappingDirty = true;
    return true;
}

bool BloomResources::SetConvolutionBloomKernelFromFile(const char *filename) {
    return filename && filename[0] && SetConvolutionBloomKernelFromImage(BE1::Image::ImageFromFile(filename), false);
}

struct BloomKernelSurvey {
    float scatterLimit = FLT_MAX;
    double centerEnergy = 0.0;
};

// 축소 전 원본에서 FFT 이미지 한 픽셀에 대응하는 중심광을 측정한다.
static BloomKernelSurvey SurveyBloomKernel(const BE1::Image &image, const BE1::Vec2 &centerUv, float mappedKernelSize) {
    const int width = image.GetWidth();
    const int height = image.GetHeight();
    const int centerX = static_cast<int>(centerUv.x * width);
    const int centerY = static_cast<int>(centerUv.y * height);
    const float diameter = BE1::Max(BE1::Max(width, height) / BE1::Max(mappedKernelSize, 1.0f), 1.0f);
    const float radius = diameter * 0.5f;

    const BE1::Vec2 texelSize(1.0f / width, 1.0f / height);
    const auto sample = [&](int x, int y) {
        return SampleBloomKernelTexel(image, BE1::Vec2((x + 0.5f) * texelSize.x, (y + 0.5f) * texelSize.y));
    };

    // UE 의 SurveyMaxScatterDispersion 처럼 2R 바깥의 사각 띠에서 RGB 공통 상한을 구한다.
    // 띠가 이미지 밖으로 나가면 가장 바깥쪽의 유효한 texel 까지만 조사한다.
    const int maxDistance = BE1::Max(width, height) / 2;
    const float edge = BE1::Min(diameter, static_cast<float>(BE1::Max(0, maxDistance - 1)));
    const int reach = BE1::Min(static_cast<int>(BE1::Math::Ceil(edge + 3.0f)), maxDistance);
    float limit = 0.0f;
    for (int y = BE1::Max(0, centerY - reach); y <= BE1::Min(height - 1, centerY + reach); ++y) {
        for (int x = BE1::Max(0, centerX - reach); x <= BE1::Min(width - 1, centerX + reach); ++x) {
            const int distance = BE1::Max(abs(x - centerX), abs(y - centerY));
            const float weight = BE1::Clamp01(distance - edge) * BE1::Clamp01(edge + 4.0f - distance);
            if (weight > 0.0f) {
                const BE1::Color3 rgb = sample(x, y);
                limit = BE1::Max(limit, BE1::Max(rgb.r, BE1::Max(rgb.g, rgb.b)) * weight);
            }
        }
    }

    // 실제로 저장할 상한으로 측정해 half 반올림에 의한 차이를 없앤다.
    if (image.IsHalfFormat()) {
        limit = BE1::F16Converter::ToF32(BE1::F16Converter::FromF32(limit, BE1::DenormalMode::Preserve));
    }

    BloomKernelSurvey survey;
    const int extent = static_cast<int>(BE1::Math::Ceil(radius - 0.5f));
    for (int y = BE1::Max(0, centerY - extent); y <= BE1::Min(height - 1, centerY + extent); ++y) {
        for (int x = BE1::Max(0, centerX - extent); x <= BE1::Min(width - 1, centerX + extent); ++x) {
            const int distance = BE1::Max(abs(x - centerX), abs(y - centerY));
            const float weight = BE1::Clamp01(radius + 0.5f - distance);
            BE1::Color3 excess = sample(x, y);
            for (int c = 0; c < 3; ++c) {
                excess[c] = BE1::Max(excess[c] - limit, 0.0f);
            }
            survey.centerEnergy += excess.GetLuminance() * weight;
        }
    }
    // 중심 피크가 없는 커널의 주변부를 잘라내지 않는다.
    if (survey.centerEnergy > 0.0) {
        survey.scatterLimit = limit;
    }
    return survey;
}

// 원본과 분리된 mip 0 을 만든다. 중심광이 이미 섞인 mip 을 샘플링한 뒤에는 분리할 수 없다.
static float BuildBloomScatterImage(const BE1::Image &image, float limit, BE1::Image &scatter) {
    const bool half = image.IsHalfFormat();
    const auto format = half ? BE1::Image::Format::R16G16B16A16_FLOAT : BE1::Image::Format::R32G32B32A32_FLOAT;
    scatter.Create2D(image.GetWidth(), image.GetHeight(), 1, format, BE1::Image::GammaSpace::Linear, nullptr);

    // 프리셋 RGB 의 RGBA 변환과 실제 저장한 산란광의 휘도 합을 같은 순회에서 처리한다.
    // 음수와 비유한 성분은 mip 생성 전에 제외한다.
    double energy = 0.0;
    const int stride = image.NumComponents();
    const size_t count = image.NumPixels();
    if (half) {
        const BE1::float16_t *src = reinterpret_cast<const BE1::float16_t *>(image.GetPixels());
        BE1::float16_t *dst = reinterpret_cast<BE1::float16_t *>(scatter.GetPixels());
        const BE1::float16_t cap = BE1::F16Converter::FromF32(limit, BE1::DenormalMode::Preserve);
        const BE1::float16_t one = BE1::F16Converter::FromF32(1.0f);
        // 양의 유한 half 는 부호 없는 정수와 정렬 순서가 같다.
        for (size_t i = 0; i < count; ++i, src += stride, dst += 4) {
            BE1::Color3 rgb;
            for (int c = 0; c < 3; ++c) {
                dst[c] = src[c] < 0x7c00u ? BE1::Min(src[c], cap) : 0;
                rgb[c] = BE1::F16Converter::ToF32(dst[c]);
            }
            dst[3] = one;
            energy += rgb.GetLuminance();
        }
    } else {
        const float *src = reinterpret_cast<const float *>(image.GetPixels());
        float *dst = reinterpret_cast<float *>(scatter.GetPixels());
        for (size_t i = 0; i < count; ++i, src += stride, dst += 4) {
            for (int c = 0; c < 3; ++c) {
                dst[c] = std::isfinite(src[c]) ? BE1::Clamp(src[c], 0.0f, limit) : 0.0f;
            }
            dst[3] = 1.0f;
            energy += BE1::Color3(dst).GetLuminance();
        }
    }
    const float scatterEnergy = static_cast<float>(energy);
    return std::isfinite(scatterEnergy) && scatterEnergy > 1.0e-6f ? scatterEnergy : 0.0f;
}

void BloomResources::SetConvolutionBloomKernelRotation(float rotation) {
    if (fftBloomKernelRotation == rotation) {
        return;
    }

    fftBloomKernelRotation = rotation;
    fftBloomMappingDirty = true;
    fftBloomKernelDirty = true;
}

void BloomResources::SetConvolutionBloomKernelScale(float scale) {
    scale = BE1::Max(scale, 0.01f);
    if (fftBloomKernelScale == scale) {
        return;
    }

    fftBloomKernelScale = scale;
    fftBloomMappingDirty = true;
    fftBloomKernelDirty = true;
}

void BloomResources::SetConvolutionBloomPaddingTrim(float paddingTrim) {
    paddingTrim = BE1::Min(BE1::Max(paddingTrim, 0.0f), 0.5f);
    if (fftBloomPaddingTrim == paddingTrim) {
        return;
    }

    fftBloomPaddingTrim = paddingTrim;
    fftBloomMappingDirty = true;
}

BE1::Vec2 BloomResources::CalcNormalizedKernelExtents() const {
    // 커널의 회전 각도에 따른 sin, cos 계산
    float rotationSin;
    float rotationCos;
    BE1::Math::SinCos(DEG2RAD(fftBloomKernelRotation), rotationSin, rotationCos);

    const float absCos = BE1::Math::Abs(rotationCos);
    const float absSin = BE1::Math::Abs(rotationSin);

    // 외부에서 임의로 입력한 커널의 회전과 스케일이 고려된 normalized kernel extent 계산하기
    BE1::Vec2 normalizedKernelExtents = fftBloomKernelNormalizedExtents;
    const float scaledKernelExtentX = normalizedKernelExtents.x * fftBloomKernelScale;
    const float scaledKernelExtentY = normalizedKernelExtents.y * fftBloomKernelScale;
    normalizedKernelExtents.x = scaledKernelExtentX * absCos + scaledKernelExtentY * absSin;
    normalizedKernelExtents.y = scaledKernelExtentX * absSin + scaledKernelExtentY * absCos;

    return normalizedKernelExtents;
}

static float CalcRadialGlowSigma(uint32_t longAxis, float scale) {
    if (scale <= 0.0f) {
        return 0.0f;
    }

    // 패딩을 제외한 긴 축의 1% 를 기준으로 한 기존 Scale 과 작은 이미지의 최소 폭을 유지한다.
    const float outerSigma = BE1::Max(0.5f, longAxis * 0.01f * scale);
    // 기존 두 Gaussian 의 정규화된 중심값 5/(4πσ²) 에 맞춰 sqrt(2/5) 를 적용하고 4σ 절단 손실을 반영한다.
    static constexpr float sigmaRatio = 0.63250859f;
    if (outerSigma >= 1.5f) {
        return outerSigma * sigmaRatio;
    }

    // 폭이 좁으면 연속 적분과 texel 합의 차이가 커진다. 기존 σ 0.5~1.5 를 1/16 간격으로 나눠
    // 4σ 원 안의 정수 좌표에서 중심값 / 전체 합이 같아지는 단일 Gaussian 의 σ 를 미리 구했다.
    static constexpr float matchedSigma[] = {
        0.377778f, 0.407436f, 0.436486f, 0.466217f, 0.497410f, 0.530018f, 0.564027f, 0.599717f,
        0.636533f, 0.674455f, 0.712922f, 0.751803f, 0.790800f, 0.830277f, 0.869806f, 0.909157f,
        1.5f * sigmaRatio
    };
    const float index = (outerSigma - 0.5f) * 16.0f;
    const int i = static_cast<int>(index);
    return BE1::Math::Lerp(matchedSigma[i], matchedSigma[i + 1], index - i);
}

// KernelPrepare 의 Gaussian 을 4 sigma 원 안에서 적분한다. 대칭이므로 한 사분면의 열 합만 필요하다.
static uint32_t CalcRadialGlowPadding(float sigma, uint32_t radius, float paddingEnergy) {
    if (radius == 0) {
        return 0;
    }

    const float invSigmaSq = 1.0f / (sigma * sigma);
    // ceil(4 sigma) 경계의 반올림까지 셰이더와 같은 조건으로 검사해 마지막 정수 좌표를 구한다.
    uint32_t padding = radius * radius * invSigmaSq < 16.0f ? radius : radius - 1;
    if (paddingEnergy >= 1.0f) {
        return padding;
    }

    float *columnEnergy = static_cast<float *>(_alloca(sizeof(float) * (padding + 1)));
    double totalEnergy = 0.0;
    // 사분면이 공유하는 중앙 행과 열은 각각 절반만 반영한다.
    float sumY = 0.5f;
    float y = 1.0f;

    // 바깥 열부터 중심으로 이동하면 원에 포함되는 행이 늘기만 한다. 두 축을 분리해 O(radius) 에 계산한다.
    for (int i = static_cast<int>(padding); i >= 0; --i) {
        const float x = static_cast<float>(i);
        while ((x * x + y * y) * invSigmaSq < 16.0f) {
            sumY += BE1::Math::Exp(-0.5f * y * y * invSigmaSq);
            y += 1.0f;
        }

        columnEnergy[i] = BE1::Math::Exp(-0.5f * x * x * invSigmaSq) * sumY;
        totalEnergy += columnEnergy[i];
    }
    totalEnergy -= 0.5 * columnEnergy[0];

    // 회절 커널과 동일하게 허용 손실을 두 축에 반씩 배분한다.
    double discardBudget = totalEnergy * (1.0 - paddingEnergy) * 0.5;
    while (padding > 0 && columnEnergy[padding] <= discardBudget) {
        discardBudget -= columnEnergy[padding--];
    }
    return padding;
}

// Resolve 는 원본 이미지 영역만 읽으므로 원형 convolution 의 반대편 복사본과 한 반경만큼 떨어지면 된다.
static uint32_t SelectBloomFFTSize(uint32_t imageSize, uint32_t kernelSize, uint32_t glowRadius, uint32_t glowPadding, float paddingTrim) {
    // Glow 전체 직경은 FFT 안에 유지하고, 화면 가장자리에는 에너지 기준 패딩을 확보한다. Trim 은 회절에만 적용한다.
    const uint32_t minSize = BE1::Max(imageSize + glowPadding, BE1::Max(kernelSize, 2u * glowRadius));
    const uint32_t fftSize = BE1::Math::RoundUpPowerOfTwo(BE1::Max(256u, minSize));
    const uint32_t padding = (kernelSize + 1) / 2;
    return imageSize + padding <= fftSize * (1.0f + paddingTrim) ? fftSize : fftSize * 2;
}

bool BloomResources::UpdateConvolutionBloomMapping(float screenScale, uint32_t maxFFTSize, float paddingEnergy) {
    // 중심광을 분리해도 패딩의 에너지 기준은 같다. 원본이나 보존율이 바뀔 때만 경계를 갱신한다.
    if (fftBloomPaddingEnergy != paddingEnergy) {
        fftBloomKernelNormalizedExtents = CalcConvolutionBloomKernelExtents(*fftBloomKernelImage, paddingEnergy, fftBloomKernelEnergy);
        fftBloomPaddingEnergy = paddingEnergy;
    }
    const BE1::Vec2 normalizedKernelExtents = CalcNormalizedKernelExtents();
    const uint32_t targetWidth = BE1::Max(1u, static_cast<uint32_t>(BE1::Math::Ceil(renderWidth * screenScale)));
    const uint32_t targetHeight = BE1::Max(1u, static_cast<uint32_t>(BE1::Math::Ceil(renderHeight * screenScale)));
    const uint32_t targetLongAxis = BE1::Max(targetWidth, targetHeight);
    maxFFTSize = BE1::Math::RoundDownPowerOfTwo(BE1::Clamp(maxFFTSize, 256u, 2048u));

    struct Layout {
        uint32_t imageWidth, imageHeight;
        uint32_t fftWidth, fftHeight;
        float glowSigma;
    };
    const auto calcLayout = [&](uint32_t longAxis) {
        const uint32_t imageWidth = BE1::Max(1u, (targetWidth * longAxis + targetLongAxis / 2) / targetLongAxis);
        const uint32_t imageHeight = BE1::Max(1u, (targetHeight * longAxis + targetLongAxis / 2) / targetLongAxis);
        const uint32_t kernelWidth = static_cast<uint32_t>(BE1::Math::Ceil(longAxis * normalizedKernelExtents.x));
        const uint32_t kernelHeight = static_cast<uint32_t>(BE1::Math::Ceil(longAxis * normalizedKernelExtents.y));

        const float glowSigma = CalcRadialGlowSigma(longAxis, fftBloomRadialGlowScale);
        const uint32_t glowRadius = static_cast<uint32_t>(BE1::Math::Ceil(4.0f * glowSigma));

        const uint32_t glowPadding = CalcRadialGlowPadding(glowSigma, glowRadius, paddingEnergy);
        return Layout{ imageWidth, imageHeight,
            SelectBloomFFTSize(imageWidth, kernelWidth, glowRadius, glowPadding, fftBloomPaddingTrim),
            SelectBloomFFTSize(imageHeight, kernelHeight, glowRadius, glowPadding, fftBloomPaddingTrim), glowSigma };
    };

    uint32_t longAxis = BE1::Min(targetLongAxis, maxFFTSize);
    Layout layout = calcLayout(longAxis);
    if (layout.fftWidth > maxFFTSize || layout.fftHeight > maxFFTSize) {
        // 두 축이 패딩까지 포함해 FFT 상한에 들어가는 가장 긴 축을 찾는다.
        uint32_t low = 1;
        uint32_t high = longAxis - 1;
        while (low < high) {
            const uint32_t mid = (low + high + 1) / 2;
            const Layout candidate = calcLayout(mid);
            if (candidate.fftWidth <= maxFFTSize && candidate.fftHeight <= maxFFTSize) {
                low = mid;
            } else {
                high = mid - 1;
            }
        }
        longAxis = low;
        layout = calcLayout(longAxis);
    }

    // Kernel scale 1 은 이미지의 긴 축 길이에 해당한다. 에너지 경계와 회전은 패딩 계산에만 사용한다.
    const float kernelSize = longAxis * fftBloomKernelScale;
    BloomKernelSurvey survey;
    if (fftBloomCenterSeparation) {
        survey = SurveyBloomKernel(*fftBloomKernelImage, fftBloomKernelCenterUv, kernelSize);
    }

    // 최종 크기에서 산란 상한이 바뀔 때만 mip 을 생성한다. 이전 프레임의 텍스처는 덮어쓰지 않는다.
    if (survey.scatterLimit != fftBloomScatterLimit) {
        SharedPtr<BE1::Image> image;
        float scatterEnergy = fftBloomKernelEnergy;
        if (survey.scatterLimit == FLT_MAX) {
            image = fftBloomKernelImage;
        } else {
            image = MakeShared<BE1::Image>();
            scatterEnergy = BuildBloomScatterImage(*fftBloomKernelImage, survey.scatterLimit, *image);
        }

        char name[128];
        BE1::Str::snPrintf(name, sizeof(name), "_Generated/ConvolutionBloom/Kernel_%p_%u", this, ++fftBloomKernelTextureSerial);
        SharedPtr<Texture> texture = textureManager.AllocTexture(name);
        if (!texture->Create2D(std::move(image), Texture::Flag::HighQuality)) {
            BE_WARNLOG("BloomResources: failed to create convolution bloom kernel texture\n");
            return false;
        }
        fftBloomKernelSourceTexture = std::move(texture);
        fftBloomScatterLimit = survey.scatterLimit;
        fftBloomScatterEnergy = scatterEnergy;
        fftBloomKernelDirty = true;
    }
    const float scatterFraction = fftBloomScatterEnergy > 0.0f ? static_cast<float>(fftBloomScatterEnergy / (fftBloomScatterEnergy + survey.centerEnergy)) : 0.0f;
    fftBloomKernelDirty |= fftBloomKernelScatterFraction != scatterFraction;
    fftBloomKernelScatterFraction = scatterFraction;

    if (fftBloomWidth != layout.fftWidth || fftBloomHeight != layout.fftHeight) {
        if (!CreateConvolutionBloomResources(layout.fftWidth, layout.fftHeight)) {
            return false;
        }
    }

    // 홀수 크기의 이미지도 FFT texel 경계에 맞춰 배치한다.
    const uint32_t contentX = (layout.fftWidth - layout.imageWidth) / 2;
    const uint32_t contentY = (layout.fftHeight - layout.imageHeight) / 2;
    fftBloomMappedContentRect = BE1::RectF(static_cast<float>(contentX), static_cast<float>(contentY),
        static_cast<float>(layout.imageWidth), static_cast<float>(layout.imageHeight));

    const BE1::Vec2 mappedKernelSize(kernelSize, kernelSize);
    fftBloomKernelDirty |= fftBloomMappedKernelSize != mappedKernelSize || fftBloomRadialGlowSigma != layout.glowSigma;
    fftBloomMappedKernelSize = mappedKernelSize;
    fftBloomRadialGlowSigma = layout.glowSigma;
    return true;
}

bool BloomResources::CreatePyramidBloomTextures(uint32_t width, uint32_t height, uint32_t requestedBloomMipMaxLevelCount) {
    DestroyPyramidBloomTextures();

    if (width == 0 || height == 0) {
        return false;
    }

    const BE1::Image::Format bloomImageFormat = RHI::renderer->ToUAVImageFormat(BE1::Image::Format::R11G11B10_FLOAT);
    const RHI::TextureFlag bloomTextureFlags = RHI::TextureFlag::ShaderResource | RHI::TextureFlag::UnorderedAccess | RHI::TextureFlag::SkipDefaultViews;

    // bloom texture 의 mip 0 는 카메라 렌더 타겟의 절반 크기로 시작
    uint32_t bloomWidth = width > 1 ? width >> 1 : 1;
    uint32_t bloomHeight = height > 1 ? height >> 1 : 1;
    uint32_t levelCount = 0;

    // 1x1 이 될 때까지 몇 개의 bloom down mip 이 필요한지 계산한다. (최대 RenderPyramidBloomMaxLevelCount)
    while (levelCount < requestedBloomMipMaxLevelCount) {
        bloomMipWidths[levelCount] = bloomWidth;
        bloomMipHeights[levelCount] = bloomHeight;
        levelCount++;

        if (bloomWidth == 1 && bloomHeight == 1) {
            break;
        }

        bloomWidth = bloomWidth > 1 ? bloomWidth >> 1 : 1;
        bloomHeight = bloomHeight > 1 ? bloomHeight >> 1 : 1;
    }

    if (levelCount < 2) {
        return false;
    }

    SharedPtr<BE1::Image> bloomDownImage = MakeShared<BE1::Image>();
    bloomDownImage->Init2DFromMemory(bloomMipWidths[0], bloomMipHeights[0], levelCount, bloomImageFormat, BE1::Image::GammaSpace::Linear, nullptr);

    bloomDownTexture = RHI::renderer->CreateTexture(RHI::TextureType::Texture2D, bloomTextureFlags, std::move(bloomDownImage), RHI::TextureMipInitMode::FromImage, {}, 1, RHI::GPUResourceState::ShaderResource);
    if (!bloomDownTexture) {
        BE_WARNLOG("BloomResources::CreatePyramidBloomTextures: failed to create bloom down texture\n");
        return false;
    }
    RHI::renderer->SetName(bloomDownTexture, "BloomResources::bloomDownTexture");

    // 가로 Gaussian 결과를 임시 저장하므로 bloomUpTexture 에도 가장 작은 mip 까지 할당한다.
    SharedPtr<BE1::Image> bloomUpImage = MakeShared<BE1::Image>();
    bloomUpImage->Init2DFromMemory(bloomMipWidths[0], bloomMipHeights[0], levelCount, bloomImageFormat, BE1::Image::GammaSpace::Linear, nullptr);

    bloomUpTexture = RHI::renderer->CreateTexture(RHI::TextureType::Texture2D, bloomTextureFlags, std::move(bloomUpImage), RHI::TextureMipInitMode::FromImage, {}, 1, RHI::GPUResourceState::ShaderResource);
    if (!bloomUpTexture) {
        BE_WARNLOG("BloomResources::CreatePyramidBloomTextures: failed to create bloom up texture\n");
        DestroyPyramidBloomTextures();
        return false;
    }
    RHI::renderer->SetName(bloomUpTexture, "BloomResources::bloomUpTexture");

    auto createBloomMipViews = [](RHI::Texture *texture, RHI::ViewID *srvViewIDs, RHI::ViewID *uavViewIDs, uint32_t levelCount, const char *debugName) -> bool {
        for (uint32_t mipLevel = 0; mipLevel < levelCount; ++mipLevel) {
            srvViewIDs[mipLevel] = RHI::renderer->CreateView(texture, RHI::ViewType::SRV, RHI::Format::Auto, 0, texture->GetArraySize(), mipLevel, 1);
            if (!srvViewIDs[mipLevel].IsValid()) {
                BE_WARNLOG("BloomResources::CreatePyramidBloomTextures: failed to create %s mip %i SRV\n", debugName, mipLevel);
                return false;
            }

            uavViewIDs[mipLevel] = RHI::renderer->CreateView(texture, RHI::ViewType::UAV, RHI::Format::Auto, 0, texture->GetArraySize(), mipLevel, 1);
            if (!uavViewIDs[mipLevel].IsValid()) {
                BE_WARNLOG("BloomResources::CreatePyramidBloomTextures: failed to create %s mip %i UAV\n", debugName, mipLevel);
                return false;
            }
        }

        return true;
    };

    if (!createBloomMipViews(bloomDownTexture, bloomDownMipSRVs, bloomDownMipUAVs, levelCount, "bloomDownTexture") ||
        !createBloomMipViews(bloomUpTexture, bloomUpMipSRVs, bloomUpMipUAVs, levelCount, "bloomUpTexture")) {
        DestroyPyramidBloomTextures();
        return false;
    }

    bloomMipCount = levelCount;
    bloomMipMaxLevelCount = requestedBloomMipMaxLevelCount;

    return true;
}

void BloomResources::DestroyPyramidBloomTextures() {
    if (bloomDownTexture) {
        RHI::renderer->DestroyTexture(bloomDownTexture);
        bloomDownTexture = nullptr;
    }
    if (bloomUpTexture) {
        RHI::renderer->DestroyTexture(bloomUpTexture);
        bloomUpTexture = nullptr;
    }

    for (uint32_t mipLevel = 0; mipLevel < RenderPyramidBloomMaxLevelCount; ++mipLevel) {
        bloomDownMipSRVs[mipLevel] = RHI::ViewID::InvalidID;
        bloomDownMipUAVs[mipLevel] = RHI::ViewID::InvalidID;
        bloomMipWidths[mipLevel] = 0;
        bloomMipHeights[mipLevel] = 0;
        bloomUpMipSRVs[mipLevel] = RHI::ViewID::InvalidID;
        bloomUpMipUAVs[mipLevel] = RHI::ViewID::InvalidID;
    }

    bloomMipCount = 0;
    bloomMipMaxLevelCount = 0;
}

static RHI::Buffer *CreateFFTBloomStructuredBuffer(const char *debugName, uint64_t elementCount) {
    const uint64_t bufferSize = elementCount * sizeof(float2);
    RHI::Buffer *buffer = RHI::renderer->CreateBuffer(RHI::BufferUsage::Default, RHI::BufferFlag::ShaderResource | RHI::BufferFlag::UnorderedAccess, bufferSize, nullptr);
    if (!buffer) {
        BE_WARNLOG("BloomResources::CreateConvolutionBloomResources: failed to create %s\n", debugName);
        return nullptr;
    }

    RHI::renderer->SetName(buffer, debugName);

    RHI::ViewID srvViewID = RHI::renderer->CreateView(buffer, RHI::ViewType::SRV, RHI::Format::Unknown, sizeof(float2), 0, bufferSize);
    if (!srvViewID.IsValid()) {
        BE_WARNLOG("BloomResources::CreateConvolutionBloomResources: failed to create %s SRV\n", debugName);
        RHI::renderer->DestroyBuffer(buffer);
        return nullptr;
    }

    RHI::ViewID uavViewID = RHI::renderer->CreateView(buffer, RHI::ViewType::UAV, RHI::Format::Unknown, sizeof(float2), 0, bufferSize);
    if (!uavViewID.IsValid()) {
        BE_WARNLOG("BloomResources::CreateConvolutionBloomResources: failed to create %s UAV\n", debugName);
        RHI::renderer->DestroyBuffer(buffer);
        return nullptr;
    }

    return buffer;
}

bool BloomResources::CreateConvolutionBloomResources(uint32_t width, uint32_t height) {
    DestroyConvolutionBloomResources();

    if (width == 0 || height == 0) {
        return false;
    }

    // RG 배열 이후에 B0 배열을 담는다.
    constexpr uint64_t ColorPairCount = 2; // RG, B0
    const uint64_t colorPairElementCount = uint64_t(width) * uint64_t(height) * ColorPairCount;

    // 커널 준비가 끝나면 같은 두 버퍼를 화면 FFT, 스펙트럼 곱과 IFFT 에 재사용한다.
    fftBloomScratchBufferA = CreateFFTBloomStructuredBuffer("BloomResources::fftBloomScratchBufferA", colorPairElementCount);
    if (!fftBloomScratchBufferA) {
        return false;
    }

    fftBloomScratchBufferB = CreateFFTBloomStructuredBuffer("BloomResources::fftBloomScratchBufferB", colorPairElementCount);
    if (!fftBloomScratchBufferB) {
        DestroyConvolutionBloomResources();
        return false;
    }

    fftBloomKernelSpectrumBuffer = CreateFFTBloomStructuredBuffer("BloomResources::fftBloomKernelSpectrumBuffer", colorPairElementCount);
    if (!fftBloomKernelSpectrumBuffer) {
        DestroyConvolutionBloomResources();
        return false;
    }

    fftBloomWidth = width;
    fftBloomHeight = height;
    fftBloomKernelDirty = true;

    return true;
}

void BloomResources::DestroyConvolutionBloomResources() {
    if (fftBloomScratchBufferA) {
        RHI::renderer->DestroyBuffer(fftBloomScratchBufferA);
        fftBloomScratchBufferA = nullptr;
    }

    if (fftBloomScratchBufferB) {
        RHI::renderer->DestroyBuffer(fftBloomScratchBufferB);
        fftBloomScratchBufferB = nullptr;
    }

    if (fftBloomKernelSpectrumBuffer) {
        RHI::renderer->DestroyBuffer(fftBloomKernelSpectrumBuffer);
        fftBloomKernelSpectrumBuffer = nullptr;
    }

    fftBloomWidth = 0;
    fftBloomHeight = 0;
    fftBloomMappedContentRect = BE1::RectF(0.0f, 0.0f, 0.0f, 0.0f);
    fftBloomMappedKernelSize = BE1::Vec2(1.0f, 1.0f);
    fftBloomMappingDirty = true;
    fftBloomKernelDirty = true;
}

bool BloomResources::CreateConvolutionBloomOutputTexture(uint32_t width, uint32_t height) {
    DestroyConvolutionBloomOutputTexture();

    if (width == 0 || height == 0) {
        return false;
    }

    const BE1::Image::Format imageFormat = RHI::renderer->ToUAVImageFormat(BE1::Image::Format::R11G11B10_FLOAT);
    const uint32_t mipLevelCount = static_cast<uint32_t>(BE1::Min(BE1::Image::MaxMipLevels(width, height, 1), RenderConvolutionBloomMaxMipLevelCount));

    SharedPtr<BE1::Image> image = MakeShared<BE1::Image>();
    image->Init2DFromMemory(width, height, mipLevelCount, imageFormat, BE1::Image::GammaSpace::Linear, nullptr);

    fftBloomConvolutionOutputTexture = RHI::renderer->CreateTexture(RHI::TextureType::Texture2D, RHI::TextureFlag::ShaderResource | RHI::TextureFlag::UnorderedAccess, std::move(image), RHI::TextureMipInitMode::FromImage, {}, 1, RHI::GPUResourceState::ShaderResource);
    if (!fftBloomConvolutionOutputTexture) {
        BE_WARNLOG("BloomResources::CreateConvolutionBloomOutputTexture: failed to create convolution texture\n");
        return false;
    }

    RHI::renderer->SetName(fftBloomConvolutionOutputTexture, "BloomResources::fftBloomConvolutionOutputTexture");

    for (uint32_t mipLevel = 0; mipLevel < mipLevelCount; ++mipLevel) {
        fftBloomConvolutionOutputMipSRVs[mipLevel] = RHI::renderer->CreateView(fftBloomConvolutionOutputTexture, RHI::ViewType::SRV, RHI::Format::Auto, 0, 1, mipLevel, 1);
        fftBloomConvolutionOutputMipUAVs[mipLevel] = RHI::renderer->CreateView(fftBloomConvolutionOutputTexture, RHI::ViewType::UAV, RHI::Format::Auto, 0, 1, mipLevel, 1);
        if (!fftBloomConvolutionOutputMipSRVs[mipLevel].IsValid() || !fftBloomConvolutionOutputMipUAVs[mipLevel].IsValid()) {
            BE_WARNLOG("BloomResources::CreateConvolutionBloomOutputTexture: failed to create mip %u views\n", mipLevel);
            DestroyConvolutionBloomOutputTexture();
            return false;
        }
    }

    fftBloomConvolutionOutputWidth = width;
    fftBloomConvolutionOutputHeight = height;
    fftBloomConvolutionOutputMipCount = mipLevelCount;

    return true;
}

void BloomResources::DestroyConvolutionBloomOutputTexture() {
    if (fftBloomConvolutionOutputTexture) {
        RHI::renderer->DestroyTexture(fftBloomConvolutionOutputTexture);
        fftBloomConvolutionOutputTexture = nullptr;
    }

    fftBloomConvolutionOutputWidth = 0;
    fftBloomConvolutionOutputHeight = 0;
    fftBloomConvolutionOutputMipCount = 0;
    for (uint32_t mipLevel = 0; mipLevel < RenderConvolutionBloomMaxMipLevelCount; ++mipLevel) {
        fftBloomConvolutionOutputMipSRVs[mipLevel] = RHI::ViewID::InvalidID;
        fftBloomConvolutionOutputMipUAVs[mipLevel] = RHI::ViewID::InvalidID;
    }
}
