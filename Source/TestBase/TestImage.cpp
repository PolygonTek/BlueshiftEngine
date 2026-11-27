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

#include "BlueshiftEngine.h"
#include "Test.h"

#include <cstdio>
#include <cstdlib>
#include <limits>

static void VerifyImageTest(bool expression, const char *testName, int line) {
    if (!expression) {
        std::fprintf(stderr, "%s verification failed at line %d\n", testName, line);
        BE_FATALERROR("%s verification failed at line %d\n", testName, line);
        std::abort();
    }
}

#define VERIFY_IMAGE(expression) VerifyImageTest((expression), __func__, __LINE__)

static void TestImageFormatSizes() {
    VERIFY_IMAGE(BE1::Image::BytesPerPixel(BE1::Image::Format::R8G8B8A8_SNORM) == 4);
    VERIFY_IMAGE(BE1::Image::BytesPerPixel(BE1::Image::Format::R8G8B8A8_SINT) == 4);
    VERIFY_IMAGE(BE1::Image::BytesPerPixel(BE1::Image::Format::R8G8B8A8_UINT) == 4);
    VERIFY_IMAGE(BE1::Image::BytesPerPixel(BE1::Image::Format::D24X8) == 4);
}

static void TestImageMipAndSliceAddressing() {
    BE1::Image image;
    image.Create2DArray(2, 2, 2, 2, BE1::Image::Format::R8, BE1::Image::GammaSpace::Linear, nullptr);

    byte *base = image.GetPixels();
    VERIFY_IMAGE(image.GetPixels(1) == base + 4);
    VERIFY_IMAGE(image.GetPixels(0, 1) == base + 5);
    VERIFY_IMAGE(image.GetPixels(1, 1) == base + 9);
}

static void TestImagePointerPreservation() {
    uint16_t gammaRamp[768];
    for (int i = 0; i < 256; i++) {
        gammaRamp[i] = static_cast<uint16_t>(i * 257);
        gammaRamp[i + 256] = static_cast<uint16_t>(i * 257);
        gammaRamp[i + 512] = static_cast<uint16_t>(i * 257);
    }

    const byte rgb[] = { 10, 20, 30, 40, 50, 60 };
    BE1::Image rgbImage;
    rgbImage.Create2D(2, 1, 1, BE1::Image::Format::R8G8B8, BE1::Image::GammaSpace::Linear, rgb);
    byte *rgbPixels = rgbImage.GetPixels();
    rgbImage.ApplyGammaRampTableRGB888(gammaRamp);
    VERIFY_IMAGE(rgbImage.GetPixels() == rgbPixels);
    VERIFY_IMAGE(rgbPixels[0] == 10 && rgbPixels[5] == 60);

    const byte rgba[] = { 10, 20, 30, 40 };
    BE1::Image rgbaImage;
    rgbaImage.Create2D(1, 1, 1, BE1::Image::Format::R8G8B8A8, BE1::Image::GammaSpace::Linear, rgba);
    byte *rgbaPixels = rgbaImage.GetPixels();
    rgbaImage.SwapRedAlphaRGBA8888();
    VERIFY_IMAGE(rgbaImage.GetPixels() == rgbaPixels);
    VERIFY_IMAGE(rgbaPixels[0] == 40 && rgbaPixels[1] == 20 && rgbaPixels[2] == 30 && rgbaPixels[3] == 10);
}

static void TestImageOddMipGeneration() {
    byte guardedPixels[12];
    for (byte &value : guardedPixels) {
        value = 0xCD;
    }
    for (int i = 1; i <= 9; i++) {
        guardedPixels[i] = 20;
    }

    BE1::Image image;
    image.Init2DFromMemory(3, 3, 2, BE1::Image::Format::R8, BE1::Image::GammaSpace::Linear, guardedPixels + 1);
    VERIFY_IMAGE(image.GenerateMipmaps());

    VERIFY_IMAGE(guardedPixels[0] == 0xCD);
    VERIFY_IMAGE(guardedPixels[10] == 20);
    VERIFY_IMAGE(guardedPixels[11] == 0xCD);
}

static void TestImageMipSampling() {
    BE1::Image image;
    image.Create2D(4, 4, 2, BE1::Image::Format::R8, BE1::Image::GammaSpace::Linear, nullptr);
    memset(image.GetPixels(0), 0, image.SizeInBytes(0, 1));
    memset(image.GetPixels(1), 255, image.SizeInBytes(1, 1));

    const BE1::Color4 color = image.Sample2D(BE1::Vec2(0.5f, 0.5f), BE1::Image::SampleWrapMode::Clamp, BE1::Image::SampleWrapMode::Clamp, BE1::Image::SampleFilter::Bilinear, 1);
    VERIFY_IMAGE(std::fabs(color[0] - 1.0f) < 1e-6f);
}

static void TestImageArrayFlip() {
    const byte pixels[] = { 1, 2, 3, 4, 5, 6, 7, 8 };

    BE1::Image flipX;
    flipX.Create2DArray(2, 2, 2, 1, BE1::Image::Format::R8, BE1::Image::GammaSpace::Linear, pixels);
    flipX.FlipX();
    const byte expectedX[] = { 2, 1, 4, 3, 6, 5, 8, 7 };
    VERIFY_IMAGE(memcmp(flipX.GetPixels(), expectedX, sizeof(expectedX)) == 0);

    BE1::Image flipY;
    flipY.Create2DArray(2, 2, 2, 1, BE1::Image::Format::R8, BE1::Image::GammaSpace::Linear, pixels);
    flipY.FlipY();
    const byte expectedY[] = { 3, 4, 1, 2, 7, 8, 5, 6 };
    VERIFY_IMAGE(memcmp(flipY.GetPixels(), expectedY, sizeof(expectedY)) == 0);
}

