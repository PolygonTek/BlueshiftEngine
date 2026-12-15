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
#include "Math/Math.h"
#include "IO/FileSystem.h"
#include "Image/Image.h"
#include "libtiff/tiffio.h"

#include <cstdio>
#include <limits>
#include <memory>
#include <type_traits>

BE_NAMESPACE_BEGIN

// The input is borrowed from LoadFile. The output is a newly opened, single-page
// file, so libtiff only needs to seek back to patch the first directory offset.
struct TIFStream {
    const byte *data;
    File *file;
    toff_t size;
    toff_t offset = 0;
};

static tmsize_t TIFRead(thandle_t handle, void *buffer, tmsize_t count) {
    TIFStream &stream = *static_cast<TIFStream *>(handle);
    if (!stream.data || count < 0) {
        return -1;
    }

    const size_t bytes = Min(static_cast<size_t>(count), static_cast<size_t>(stream.size - stream.offset));
    memcpy(buffer, stream.data + stream.offset, bytes);
    stream.offset += bytes;
    return static_cast<tmsize_t>(bytes);
}

static tmsize_t TIFWrite(thandle_t handle, void *buffer, tmsize_t count) {
    TIFStream &stream = *static_cast<TIFStream *>(handle);
    if (!stream.file || count < 0 || static_cast<toff_t>(count) > INT32_MAX - stream.offset ||
        !stream.file->Write(buffer, static_cast<size_t>(count))) {
        return -1;
    }

    stream.offset += count;
    stream.size = Max(stream.size, stream.offset);
    return count;
}

static toff_t TIFSeek(thandle_t handle, toff_t offset, int origin) {
    TIFStream &stream = *static_cast<TIFStream *>(handle);
    if (origin == SEEK_CUR) {
        offset += stream.offset;
    } else if (origin == SEEK_END) {
        offset += stream.size;
    } else if (origin != SEEK_SET) {
        return static_cast<toff_t>(-1);
    }

    // File::Seek reports status, whereas libtiff expects the new absolute offset.
    if (stream.file) {
        if (offset > INT32_MAX || (offset != stream.offset && stream.file->Seek(static_cast<int64_t>(offset)) < 0)) {
            return static_cast<toff_t>(-1);
        }
    } else if (offset > stream.size) {
        return static_cast<toff_t>(-1);
    }
    stream.offset = offset;
    return offset;
}

static toff_t TIFSize(thandle_t handle) {
    return static_cast<TIFStream *>(handle)->size;
}

static int TIFMap(thandle_t handle, void **base, toff_t *size) {
    const TIFStream &stream = *static_cast<TIFStream *>(handle);
    // libtiff treats a read-only mapping as immutable and can decode directly from it.
    *base = const_cast<byte *>(stream.data);
    *size = stream.size;
    return stream.data != nullptr;
}

static int TIFLog(TIFF *tif, void *, const char *module, const char *format, va_list args) {
    char message[1024];
    vsnprintf(message, sizeof(message), format, args);
    BE_WARNLOG("TIFF: '%s' %s: %s\n", tif ? TIFFFileName(tif) : "", module ? module : "", message);
    return 1;
}

using TIFHandle = std::unique_ptr<TIFF, decltype(&TIFFClose)>;

static TIFHandle OpenTIF(const char *name, TIFStream &stream) {
    TIFFOpenOptions *options = TIFFOpenOptionsAlloc();
    if (!options) {
        return TIFHandle(nullptr, TIFFClose);
    }

    // Bound codec and directory allocations separately from the final image.
    TIFFOpenOptionsSetMaxCumulatedMemAlloc(options, 64 * 1024 * 1024);
    TIFFOpenOptionsSetErrorHandlerExtR(options, TIFLog, nullptr);
    TIFFOpenOptionsSetWarningHandlerExtR(options, TIFLog, nullptr);
    TIFF *tif = TIFFClientOpenExt(name, stream.file ? "w" : "r", &stream, TIFRead, TIFWrite, TIFSeek, [](thandle_t) { return 0; }, TIFSize, TIFMap, nullptr, options);
    TIFFOpenOptionsFree(options);
    return TIFHandle(tif, TIFFClose);
}

