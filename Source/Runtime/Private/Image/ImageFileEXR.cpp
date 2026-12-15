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
#include "Core/Heap.h"
#include "Math/Math.h"
#include "IO/FileSystem.h"
#include "Image/Image.h"
#include "ImageInternal.h"
#include "zlib/zlib.h"
#include <memory>

#define TINYEXR_USE_MINIZ 0
#define TINYEXR_IMPLEMENTATION
#include "tinyexr/tinyexr.h"

BE_NAMESPACE_BEGIN

struct EXRScopedData {
    EXRScopedData() {
        InitEXRHeader(&header);
        InitEXRImage(&image);
    }

    ~EXRScopedData() {
        FreeEXRImage(&image);
        FreeEXRHeader(&header);
    }

    EXRHeader header;
    EXRImage image;
};

static void WarnEXRError(const char *name, const char *message, const char *err) {
    if (err) {
        BE_WARNLOG("Image::LoadEXRFromMemory: %s %s (%s)\n", message, name, err);
        FreeEXRErrorMessage(err);
    } else {
        BE_WARNLOG("Image::LoadEXRFromMemory: %s %s\n", message, name);
    }
}

static bool IsExactChannelName(const char *name, const char *channelName) {
    return !strcmp(name, channelName);
}

static bool IsLayeredChannelName(const char *name, const char *channelName) {
    const size_t nameLength = strlen(name);
    const size_t channelNameLength = strlen(channelName);

    return nameLength > channelNameLength &&
        name[nameLength - channelNameLength - 1] == '.' &&
        !strcmp(name + nameLength - channelNameLength, channelName);
}

static int FindEXRChannel(const EXRHeader &header, const char *channelName) {
    for (int i = 0; i < header.num_channels; i++) {
        if (IsExactChannelName(header.channels[i].name, channelName)) {
            return i;
        }
    }

    for (int i = 0; i < header.num_channels; i++) {
        if (IsLayeredChannelName(header.channels[i].name, channelName)) {
            return i;
        }
    }

    return -1;
}

static bool IsSupportedEXRPixelType(int pixelType) {
    return pixelType == TINYEXR_PIXELTYPE_HALF ||
        pixelType == TINYEXR_PIXELTYPE_FLOAT ||
        pixelType == TINYEXR_PIXELTYPE_UINT;
}

static bool NeedsFloat32Output(const EXRHeader &header, int redIndex, int greenIndex, int blueIndex, int alphaIndex, bool hasAlpha) {
    return header.pixel_types[redIndex] != TINYEXR_PIXELTYPE_HALF ||
        header.pixel_types[greenIndex] != TINYEXR_PIXELTYPE_HALF ||
        header.pixel_types[blueIndex] != TINYEXR_PIXELTYPE_HALF ||
        (hasAlpha && header.pixel_types[alphaIndex] != TINYEXR_PIXELTYPE_HALF);
}

static float ReadEXRChannelAsFloat(const EXRHeader &header, unsigned char **src, int channelIndex, int pixelIndex) {
    switch (header.pixel_types[channelIndex]) {
    case TINYEXR_PIXELTYPE_HALF:
        return F16Converter::ToF32(reinterpret_cast<const float16_t *>(src[channelIndex])[pixelIndex]);
    case TINYEXR_PIXELTYPE_FLOAT:
        return reinterpret_cast<const float *>(src[channelIndex])[pixelIndex];
    case TINYEXR_PIXELTYPE_UINT:
        return static_cast<float>(reinterpret_cast<const uint32_t *>(src[channelIndex])[pixelIndex]);
    default:
        return 0.0f;
    }
}

static float16_t ReadEXRChannelAsHalf(const EXRHeader &header, unsigned char **src, int channelIndex, int pixelIndex) {
    if (header.pixel_types[channelIndex] == TINYEXR_PIXELTYPE_HALF) {
        return reinterpret_cast<const float16_t *>(src[channelIndex])[pixelIndex];
    }

    return F16Converter::FromF32(ReadEXRChannelAsFloat(header, src, channelIndex, pixelIndex));
}