static void TestImageResize() {
    const byte pixels[] = { 1, 2, 3, 4 };
    BE1::Image arrayImage;
    arrayImage.Create2DArray(2, 1, 2, 1, BE1::Image::Format::R8, BE1::Image::GammaSpace::Linear, pixels);

    BE1::Image sameSize;
    VERIFY_IMAGE(arrayImage.Resize(2, 1, BE1::Image::ResampleFilter::Nearest, sameSize));
    VERIFY_IMAGE(!sameSize.IsEmpty());
    VERIFY_IMAGE(sameSize.GetArraySize() == 2);
    VERIFY_IMAGE(memcmp(sameSize.GetPixels(), pixels, sizeof(pixels)) == 0);

    BE1::Image resizedArray;
    VERIFY_IMAGE(arrayImage.Resize(4, 1, BE1::Image::ResampleFilter::Nearest, resizedArray));
    const byte expectedArray[] = { 1, 1, 2, 2, 3, 3, 4, 4 };
    VERIFY_IMAGE(resizedArray.GetArraySize() == 2);
    VERIFY_IMAGE(memcmp(resizedArray.GetPixels(), expectedArray, sizeof(expectedArray)) == 0);

    const uint16_t r16Pixels[] = { 0x1234, 0xABCD };
    BE1::Image r16Image;
    r16Image.Create2D(2, 1, 1, BE1::Image::Format::R16, BE1::Image::GammaSpace::Linear, reinterpret_cast<const byte *>(r16Pixels));
    BE1::Image resizedR16;
    VERIFY_IMAGE(r16Image.Resize(4, 1, BE1::Image::ResampleFilter::Nearest, resizedR16));
    const uint16_t *resizedR16Pixels = reinterpret_cast<const uint16_t *>(resizedR16.GetPixels());
    VERIFY_IMAGE(resizedR16Pixels[0] == 0x1234 && resizedR16Pixels[1] == 0x1234);
    VERIFY_IMAGE(resizedR16Pixels[2] == 0xABCD && resizedR16Pixels[3] == 0xABCD);
}

static void TestImageGammaConversionAndMipRegeneration() {
    const byte rgba[] = { 64, 96, 128, 128 };
    BE1::Image source;
    source.Create2D(1, 1, 1, BE1::Image::Format::R8G8B8A8, BE1::Image::GammaSpace::sRGB, rgba);

    BE1::Image linear;
    VERIFY_IMAGE(source.ConvertFormat(BE1::Image::Format::R8G8B8A8, linear, BE1::Image::GammaSpace::Linear));
    VERIFY_IMAGE(linear.GetPixels()[3] == 128);

    byte basePixels[16];
    memset(basePixels, 80, sizeof(basePixels));
    BE1::Image oneMip;
    oneMip.Create2D(4, 4, 1, BE1::Image::Format::R8, BE1::Image::GammaSpace::Linear, basePixels);
    BE1::Image mipmapped;
    VERIFY_IMAGE(oneMip.ConvertFormat(BE1::Image::Format::R8, mipmapped, BE1::Image::GammaSpace::Linear, BE1::Image::MipmapGenerationMode::Mipmaps));
    VERIFY_IMAGE(mipmapped.NumMipmaps() == 3);
    VERIFY_IMAGE(mipmapped.GetPixels(1)[0] == 80 && mipmapped.GetPixels(2)[0] == 80);
}

static double ImageTestAlphaCoverage(const BE1::Image &image, int mip, int slice, float cutoff) {
    BE1::Image decoded;
    VERIFY_IMAGE(image.ConvertFormat(BE1::Image::Format::R32G32B32A32_FLOAT, decoded, BE1::Image::GammaSpace::Linear));
    const float *pixels = reinterpret_cast<const float *>(decoded.GetPixels(mip, slice));
    const uint64_t count = static_cast<uint64_t>(image.GetWidth(mip)) * image.GetHeight(mip) * image.GetDepth(mip);
    uint64_t covered = 0;
    for (uint64_t i = 0; i < count; i++) {
        covered += pixels[i * 4 + 3] >= cutoff;
    }
    return static_cast<double>(covered) / count;
}

static BE1::Image CreateImageTestAlphaMask() {
    // Four 2x2 blocks contain 3, 1, 0 and 0 opaque texels: the base coverage is 1/4.
    byte pixels[4 * 4 * 4];
    for (int i = 0; i < 16; i++) {
        const bool opaque = i == 0 || i == 1 || i == 2 || i == 4;
        pixels[i * 4 + 0] = opaque ? 240 : 5;
        pixels[i * 4 + 1] = opaque ? 40 : 7;
        pixels[i * 4 + 2] = opaque ? 20 : 255;
        pixels[i * 4 + 3] = opaque ? 255 : 0;
    }
    BE1::Image image;
    image.Create2D(4, 4, 1, BE1::Image::Format::R8G8B8A8, BE1::Image::GammaSpace::Linear, pixels);
    return image;
}