static Image::Format TIFPixelFormat(uint16_t samples, uint16_t bits, uint16_t type) {
    using Format = Image::Format;
    if (samples != 1 && samples != 3 && samples != 4) {
        return Format::Unknown;
    }
    if (type == SAMPLEFORMAT_UINT && bits == 8) {
        return samples == 1 ? Format::L8 : samples == 3 ? Format::R8G8B8 : Format::R8G8B8A8;
    }
    if (type == SAMPLEFORMAT_UINT && bits == 16) {
        return samples == 1 ? Format::R16 : samples == 3 ? Format::R16G16B16 : Format::R16G16B16A16;
    }
    if (type == SAMPLEFORMAT_IEEEFP && bits == 32) {
        return samples == 1 ? Format::R32_FLOAT : samples == 3 ? Format::R32G32B32_FLOAT : Format::R32G32B32A32_FLOAT;
    }
    return Format::Unknown;
}

template <typename T>
static void UnpremultiplyTIF(T *pixels, size_t count) {
    for (size_t i = 0; i < count; i++, pixels += 4) {
        const T alpha = pixels[3];
        if (alpha == 0) {
            pixels[0] = pixels[1] = pixels[2] = 0;
        } else if constexpr (std::is_same_v<T, float>) {
            for (int c = 0; c < 3; c++) {
                pixels[c] /= alpha;
            }
        } else {
            constexpr uint32_t maxValue = std::numeric_limits<T>::max();
            for (int c = 0; c < 3; c++) {
                pixels[c] = static_cast<T>(Min((pixels[c] * maxValue + alpha / 2) / alpha, maxValue));
            }
        }
    }
}