static void WriteEXRPixelAsHalf(float16_t *dst, const EXRHeader &header, unsigned char **src, int pixelIndex, int redIndex, int greenIndex, int blueIndex, int alphaIndex, bool hasAlpha) {
    dst[0] = ReadEXRChannelAsHalf(header, src, redIndex, pixelIndex);
    dst[1] = ReadEXRChannelAsHalf(header, src, greenIndex, pixelIndex);
    dst[2] = ReadEXRChannelAsHalf(header, src, blueIndex, pixelIndex);

    if (hasAlpha) {
        dst[3] = alphaIndex >= 0 ? ReadEXRChannelAsHalf(header, src, alphaIndex, pixelIndex) : F16Converter::FromF32(1.0f);
    }
}

static void WriteEXRPixelAsFloat(float *dst, const EXRHeader &header, unsigned char **src, int pixelIndex, int redIndex, int greenIndex, int blueIndex, int alphaIndex, bool hasAlpha) {
    dst[0] = ReadEXRChannelAsFloat(header, src, redIndex, pixelIndex);
    dst[1] = ReadEXRChannelAsFloat(header, src, greenIndex, pixelIndex);
    dst[2] = ReadEXRChannelAsFloat(header, src, blueIndex, pixelIndex);

    if (hasAlpha) {
        dst[3] = alphaIndex >= 0 ? ReadEXRChannelAsFloat(header, src, alphaIndex, pixelIndex) : 1.0f;
    }
}

static bool CopyScanlineEXRImage(byte *dst, bool useFloat32, const EXRHeader &header, const EXRImage &image, int redIndex, int greenIndex, int blueIndex, int alphaIndex, bool hasAlpha) {
    if (!image.images) {
        return false;
    }

    const int numComponents = hasAlpha ? 4 : 3;
    const size_t pixelCount = static_cast<size_t>(image.width) * image.height;

    if (useFloat32) {
        float *dstFloat = reinterpret_cast<float *>(dst);
        for (size_t i = 0; i < pixelCount; i++) {
            WriteEXRPixelAsFloat(dstFloat + i * numComponents, header, image.images, static_cast<int>(i), redIndex, greenIndex, blueIndex, alphaIndex, hasAlpha);
        }
    } else {
        float16_t *dstHalf = reinterpret_cast<float16_t *>(dst);
        for (size_t i = 0; i < pixelCount; i++) {
            WriteEXRPixelAsHalf(dstHalf + i * numComponents, header, image.images, static_cast<int>(i), redIndex, greenIndex, blueIndex, alphaIndex, hasAlpha);
        }
    }

    return true;
}

static bool CopyTiledEXRImage(byte *dst, bool useFloat32, const EXRHeader &header, const EXRImage &image, int redIndex, int greenIndex, int blueIndex, int alphaIndex, bool hasAlpha) {
    if (!image.tiles || header.tile_size_x <= 0 || header.tile_size_y <= 0) {
        return false;
    }

    const int numComponents = hasAlpha ? 4 : 3;
    float *dstFloat = reinterpret_cast<float *>(dst);
    float16_t *dstHalf = reinterpret_cast<float16_t *>(dst);

    for (int tileIndex = 0; tileIndex < image.num_tiles; tileIndex++) {
        const EXRTile &tile = image.tiles[tileIndex];
        if (!tile.images) {
            return false;
        }

        for (int y = 0; y < tile.height; y++) {
            const int dstY = tile.offset_y * header.tile_size_y + y;
            if (dstY < 0 || dstY >= image.height) {
                continue;
            }

            for (int x = 0; x < tile.width; x++) {
                const int dstX = tile.offset_x * header.tile_size_x + x;
                if (dstX < 0 || dstX >= image.width) {
                    continue;
                }

                const int srcIndex = y * header.tile_size_x + x;
                const size_t dstIndex = (static_cast<size_t>(dstY) * image.width + dstX) * numComponents;
                if (useFloat32) {
                    WriteEXRPixelAsFloat(dstFloat + dstIndex, header, tile.images, srcIndex, redIndex, greenIndex, blueIndex, alphaIndex, hasAlpha);
                } else {
                    WriteEXRPixelAsHalf(dstHalf + dstIndex, header, tile.images, srcIndex, redIndex, greenIndex, blueIndex, alphaIndex, hasAlpha);
                }
            }
        }
    }

    return true;
}