static void TestImageAlphaCoverage() {
    using Image = BE1::Image;
    const Image source = CreateImageTestAlphaMask();
    Image image;
    image.Create2D(4, 4, 3, source.GetFormat(), source.GetGammaSpace(), nullptr);
    VERIFY_IMAGE(image.CopyFrom(source, 0, 1));
    byte *storage = image.GetPixels();
    VERIFY_IMAGE(image.GenerateMipmaps(true, 0.8f));
    VERIFY_IMAGE(image.GetPixels() == storage);
    VERIFY_IMAGE(memcmp(image.GetPixels(), source.GetPixels(), source.SizeInBytes()) == 0);
    VERIFY_IMAGE(ImageTestAlphaCoverage(image, 1, 0, 0.8f) == 0.25);
    // Transparent blue must not contaminate the opaque red color.
    VERIFY_IMAGE(image.GetPixels(1)[0] == 240 && image.GetPixels(1)[1] == 40 && image.GetPixels(1)[2] == 20);
    // Mip 2 must use raw alpha averages (191 + 63) / 4, not the corrected mip 1.
    VERIFY_IMAGE(image.GetPixels(2)[3] == 63);
    const Image once = image;
    VERIFY_IMAGE(image.GenerateMipmaps(true, 0.8f));
    VERIFY_IMAGE(memcmp(once.GetPixels(), image.GetPixels(), image.SizeInBytes(0, 3)) == 0);

    Image lowCutoff;
    VERIFY_IMAGE(source.ConvertFormat(source.GetFormat(), lowCutoff, source.GetGammaSpace(), Image::MipmapGenerationMode::MipmapsWithAlphaCoverage, Image::CompressionQuality::Normal, 0.2f));
    VERIFY_IMAGE(ImageTestAlphaCoverage(lowCutoff, 1, 0, 0.2f) == 0.25);
    VERIFY_IMAGE(lowCutoff.GetPixels(1)[3] < image.GetPixels(1)[3]);
    Image inPlace = source;
    VERIFY_IMAGE(inPlace.ConvertFormatSelf(source.GetFormat(), source.GetGammaSpace(), Image::MipmapGenerationMode::MipmapsWithAlphaCoverage, Image::CompressionQuality::Normal, 0.8f));
    VERIFY_IMAGE(memcmp(inPlace.GetPixels(), image.GetPixels(), image.SizeInBytes(0, 3)) == 0);

    // The default cutoff is 0.5; ordinary mip generation still averages straight RGB and alpha.
    VERIFY_IMAGE(image.GenerateMipmaps(true));
    VERIFY_IMAGE(ImageTestAlphaCoverage(image, 1, 0, 0.5f) == 0.25);
    VERIFY_IMAGE(image.GenerateMipmaps(false));
    VERIFY_IMAGE(image.GetPixels(1)[0] == 181 && image.GetPixels(1)[3] == 191);
    VERIFY_IMAGE(ImageTestAlphaCoverage(image, 1, 0, 0.8f) == 0.0);

    // Gamma affects colors, never opacity or the measured coverage.
    for (Image::GammaSpace gamma : { Image::GammaSpace::sRGB, Image::GammaSpace::Pow22 }) {
        image.Create2D(4, 4, 3, source.GetFormat(), gamma, nullptr);
        VERIFY_IMAGE(image.CopyFrom(source, 0, 1));
        VERIFY_IMAGE(image.GenerateMipmaps(true, 0.8f));
        VERIFY_IMAGE(ImageTestAlphaCoverage(image, 1, 0, 0.8f) == 0.25);
        VERIFY_IMAGE(image.GetPixels(2)[3] == 63);
    }

    for (Image::Format format : { Image::Format::A8, Image::Format::L8A8, Image::Format::A8B8G8R8,
        Image::Format::B8G8R8A8, Image::Format::R16G16B16A16,
        Image::Format::R16G16B16A16_FLOAT, Image::Format::R32G32B32A32_FLOAT,
        Image::Format::A16_FLOAT, Image::Format::A32_FLOAT }) {
        Image converted;
        VERIFY_IMAGE(source.ConvertFormat(format, converted, Image::GammaSpace::Linear));
        for (float cutoff : { 0.2f, 0.8f, 1.0f }) {
            VERIFY_IMAGE(converted.ConvertFormatSelf(format, Image::GammaSpace::Linear, Image::MipmapGenerationMode::MipmapsWithAlphaCoverage, Image::CompressionQuality::Normal, cutoff));
            VERIFY_IMAGE(ImageTestAlphaCoverage(converted, 1, 0, cutoff) == 0.25);
            VERIFY_IMAGE(ImageTestAlphaCoverage(converted, 2, 0, cutoff) == 0.0);
        }
    }
    for (Image::Format format : { Image::Format::R4G4B4A4, Image::Format::BC3 }) {
        Image encoded, decoded;
        VERIFY_IMAGE(source.ConvertFormat(format, encoded));
        VERIFY_IMAGE(encoded.ConvertFormat(source.GetFormat(), decoded, Image::GammaSpace::Linear, Image::MipmapGenerationMode::MipmapsWithAlphaCoverage, Image::CompressionQuality::Normal, 0.8f));
        VERIFY_IMAGE(ImageTestAlphaCoverage(decoded, 1, 0, 0.8f) == 0.25);
    }
}