bool Image::LoadTIFFromMemory(const char *name, const byte *data, size_t size) {
    if (!data || size < 8 || size > static_cast<size_t>(TIFF_TMSIZE_T_MAX)) {
        return false;
    }

    name = name ? name : "<memory>";
    TIFStream stream { data, nullptr, size };
    TIFHandle handle = OpenTIF(name, stream);
    TIFF *tif = handle.get();
    if (!tif) {
        return false;
    }

    // The first directory describes the 2D image. Additional pages are not mip levels.
    uint32_t w, h, d, rowsPerStrip;
    uint16_t bits, samples, type, photo, planar, orientation, compression, extraCount;
    const uint16_t *extras = nullptr;
    if (!TIFFGetField(tif, TIFFTAG_IMAGEWIDTH, &w) ||
        !TIFFGetField(tif, TIFFTAG_IMAGELENGTH, &h) ||
        !TIFFGetField(tif, TIFFTAG_PHOTOMETRIC, &photo) ||
        !TIFFGetFieldDefaulted(tif, TIFFTAG_IMAGEDEPTH, &d) ||
        !TIFFGetFieldDefaulted(tif, TIFFTAG_ROWSPERSTRIP, &rowsPerStrip) ||
        !TIFFGetFieldDefaulted(tif, TIFFTAG_BITSPERSAMPLE, &bits) ||
        !TIFFGetFieldDefaulted(tif, TIFFTAG_SAMPLESPERPIXEL, &samples) ||
        !TIFFGetFieldDefaulted(tif, TIFFTAG_SAMPLEFORMAT, &type) ||
        !TIFFGetFieldDefaulted(tif, TIFFTAG_PLANARCONFIG, &planar) ||
        !TIFFGetFieldDefaulted(tif, TIFFTAG_ORIENTATION, &orientation) ||
        !TIFFGetFieldDefaulted(tif, TIFFTAG_COMPRESSION, &compression) ||
        !TIFFGetFieldDefaulted(tif, TIFFTAG_EXTRASAMPLES, &extraCount, &extras)) {
        BE_WARNLOG("Image::LoadTIFFromMemory: missing TIFF tags in '%s'\n", name);
        return false;
    }

    if (TIFFIsTiled(tif) || d != 1 || planar != PLANARCONFIG_CONTIG ||
        (orientation != ORIENTATION_TOPLEFT && orientation != ORIENTATION_BOTLEFT) ||
        !TIFFIsCODECConfigured(compression)) {
        BE_WARNLOG("Image::LoadTIFFromMemory: unsupported layout or compression in '%s'\n", name);
        return false;
    }

    const Format dstFormat = TIFPixelFormat(samples, bits, type);
    if (dstFormat == Format::Unknown || photo != (samples == 1 ? PHOTOMETRIC_MINISBLACK : PHOTOMETRIC_RGB) ||
        (extraCount && (samples != 4 || extraCount != 1 || !extras || extras[0] > EXTRASAMPLE_UNASSALPHA))) {
        BE_WARNLOG("Image::LoadTIFFromMemory: unsupported pixel format in '%s'\n", name);
        return false;
    }

    const uint64_t pitch = static_cast<uint64_t>(w) * BytesPerPixel(dstFormat);
    if (!w || !h || pitch > INT32_MAX / h || TIFFScanlineSize64(tif) != pitch || !rowsPerStrip ||
        TIFFNumberOfStrips(tif) != 1 + (h - 1) / rowsPerStrip) {
        BE_WARNLOG("Image::LoadTIFFromMemory: invalid image or strip size in '%s'\n", name);
        return false;
    }

    // Keep the stored values intact. Data textures can override the default gamma space.
    Image decoded;
    decoded.Create2D(w, h, 1, dstFormat, bits == 8 ? GammaSpace::sRGB : GammaSpace::Linear, nullptr);
    if (!decoded.pic) {
        return false;
    }

    if (orientation == ORIENTATION_TOPLEFT) {
        for (uint32_t strip = 0, row = 0; row < h; strip++) {
            const uint32_t rows = Min(rowsPerStrip, h - row);
            const tmsize_t bytes = static_cast<tmsize_t>(pitch * rows);
            if (TIFFReadEncodedStrip(tif, strip, decoded.pic + row * pitch, bytes) != bytes) {
                return false;
            }
            row += rows;
        }
    } else {
        // Decode compressed rows in file order, reversing only the destination addresses.
        for (uint32_t row = 0; row < h; row++) {
            if (TIFFReadScanline(tif, decoded.pic + (h - 1 - row) * pitch, row, 0) != 1) {
                return false;
            }
        }
    }

    // Unspecified fourth channels are preserved verbatim, just like straight alpha.
    if (extraCount && extras[0] == EXTRASAMPLE_ASSOCALPHA) {
        const size_t count = static_cast<size_t>(w) * h;
        if (bits == 8) {
            UnpremultiplyTIF(decoded.pic, count);
        } else if (bits == 16) {
            UnpremultiplyTIF(reinterpret_cast<uint16_t *>(decoded.pic), count);
        } else {
            UnpremultiplyTIF(reinterpret_cast<float *>(decoded.pic), count);
        }
    }

    *this = std::move(decoded);
    return true;
}