bool Image::LoadEXRFromMemory(const char *name, const byte *data, size_t size) {
    if (!data || !size) {
        return false;
    }

    const char *err = nullptr;
    EXRVersion version;
    int ret = ParseEXRVersionFromMemory(&version, data, size);
    if (ret != TINYEXR_SUCCESS) {
        WarnEXRError(name, "bad EXR version", err);
        return false;
    }

    if (version.multipart || version.non_image) {
        BE_WARNLOG("Image::LoadEXRFromMemory: unsupported multipart/deep EXR %s\n", name);
        return false;
    }

    EXRScopedData exr;
    ret = ParseEXRHeaderFromMemory(&exr.header, &version, data, size, &err);
    if (ret != TINYEXR_SUCCESS) {
        WarnEXRError(name, "bad EXR header", err);
        return false;
    }

    int redIndex = FindEXRChannel(exr.header, "R");
    int greenIndex = FindEXRChannel(exr.header, "G");
    int blueIndex = FindEXRChannel(exr.header, "B");
    const int alphaIndex = FindEXRChannel(exr.header, "A");

    if (redIndex < 0 || greenIndex < 0 || blueIndex < 0) {
        if (exr.header.num_channels != 1) {
            BE_WARNLOG("Image::LoadEXRFromMemory: RGB channels not found %s\n", name);
            return false;
        }

        redIndex = greenIndex = blueIndex = 0;
    }

    if (!IsSupportedEXRPixelType(exr.header.pixel_types[redIndex]) ||
        !IsSupportedEXRPixelType(exr.header.pixel_types[greenIndex]) ||
        !IsSupportedEXRPixelType(exr.header.pixel_types[blueIndex]) ||
        (alphaIndex >= 0 && !IsSupportedEXRPixelType(exr.header.pixel_types[alphaIndex]))) {
        BE_WARNLOG("Image::LoadEXRFromMemory: unsupported pixel type %s\n", name);
        return false;
    }

    ret = LoadEXRImageFromMemory(&exr.image, &exr.header, data, size, &err);
    if (ret != TINYEXR_SUCCESS) {
        WarnEXRError(name, "failed to load EXR image", err);
        return false;
    }

    if (exr.image.width <= 0 || exr.image.height <= 0) {
        BE_WARNLOG("Image::LoadEXRFromMemory: bad image size %s\n", name);
        return false;
    }

    const bool hasAlpha = alphaIndex >= 0;
    const bool useFloat32 = NeedsFloat32Output(exr.header, redIndex, greenIndex, blueIndex, alphaIndex, hasAlpha);
    const Format dstFormat = useFloat32 ?
        (hasAlpha ? Format::R32G32B32A32_FLOAT : Format::R32G32B32_FLOAT) :
        (hasAlpha ? Format::R16G16B16A16_FLOAT : Format::R16G16B16_FLOAT);
    const uint64_t dstSize = MemRequired(exr.image.width, exr.image.height, 1, 1, 1, dstFormat);
    if (dstSize > INT_MAX) {
        BE_WARNLOG("Image::LoadEXRFromMemory: image is too large %s\n", name);
        return false;
    }

    Create2D(exr.image.width, exr.image.height, 1, dstFormat, GammaSpace::Linear, nullptr);

    const bool copied = exr.header.tiled ?
        CopyTiledEXRImage(pic, useFloat32, exr.header, exr.image, redIndex, greenIndex, blueIndex, alphaIndex, hasAlpha) :
        CopyScanlineEXRImage(pic, useFloat32, exr.header, exr.image, redIndex, greenIndex, blueIndex, alphaIndex, hasAlpha);

    if (!copied) {
        Clear();
        BE_WARNLOG("Image::LoadEXRFromMemory: failed to copy EXR pixels %s\n", name);
        return false;
    }

    return true;
}

template <typename T, int NumChannels>
static void SplitEXRChannels(const byte *pixels, byte *planes, size_t pixelCount) {
    const T *src = reinterpret_cast<const T *>(pixels);
    T *dst = reinterpret_cast<T *>(planes);

    // EXR scanlines store channels in alphabetical order (BGR or ABGR).
    for (size_t i = 0; i < pixelCount; i++) {
        for (int c = 0; c < NumChannels; c++) {
            dst[(NumChannels - 1 - c) * pixelCount + i] = *src++;
        }
    }
}

static Image::Format EXRPixelFormat(int numChannels, bool useHalf) {
    if (numChannels == 1) {
        return useHalf ? Image::Format::R16_FLOAT : Image::Format::R32_FLOAT;
    }
    if (numChannels == 3) {
        return useHalf ? Image::Format::R16G16B16_FLOAT : Image::Format::R32G32B32_FLOAT;
    }
    return useHalf ? Image::Format::R16G16B16A16_FLOAT : Image::Format::R32G32B32A32_FLOAT;
}