static void TestImageAlphaCoverageOptimality() {
    using Image = BE1::Image;
    Image raw;
    raw.Create2D(16, 16, 5, Image::Format::A8, Image::GammaSpace::Linear, nullptr);
    uint32_t random = 0x12345678u;
    for (int i = 0; i < 256; i++) {
        random = random * 1664525u + 1013904223u;
        raw.GetPixels()[i] = static_cast<byte>(random >> 24);
    }
    VERIFY_IMAGE(raw.GenerateMipmaps());
    for (float cutoff : { 0.0001f, 0.05f, 0.33f, 128.0f / 255.0f, 0.8f, 1.0f }) {
        Image corrected = raw;
        VERIFY_IMAGE(corrected.GenerateMipmaps(true, cutoff));
        const double target = ImageTestAlphaCoverage(raw, 0, 0, cutoff);
        for (int mip = 1; mip < raw.NumMipmaps(); mip++) {
            const int count = raw.GetWidth(mip) * raw.GetHeight(mip);
            // A uniform scale can only keep/remove whole groups of equal alpha. Enumerating
            // all raw alpha thresholds is an independent oracle for attainable texel coverage.
            double bestError = 1.0;
            for (int threshold = 1; threshold <= 256; threshold++) {
                int covered = 0;
                for (int i = 0; i < count; i++) {
                    covered += raw.GetPixels(mip)[i] >= threshold;
                }
                bestError = BE1::Min(bestError, std::fabs(static_cast<double>(covered) / count - target));
            }
            const double actualError = std::fabs(ImageTestAlphaCoverage(corrected, mip, 0, cutoff) - target);
            VERIFY_IMAGE(std::fabs(actualError - bestError) < 1e-12);
        }
    }
}

static void TestImageAlphaCoverageLayouts() {
    using Image = BE1::Image;
    const Image source = CreateImageTestAlphaMask();
    // A separate target is required for each array layer and cube face.
    for (bool cube : { false, true }) {
        Image image;
        if (cube) {
            image.CreateCube(4, 3, source.GetFormat(), source.GetGammaSpace(), nullptr);
        } else {
            image.Create2DArray(4, 4, 3, 3, source.GetFormat(), source.GetGammaSpace(), nullptr);
        }
        for (int slice = 0; slice < image.GetArraySize(); slice++) {
            memcpy(image.GetPixels(0, slice), source.GetPixels(), source.SizeInBytes());
            if (slice > 0) {
                for (int i = 0; i < 16; i++) {
                    image.GetPixels(0, slice)[i * 4 + 3] = slice & 1 ? 255 : 0;
                }
            }
        }
        VERIFY_IMAGE(image.GenerateMipmaps(true, 0.8f));
        VERIFY_IMAGE(ImageTestAlphaCoverage(image, 1, 0, 0.8f) == 0.25);
        for (int slice = 1; slice < image.GetArraySize(); slice++) {
            VERIFY_IMAGE(ImageTestAlphaCoverage(image, 1, slice, 0.8f) == (slice & 1 ? 1.0 : 0.0));
        }
    }
    Image volume;
    volume.Create3D(4, 2, 2, 3, Image::Format::A8, Image::GammaSpace::Linear, nullptr);
    const byte volumeAlpha[] = { 255,255,255,255, 255,255,0,0, 255,255,0,0, 0,0,0,0 };
    memcpy(volume.GetPixels(), volumeAlpha, sizeof(volumeAlpha));
    VERIFY_IMAGE(volume.GenerateMipmaps(true, 0.8f));
    VERIFY_IMAGE(ImageTestAlphaCoverage(volume, 1, 0, 0.8f) == 0.5);
    VERIFY_IMAGE(volume.GetPixels(2)[0] == 127);

    Image line;
    const byte lineAlpha[] = { 255,0,0,0 };
    line.Create2D(4, 1, 3, Image::Format::A8, Image::GammaSpace::Linear, nullptr);
    memcpy(line.GetPixels(), lineAlpha, sizeof(lineAlpha));
    VERIFY_IMAGE(line.GenerateMipmaps(true, 0.5f));
    // 1/4 cannot be represented by two or one texels; ties keep the unscaled mip.
    VERIFY_IMAGE(line.GetPixels(1)[0] == 127 && line.GetPixels(2)[0] == 63);

    byte guarded[12];
    memset(guarded, 255, sizeof(guarded));
    guarded[0] = guarded[11] = 0xCD;
    Image odd;
    odd.Init2DFromMemory(3, 3, 2, Image::Format::A8, Image::GammaSpace::Linear, guarded + 1);
    VERIFY_IMAGE(odd.GenerateMipmaps(true, 1.0f));
    VERIFY_IMAGE(guarded[0] == 0xCD && guarded[10] == 255 && guarded[11] == 0xCD);
}