bool Image::WriteTIF(File *fp) const {
    TIFStream stream { nullptr, fp, 0 };
    TIFHandle handle = OpenTIF(fp->GetFilename(), stream);
    TIFF *tif = handle.get();
    if (!tif) {
        return false;
    }

    const int samples = NumComponents();
    const int bits = BytesPerPixel() * 8 / samples;
    const int type = IsFloatFormat() ? SAMPLEFORMAT_IEEEFP : SAMPLEFORMAT_UINT;
    const uint32_t pitch = width * BytesPerPixel();
    // Bound the predictor scratch buffer while amortizing Deflate setup on large images.
    const uint32_t rowsPerStrip = Min(static_cast<uint32_t>(height), Max(1u, (256u * 1024u) / pitch));
    uint16_t alpha = EXTRASAMPLE_UNASSALPHA;
    if (!TIFFSetField(tif, TIFFTAG_IMAGEWIDTH, static_cast<uint32_t>(width)) ||
        !TIFFSetField(tif, TIFFTAG_IMAGELENGTH, static_cast<uint32_t>(height)) ||
        !TIFFSetField(tif, TIFFTAG_SAMPLESPERPIXEL, samples) ||
        !TIFFSetField(tif, TIFFTAG_BITSPERSAMPLE, bits) ||
        !TIFFSetField(tif, TIFFTAG_SAMPLEFORMAT, type) ||
        !TIFFSetField(tif, TIFFTAG_PHOTOMETRIC, samples == 1 ? PHOTOMETRIC_MINISBLACK : PHOTOMETRIC_RGB) ||
        !TIFFSetField(tif, TIFFTAG_PLANARCONFIG, PLANARCONFIG_CONTIG) ||
        !TIFFSetField(tif, TIFFTAG_ORIENTATION, ORIENTATION_TOPLEFT) ||
        !TIFFSetField(tif, TIFFTAG_ROWSPERSTRIP, rowsPerStrip) ||
        !TIFFSetField(tif, TIFFTAG_COMPRESSION, COMPRESSION_ADOBE_DEFLATE) ||
        (type == SAMPLEFORMAT_UINT && !TIFFSetField(tif, TIFFTAG_PREDICTOR, PREDICTOR_HORIZONTAL)) ||
        (samples == 4 && !TIFFSetField(tif, TIFFTAG_EXTRASAMPLES, 1, &alpha))) {
        return false;
    }

    // Native byte order avoids an in-place byte swap. The strip predictor uses its own copy.
    const uint32_t h = static_cast<uint32_t>(height);
    for (uint32_t strip = 0, row = 0; row < h; strip++) {
        const uint32_t rows = Min(rowsPerStrip, h - row);
        const tmsize_t bytes = pitch * rows;
        if (TIFFWriteEncodedStrip(tif, strip, pic + row * pitch, bytes) != bytes) {
            return false;
        }
        row += rows;
    }

    // TIFFClose has no return value. Surface directory and buffered write errors here.
    return TIFFFlush(tif) == 1;
}

bool Image::WriteTIF(const char *filename) const {
    if (!filename || !filename[0] || !pic || width <= 0 || height <= 0 ||
        depth != 1 || arraySize != 1 || Is3D() || IsCubeMap() || format == Format::Unknown ||
        IsDepthFormat() || IsDepthStencilFormat()) {
        return false;
    }

    const uint16_t samples = HasAlpha() ? 4 : NumComponents() == 1 ? 1 : 3;
    const uint16_t bits = !NeedFloatConversion() ? 8 : IsUNormFormat(format) ? 16 : 32;
    Format dstFormat = TIFPixelFormat(samples, bits, bits == 32 ? SAMPLEFORMAT_IEEEFP : SAMPLEFORMAT_UINT);
    // A decompressed single-channel texture (e.g. BC4) stores its value only in R.
    // Converting that to luminance would apply RGB weights and darken the image.
    if (dstFormat == Format::L8 && format != Format::L8) {
        dstFormat = Format::R8;
    }
    if (static_cast<uint64_t>(width) * BytesPerPixel(dstFormat) > INT32_MAX / height) {
        return false;
    }

    // L32_FLOAT has the same storage as R32_FLOAT.
    // Convert only the base mip and finish validation before truncating the output file.
    Image converted;
    const Image *src = this;
    if (format != dstFormat && format != Format::L32_FLOAT) {
        Image base;
        base.Init2DFromMemory(width, height, 1, format, gammaSpace, pic);
        if (!base.ConvertFormat(dstFormat, converted, gammaSpace)) {
            return false;
        }
        src = &converted;
    }

    File *fp = fileSystem.OpenFile(filename, File::Mode::Write);
    if (!fp) {
        BE_WARNLOG("Image::WriteTIF: failed to open file '%s' for writing\n", filename);
        return false;
    }

    const bool written = src->WriteTIF(fp);

    fileSystem.CloseFile(fp);
    return written;
}

BE_NAMESPACE_END