bool Image::WriteEXR(const char *filename) const {
    if (!filename || !filename[0] || !pic || width <= 0 || height <= 0 ||
        depth != 1 || arraySize != 1 || Is3D() || IsCubeMap() || format == Format::Unknown || IsDepthStencilFormat()) {
        return false;
    }

    const bool isDepth = IsDepthFormat();
    const bool useHalf = !isDepth && !IsCompressed() && IsHalfFormat();
    const bool hasAlpha = HasAlpha() || format == Format::BC7;
    const int numChannels = hasAlpha ? 4 : NumComponents() == 1 ? 1 : 3;
    const int sampleSize = useHalf ? sizeof(float16_t) : sizeof(float);
    // The loader expands single-channel images to RGB.
    if (static_cast<uint64_t>(width) * height > INT_MAX / ((hasAlpha ? 4 : 3) * sampleSize)) {
        return false;
    }

    const Format dstFormat = EXRPixelFormat(numChannels, useHalf);
    const GammaSpace srcGamma = isDepth || gammaSpace == GammaSpace::DontCare ? GammaSpace::Linear : gammaSpace;
    Image converted;
    byte *pixels = pic;
    // Luminance and depth floats already have the same layout as a single R channel.
    if (srcGamma != GammaSpace::Linear || (format != dstFormat && format != Format::L16_FLOAT && format != Format::L32_FLOAT && format != Format::D32_FLOAT)) {
        Image base;
        base.Init2DFromMemory(width, height, 1, format, srcGamma, pic);
        if (!base.ConvertFormat(dstFormat, converted, GammaSpace::Linear)) {
            return false;
        }

        pixels = converted.GetPixels();
    }

    const size_t pixelCount = static_cast<size_t>(width) * height;
    const size_t planeSize = pixelCount * sampleSize;
    byte *planar = nullptr;
    if (numChannels > 1) {
        planar = static_cast<byte *>(Mem_Alloc(planeSize * numChannels));
        if (!planar) {
            return false;
        }

        if (useHalf) {
            if (hasAlpha) {
                SplitEXRChannels<float16_t, 4>(pixels, planar, pixelCount);
            } else {
                SplitEXRChannels<float16_t, 3>(pixels, planar, pixelCount);
            }
        } else {
            if (hasAlpha) {
                SplitEXRChannels<float, 4>(pixels, planar, pixelCount);
            } else {
                SplitEXRChannels<float, 3>(pixels, planar, pixelCount);
            }
        }
        converted.Clear();
        pixels = planar;
    }

    // TinyEXR borrows the channel descriptors and planes for the duration of the call.
    const char *names = isDepth ? "Z" : numChannels == 1 ? "Y" : hasAlpha ? "ABGR" : "BGR";
    EXRChannelInfo channels[4] = {};
    int pixelTypes[4];
    byte *planes[4];
    for (int c = 0; c < numChannels; c++) {
        channels[c].name[0] = names[c];
        pixelTypes[c] = useHalf ? TINYEXR_PIXELTYPE_HALF : TINYEXR_PIXELTYPE_FLOAT;
        planes[c] = pixels + c * planeSize;
    }

    EXRHeader header;
    InitEXRHeader(&header);
    header.num_channels = numChannels;
    header.channels = channels;
    header.pixel_types = pixelTypes;
    header.requested_pixel_types = pixelTypes;
    header.compression_type = TINYEXR_COMPRESSIONTYPE_ZIP;

    EXRImage image;
    InitEXRImage(&image);
    image.width = width;
    image.height = height;
    image.num_channels = numChannels;
    image.images = planes;

    byte *encoded = nullptr;
    const char *err = nullptr;
    const size_t size = SaveEXRImageToMemory(&image, &header, &encoded, &err);
    Mem_Free(planar);
    std::unique_ptr<byte, decltype(&free)> buffer(encoded, &free);
    if (!encoded || !size || err) {
        BE_WARNLOG("Image::WriteEXR: failed to encode '%s' (%s)\n", filename, err ? err : "unknown error");
        FreeEXRErrorMessage(err);
        return false;
    }

    File *fp = fileSystem.OpenFile(filename, File::Mode::Write);
    if (!fp) {
        BE_WARNLOG("Image::WriteEXR: failed to open file '%s' for writing\n", filename);
        return false;
    }

    const bool written = fp->Write(buffer.get(), size);
    fileSystem.CloseFile(fp);
    return written;
}

BE_NAMESPACE_END