static void TestImageAlphaCoverageValidation() {
    using Image = BE1::Image;
    Image image;
    image.Create2D(2, 2, 2, Image::Format::A8, Image::GammaSpace::Linear, nullptr);
    memset(image.GetPixels(), 128, image.SizeInBytes(0, 2));
    // Equality passes the shader's clip test, also at a representable UNorm boundary.
    VERIFY_IMAGE(image.GenerateMipmaps(true, 128.0f / 255.0f));
    VERIFY_IMAGE(image.GetPixels(1)[0] == 128);
    for (float cutoff : { -0.1f, 1.1f, std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN() }) {
        const Image before = image;
        VERIFY_IMAGE(!image.GenerateMipmaps(true, cutoff));
        VERIFY_IMAGE(memcmp(image.GetPixels(), before.GetPixels(), image.SizeInBytes(0, 2)) == 0);
    }
    VERIFY_IMAGE(image.GenerateMipmaps(true, 0.0f));
    VERIFY_IMAGE(image.GetPixels(1)[0] == 128);
    VERIFY_IMAGE(image.GenerateMipmaps(false, -1.0f));
    Image noAlpha;
    noAlpha.Create2D(2, 2, 2, Image::Format::R8, Image::GammaSpace::Linear, nullptr);
    memset(noAlpha.GetPixels(), 64, noAlpha.SizeInBytes(0, 2));
    VERIFY_IMAGE(noAlpha.GenerateMipmaps(true, -1.0f));
    VERIFY_IMAGE(noAlpha.GetPixels(1)[0] == 64);
    Image integer;
    integer.Create2D(2, 2, 2, Image::Format::R8G8B8A8_UINT, Image::GammaSpace::Linear, nullptr);
    memset(integer.GetPixels(), 128, integer.SizeInBytes(0, 2));
    const Image before = integer;
    VERIFY_IMAGE(!integer.GenerateMipmaps(true));
    VERIFY_IMAGE(memcmp(integer.GetPixels(), before.GetPixels(), integer.SizeInBytes(0, 2)) == 0);
    VERIFY_IMAGE(integer.GenerateMipmaps(false));

    // Invalid float opacity is sanitized only in the coverage path; mip 0 stays untouched.
    Image floating;
    floating.Create2D(2, 2, 2, Image::Format::A32_FLOAT, Image::GammaSpace::Linear, nullptr);
    float *alpha = reinterpret_cast<float *>(floating.GetPixels());
    alpha[0] = -1.0f;
    alpha[1] = std::numeric_limits<float>::quiet_NaN();
    alpha[2] = -std::numeric_limits<float>::infinity();
    alpha[3] = 0.0f;
    VERIFY_IMAGE(floating.GenerateMipmaps(true));
    VERIFY_IMAGE(*reinterpret_cast<const float *>(floating.GetPixels(1)) == 0.0f);
    VERIFY_IMAGE(alpha[0] == -1.0f && std::isnan(alpha[1]));
}

static void TestImageVolumeAtlasMipCoverage() {
    using Image = BE1::Image;
    const Image mask = CreateImageTestAlphaMask();
    Image atlas;
    atlas.Create2D(8, 4, 1, mask.GetFormat(), mask.GetGammaSpace(), nullptr);
    for (int y = 0; y < 4; y++) {
        for (int tile = 0; tile < 2; tile++) {
            memcpy(atlas.GetPixels() + (y * 8 + tile * 4) * 4, mask.GetPixels() + y * 4 * 4, 4 * 4);
        }
    }
    // Orientation must happen before filtering, with no mixing across atlas tile boundaries.
    for (Image::SliceLayout layout : { Image::SliceLayout::FrontToBack, Image::SliceLayout::BackToFront,
        Image::SliceLayout::TopToBottom, Image::SliceLayout::BottomToTop }) {
        Image covered, ordinary, baseOnly;
        VERIFY_IMAGE(covered.Create3DFromAtlas(atlas, 2, 1, Image::MipmapGenerationMode::MipmapsWithAlphaCoverage, layout, 0.8f));
        VERIFY_IMAGE(covered.Is3D() && covered.NumMipmaps() == 3);
        VERIFY_IMAGE(covered.HasMipAlphaCutoff() && covered.GetMipAlphaCutoff() == 0.8f);
        VERIFY_IMAGE(ImageTestAlphaCoverage(covered, 1, 0, 0.8f) == 0.25);
        VERIFY_IMAGE(ordinary.Create3DFromAtlas(atlas, 2, 1, Image::MipmapGenerationMode::Mipmaps, layout));
        VERIFY_IMAGE(!ordinary.HasMipAlphaCutoff());
        VERIFY_IMAGE(ImageTestAlphaCoverage(ordinary, 1, 0, 0.8f) == 0.0);
        VERIFY_IMAGE(memcmp(covered.GetPixels(), ordinary.GetPixels(), covered.SizeInBytes(0, 1)) == 0);
        VERIFY_IMAGE(baseOnly.Create3DFromAtlas(atlas, 2, 1, Image::MipmapGenerationMode::NoMipmaps, layout));
        VERIFY_IMAGE(baseOnly.NumMipmaps() == 1 && !baseOnly.HasMipAlphaCutoff());
    }
    Image unchanged = mask;
    VERIFY_IMAGE(!unchanged.Create3DFromAtlas(atlas, 2, 1, static_cast<Image::MipmapGenerationMode>(99)));
    VERIFY_IMAGE(unchanged.GetWidth() == mask.GetWidth());
    VERIFY_IMAGE(memcmp(unchanged.GetPixels(), mask.GetPixels(), mask.SizeInBytes()) == 0);
}

static void TestImageMipAlphaCutoffConversion() {
    using Image = BE1::Image;
    constexpr Image::MipmapGenerationMode coverage = Image::MipmapGenerationMode::MipmapsWithAlphaCoverage;
    const Image source = CreateImageTestAlphaMask();
    VERIFY_IMAGE(!source.HasMipAlphaCutoff() && source.GetMipAlphaCutoff() == 0.5f);

    Image generated;
    generated.Create2D(4, 4, 3, source.GetFormat(), source.GetGammaSpace(), nullptr);
    VERIFY_IMAGE(generated.CopyFrom(source, 0, 1));
    VERIFY_IMAGE(generated.GenerateMipmaps(true, 0.8f));
    VERIFY_IMAGE(generated.HasMipAlphaCutoff() && generated.GetMipAlphaCutoff() == 0.8f);

    Image inherited, explicitCutoff, overridden;
    VERIFY_IMAGE(generated.ConvertFormat(source.GetFormat(), inherited, source.GetGammaSpace(), coverage));
    VERIFY_IMAGE(generated.ConvertFormat(source.GetFormat(), explicitCutoff, source.GetGammaSpace(), coverage, Image::CompressionQuality::Normal, 0.8f));
    VERIFY_IMAGE(inherited.GetMipAlphaCutoff() == 0.8f);
    VERIFY_IMAGE(memcmp(inherited.GetPixels(), explicitCutoff.GetPixels(), inherited.SizeInBytes(0, 3)) == 0);
    // Explicit 0.5 must override 0.8, whereas an omitted argument must inherit it.
    VERIFY_IMAGE(generated.ConvertFormat(source.GetFormat(), overridden, source.GetGammaSpace(), coverage, Image::CompressionQuality::Normal, 0.5f));
    VERIFY_IMAGE(overridden.HasMipAlphaCutoff() && overridden.GetMipAlphaCutoff() == 0.5f);
    VERIFY_IMAGE(overridden.GetPixels(1)[3] != inherited.GetPixels(1)[3]);
    VERIFY_IMAGE(generated.GetMipAlphaCutoff() == 0.8f);

    Image fallback;
    VERIFY_IMAGE(source.ConvertFormat(source.GetFormat(), fallback, source.GetGammaSpace(), coverage));
    VERIFY_IMAGE(fallback.HasMipAlphaCutoff() && fallback.GetMipAlphaCutoff() == 0.5f);
    VERIFY_IMAGE(memcmp(fallback.GetPixels(), overridden.GetPixels(), fallback.SizeInBytes(0, 3)) == 0);

    // Cover direct channel conversion, float/gamma conversion, unpacking and compression.
    for (Image::Format format : { Image::Format::B8G8R8A8, Image::Format::R16G16B16A16_FLOAT,
        Image::Format::R4G4B4A4, Image::Format::BC3 }) {
        Image converted;
        VERIFY_IMAGE(generated.ConvertFormat(format, converted, Image::GammaSpace::sRGB));
        VERIFY_IMAGE(converted.HasMipAlphaCutoff() && converted.GetMipAlphaCutoff() == 0.8f);
        VERIFY_IMAGE(converted.ConvertFormat(source.GetFormat(), inherited, Image::GammaSpace::Linear, coverage));
        VERIFY_IMAGE(converted.ConvertFormat(source.GetFormat(), explicitCutoff, Image::GammaSpace::Linear, coverage, Image::CompressionQuality::Normal, 0.8f));
        VERIFY_IMAGE(inherited.HasMipAlphaCutoff() && inherited.GetMipAlphaCutoff() == 0.8f);
        VERIFY_IMAGE(memcmp(inherited.GetPixels(), explicitCutoff.GetPixels(), inherited.SizeInBytes(0, 3)) == 0);
    }
    Image direct;
    VERIFY_IMAGE(generated.ConvertFormat(Image::Format::B8G8R8A8, direct));
    VERIFY_IMAGE(direct.HasMipAlphaCutoff() && direct.GetMipAlphaCutoff() == 0.8f);
    // Explicit cutoffs are ignored if mipmaps are not regenerated, including the no-op path.
    VERIFY_IMAGE(generated.ConvertFormat(source.GetFormat(), direct, source.GetGammaSpace(), Image::MipmapGenerationMode::NoMipmaps, Image::CompressionQuality::Normal, 0.2f));
    VERIFY_IMAGE(direct.GetMipAlphaCutoff() == 0.8f);
    VERIFY_IMAGE(direct.ConvertFormatSelf(direct.GetFormat(), direct.GetGammaSpace(), coverage));
    VERIFY_IMAGE(direct.GetMipAlphaCutoff() == 0.8f);
    VERIFY_IMAGE(direct.ConvertFormatSelf(direct.GetFormat(), direct.GetGammaSpace(), coverage, Image::CompressionQuality::Normal, 0.5f));
    VERIFY_IMAGE(direct.GetMipAlphaCutoff() == 0.5f);

    Image dropped;
    VERIFY_IMAGE(generated.ConvertFormat(Image::Format::R8, dropped));
    VERIFY_IMAGE(!dropped.HasMipAlphaCutoff());
    VERIFY_IMAGE(generated.ConvertFormat(source.GetFormat(), dropped, source.GetGammaSpace(), Image::MipmapGenerationMode::Mipmaps));
    VERIFY_IMAGE(!dropped.HasMipAlphaCutoff() && dropped.GetMipAlphaCutoff() == 0.5f);
    const Image before = generated;
    VERIFY_IMAGE(!generated.ConvertFormatSelf(generated.GetFormat(), generated.GetGammaSpace(), coverage, Image::CompressionQuality::Normal, -0.1f));
    VERIFY_IMAGE(generated.GetMipAlphaCutoff() == 0.8f);
    VERIFY_IMAGE(memcmp(generated.GetPixels(), before.GetPixels(), generated.SizeInBytes(0, 3)) == 0);
}

static void TestImageMipAlphaCutoffLifetime() {
    using Image = BE1::Image;
    const Image base = CreateImageTestAlphaMask();
    Image generated;
    VERIFY_IMAGE(base.ConvertFormat(base.GetFormat(), generated, base.GetGammaSpace(), Image::MipmapGenerationMode::MipmapsWithAlphaCoverage, Image::CompressionQuality::Normal, 0.8f));
    Image copied(generated);
    VERIFY_IMAGE(copied.HasMipAlphaCutoff() && copied.GetMipAlphaCutoff() == 0.8f);
    Image assigned;
    assigned = copied;
    VERIFY_IMAGE(assigned.GetMipAlphaCutoff() == 0.8f);
    Image moved(std::move(copied));
    VERIFY_IMAGE(moved.GetMipAlphaCutoff() == 0.8f && !copied.HasMipAlphaCutoff());
    assigned = std::move(moved);
    VERIFY_IMAGE(assigned.GetMipAlphaCutoff() == 0.8f && !moved.HasMipAlphaCutoff());
    VERIFY_IMAGE(!assigned.GenerateMipmaps(true, -1.0f));
    VERIFY_IMAGE(assigned.GetMipAlphaCutoff() == 0.8f);
    VERIFY_IMAGE(assigned.GenerateMipmaps());
    VERIFY_IMAGE(!assigned.HasMipAlphaCutoff() && assigned.GetMipAlphaCutoff() == 0.5f);
    VERIFY_IMAGE(assigned.GenerateMipmaps(true, 0.0f));
    VERIFY_IMAGE(assigned.HasMipAlphaCutoff() && assigned.GetMipAlphaCutoff() == 0.0f);

    assigned = generated;
    VERIFY_IMAGE(assigned.CopyFrom(assigned, 1, 1));
    VERIFY_IMAGE(assigned.GetMipAlphaCutoff() == 0.8f);
    VERIFY_IMAGE(assigned.CopyFrom(base, 0, 1));
    VERIFY_IMAGE(!assigned.HasMipAlphaCutoff());
    VERIFY_IMAGE(assigned.CopyFrom(generated, 0, generated.NumMipmaps()));
    VERIFY_IMAGE(assigned.GetMipAlphaCutoff() == 0.8f);
    VERIFY_IMAGE(!assigned.Update2D(0, -1, 0, 1, 1, base.GetPixels()));
    VERIFY_IMAGE(assigned.HasMipAlphaCutoff());
    VERIFY_IMAGE(assigned.Update2D(0, 0, 0, 1, 1, base.GetPixels()));
    VERIFY_IMAGE(!assigned.HasMipAlphaCutoff());
    assigned = generated;
    assigned.FlipX().FlipY().AdjustBrightness(0.9f);
    VERIFY_IMAGE(assigned.GetMipAlphaCutoff() == 0.8f);
    assigned.SwapRedAlphaRGBA8888();
    VERIFY_IMAGE(!assigned.HasMipAlphaCutoff());
    VERIFY_IMAGE(generated.Resize(4, 4, Image::ResampleFilter::Bilinear, assigned));
    VERIFY_IMAGE(assigned.GetMipAlphaCutoff() == 0.8f);
    VERIFY_IMAGE(assigned.ResizeSelf(2, 2, Image::ResampleFilter::Bilinear));
    VERIFY_IMAGE(!assigned.HasMipAlphaCutoff());
    // A no-op on a single-level image must not record a reference that was never used.
    VERIFY_IMAGE(assigned.GenerateMipmaps(true, 0.8f));
    VERIFY_IMAGE(!assigned.HasMipAlphaCutoff());
    assigned = generated;
    assigned.Clear();
    VERIFY_IMAGE(!assigned.HasMipAlphaCutoff());
    assigned = generated;
    assigned.Create2D(4, 4, 1, base.GetFormat(), base.GetGammaSpace(), base.GetPixels());
    VERIFY_IMAGE(!assigned.HasMipAlphaCutoff());
    assigned = generated;
    assigned.Init2DFromMemory(4, 4, 1, base.GetFormat(), base.GetGammaSpace(), base.GetPixels());
    VERIFY_IMAGE(!assigned.HasMipAlphaCutoff());

    Image faces[] = { generated, generated, generated, generated, generated, generated };
    Image cube;
    VERIFY_IMAGE(cube.CreateCubeFrom6Faces(faces));
    VERIFY_IMAGE(cube.GetMipAlphaCutoff() == 0.8f);
    VERIFY_IMAGE(faces[2].GenerateMipmaps(true, 0.5f));
    VERIFY_IMAGE(cube.CreateCubeFrom6Faces(faces));
    VERIFY_IMAGE(!cube.HasMipAlphaCutoff());

    BE1::Str filename = BE1::fileSystem.GetBaseDir();
    filename.AppendPath(BE1::Str("btex_mip_cutoff_test_") + BE1::Guid::CreateGuid().ToString() + ".btex");
    VERIFY_IMAGE(generated.WriteBTEX(filename));
    VERIFY_IMAGE(generated.GetMipAlphaCutoff() == 0.8f);
    assigned = generated;
    VERIFY_IMAGE(assigned.Load(filename));
    VERIFY_IMAGE(!assigned.HasMipAlphaCutoff() && assigned.GetMipAlphaCutoff() == 0.5f);
    VERIFY_IMAGE(memcmp(assigned.GetPixels(), generated.GetPixels(), generated.SizeInBytes(0, 3)) == 0);
    assigned = generated;
    Image::MipRange range;
    VERIFY_IMAGE(assigned.LoadMipRange(filename, 1, 2, &range));
    VERIFY_IMAGE(!assigned.HasMipAlphaCutoff());
    VERIFY_IMAGE(BE1::fileSystem.RemoveFile(filename, false));
}

static void TestImageBTEXMipChain() {
    using Image = BE1::Image;
    BE1::Str filename = BE1::fileSystem.GetBaseDir();
    filename.AppendPath(BE1::Str("btex_mip_chain_test_") + BE1::Guid::CreateGuid().ToString() + ".btex");

    // A single mip and a partial chain are both final BTEX data, just like a complete chain.
    for (int mipCount = 1; mipCount <= 3; mipCount++) {
        Image source;
        const Image::Flag retainedFlags = Image::Flag::Volume;
        const uint32_t unusedBits = BIT(2) | BIT(3) | BIT(4) | BIT(5);
        source.Create3D(3, 5, 2, mipCount, Image::Format::R8G8B8A8, Image::GammaSpace::Linear, nullptr, retainedFlags | static_cast<Image::Flag>(unusedBits));
        for (int mip = 0; mip < mipCount; mip++) {
            memset(source.GetPixels(mip), 41 + mip, source.SizeInBytes(mip, 1));
        }
        VERIFY_IMAGE(source.WriteBTEX(filename));

        byte *data = nullptr;
        const size_t size = BE1::fileSystem.LoadFile(filename, true, reinterpret_cast<void **>(&data));
        VERIFY_IMAGE(data != nullptr && size > 32);
        uint32_t diskFlags;
        memcpy(&diskFlags, data + 12, sizeof(diskFlags));
        BE1::ByteOrder::LittleEndianToSystem(diskFlags);
        VERIFY_IMAGE(diskFlags == BIT(1));

        // Unsupported flag bits must be ignored without changing the payload.
        diskFlags |= unusedBits;
        BE1::ByteOrder::SystemToLittleEndian(diskFlags);
        memcpy(data + 12, &diskFlags, sizeof(diskFlags));
        BE1::File *fp = BE1::fileSystem.OpenFile(filename, BE1::File::Mode::Write);
        VERIFY_IMAGE(fp != nullptr);
        VERIFY_IMAGE(fp->Write(data, size));
        BE1::fileSystem.CloseFile(fp);
        BE1::fileSystem.FreeFile(data);

        Image loaded;
        VERIFY_IMAGE(loaded.Load(filename));
        VERIFY_IMAGE(loaded.GetFlags() == retainedFlags);
        VERIFY_IMAGE(loaded.GetFormat() == source.GetFormat());
        VERIFY_IMAGE(loaded.NumMipmaps() == mipCount);
        VERIFY_IMAGE(loaded.GetWidth() == 3 && loaded.GetHeight() == 5 && loaded.GetDepth() == 2);
        VERIFY_IMAGE(loaded.SizeInBytes(0, mipCount) == source.SizeInBytes(0, mipCount));
        VERIFY_IMAGE(memcmp(loaded.GetPixels(), source.GetPixels(), source.SizeInBytes(0, mipCount)) == 0);

        Image::MipRange range;
        VERIFY_IMAGE(loaded.LoadMipRange(filename, 0, mipCount, &range));
        VERIFY_IMAGE(loaded.GetFlags() == retainedFlags && loaded.NumMipmaps() == mipCount);
        VERIFY_IMAGE(range.originalMipLevels == mipCount && range.firstMip == 0);

        VERIFY_IMAGE(loaded.LoadMipRange(filename, mipCount - 1, 1, &range));
        VERIFY_IMAGE(loaded.GetFlags() == retainedFlags && loaded.NumMipmaps() == 1);
        VERIFY_IMAGE(range.firstMip == mipCount - 1 && range.originalMipLevels == mipCount);
        VERIFY_IMAGE(loaded.SizeInBytes() == source.SizeInBytes(mipCount - 1, 1));
        VERIFY_IMAGE(memcmp(loaded.GetPixels(), source.GetPixels(mipCount - 1), loaded.SizeInBytes()) == 0);

        VERIFY_IMAGE(loaded.LoadMipRangeForMaxDimension(filename, 1, &range));
        VERIFY_IMAGE(loaded.GetFlags() == retainedFlags && loaded.Is3D());
        VERIFY_IMAGE(range.firstMip == mipCount - 1 && loaded.NumMipmaps() == 1);
    }
    VERIFY_IMAGE(BE1::fileSystem.RemoveFile(filename, false));
}

#undef VERIFY_IMAGE

void Test::TestImage() {
    TestImageFormatSizes();
    TestImageMipAndSliceAddressing();
    TestImagePointerPreservation();
    TestImageOddMipGeneration();
    TestImageMipSampling();
    TestImageArrayFlip();
    TestImageResize();
    TestImageGammaConversionAndMipRegeneration();
    TestImageAlphaCoverage();
    TestImageAlphaCoverageOptimality();
    TestImageAlphaCoverageLayouts();
    TestImageAlphaCoverageValidation();
    TestImageVolumeAtlasMipCoverage();
    TestImageMipAlphaCutoffConversion();
    TestImageMipAlphaCutoffLifetime();
    TestImageBTEXMipChain();
}
