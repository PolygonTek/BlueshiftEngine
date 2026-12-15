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
#include "Core/ByteOrder.h"
#include "Math/Math.h"
#include "IO/FileSystem.h"
#include "Image/Image.h"
#define Z_SOLO
#include "libpng/png.h"

BE_NAMESPACE_BEGIN

struct PNGReadContext {
    const byte *current;
    size_t remaining;
};

static void PNGCBAPI png_read_error(png_structp png, png_const_charp message) {
    const char *name = static_cast<const char *>(png_get_error_ptr(png));
    BE_WARNLOG("Image::LoadPNGFromMemory: '%s': %s\n", name ? name : "<memory>", message);
    png_longjmp(png, 1);
}

static void PNGCBAPI png_read_data(png_structp png, png_bytep data, png_size_t length) {
    PNGReadContext *ctx = static_cast<PNGReadContext *>(png_get_io_ptr(png));
    if (length > ctx->remaining) {
        png_error(png, "Truncated PNG data");
    }
    memcpy(data, ctx->current, length);
    ctx->current += length;
    ctx->remaining -= length;
}

static Image::Format PNGPixelFormat(int colorType, int bitDepth) {
    using Format = Image::Format;
    if (bitDepth != 8 && bitDepth != 16) {
        return Format::Unknown;
    }

    switch (colorType) {
    case PNG_COLOR_TYPE_GRAY:       return bitDepth == 16 ? Format::L16 : Format::L8;
    case PNG_COLOR_TYPE_GRAY_ALPHA: return bitDepth == 16 ? Format::L16A16 : Format::L8A8;
    case PNG_COLOR_TYPE_RGB:        return bitDepth == 16 ? Format::R16G16B16 : Format::R8G8B8;
    case PNG_COLOR_TYPE_RGBA:       return bitDepth == 16 ? Format::R16G16B16A16 : Format::R8G8B8A8;
    default:                        return Format::Unknown;
    }
}

static constexpr png_fixed_point PNGGammaPow22 = 45455; // 1 / 2.2 in PNG fixed point.

static Image::GammaSpace PNGGammaSpace(png_structp png, png_infop info, int bitDepth) {
    using GammaSpace = Image::GammaSpace;
    if (png_get_valid(png, info, PNG_INFO_sRGB)) {
        return GammaSpace::sRGB;
    }

    png_fixed_point gamma;
    if (png_get_gAMA_fixed(png, info, &gamma)) {
        if (gamma == PNG_GAMMA_LINEAR) {
            return GammaSpace::Linear;
        }
        if (gamma == PNGGammaPow22 || gamma == PNGGammaPow22 - 1) {
            return GammaSpace::Pow22;
        }
    }

    // Keep untagged 16-bit data textures linear, as in the TIFF loader.
    return bitDepth == 16 ? GammaSpace::Linear : GammaSpace::sRGB;
}

bool Image::LoadPNGFromMemory(const char *name, const byte *data, size_t size) {
    if (!data || !size) {
        BE_WARNLOG("Image::LoadPNGFromMemory: '%s': Empty PNG data\n", name ? name : "<memory>");
        return false;
    }

    png_structp png = png_create_read_struct(PNG_LIBPNG_VER_STRING, const_cast<char *>(name), png_read_error, nullptr);
    if (!png) {
        return false;
    }

    png_infop info = png_create_info_struct(png);
    if (!info) {
        png_destroy_read_struct(&png, nullptr, nullptr);
        return false;
    }

    if (setjmp(png_jmpbuf(png))) {
        png_destroy_read_struct(&png, &info, nullptr);
        return false;
    }

    PNGReadContext ctx { data, size };
    png_set_read_fn(png, &ctx, png_read_data);
    png_read_info(png, info);

    const png_uint_32 w = png_get_image_width(png, info);
    const png_uint_32 h = png_get_image_height(png, info);
    const int srcBits = png_get_bit_depth(png, info);

    // Expand palettes to RGB, tRNS to alpha and 1/2/4-bit gray to the full 8-bit range.
    if (srcBits < 8 || png_get_color_type(png, info) == PNG_COLOR_TYPE_PALETTE || png_get_valid(png, info, PNG_INFO_tRNS)) {
        png_set_expand(png);
    }

    if (srcBits == 16 && ByteOrder::GetEndianness() == ByteOrder::Endianness::LittleEndian) {
        png_set_swap(png);
    }

    const int passes = png_set_interlace_handling(png);
    png_read_update_info(png, info);

    const int bitDepth = png_get_bit_depth(png, info);
    const Format dstFormat = PNGPixelFormat(png_get_color_type(png, info), bitDepth);
    const size_t pitch = png_get_rowbytes(png, info);
    if (!w || !h || dstFormat == Format::Unknown || pitch != static_cast<uint64_t>(w) * BytesPerPixel(dstFormat) || pitch > INT32_MAX / h) {
        png_error(png, "Invalid PNG output size");
    }

    Create2D(w, h, 1, dstFormat, PNGGammaSpace(png, info, bitDepth), nullptr);

    // A failure after allocation must discard partially decoded pixels.
    if (setjmp(png_jmpbuf(png))) {
        png_destroy_read_struct(&png, &info, nullptr);
        Clear();
        return false;
    }

    if (!pic) {
        png_error(png, "Could not allocate PNG image data");
    }

    for (int pass = 0; pass < passes; pass++) {
        for (png_uint_32 row = 0; row < h; row++) {
            png_read_row(png, pic + row * pitch, nullptr);
        }
    }

    png_read_end(png, info);
    png_destroy_read_struct(&png, &info, nullptr);
    return true;
}

struct PNGWriteSource {
    Image image;
    int colorType;
    int bitDepth;
};

static bool PreparePNGWrite(const Image &src, PNGWriteSource &out) {
    using Format = Image::Format;
    const int width = src.GetWidth();
    const int height = src.GetHeight();
    const Format format = src.GetFormat();
    if (src.IsEmpty() || width <= 0 || height <= 0 || src.GetDepth() != 1 || src.GetArraySize() != 1 ||
        src.Is3D() || src.IsCubeMap() || format == Format::Unknown || src.IsDepthStencilFormat()) {
        return false;
    }

    const bool hasAlpha = src.HasAlpha() || format == Format::BC7;
    if (src.NumComponents() == 1 && !hasAlpha) {
        out.colorType = PNG_COLOR_TYPE_GRAY;
    } else if (format == Format::L8A8 || format == Format::L16A16 || format == Format::L16A16_FLOAT || format == Format::L32A32_FLOAT) {
        out.colorType = PNG_COLOR_TYPE_GRAY_ALPHA;
    } else {
        out.colorType = hasAlpha ? PNG_COLOR_TYPE_RGBA : PNG_COLOR_TYPE_RGB;
    }

    out.bitDepth = src.NeedFloatConversion() ? 16 : 8;
    Format dstFormat = PNGPixelFormat(out.colorType, out.bitDepth);
    if (out.colorType == PNG_COLOR_TYPE_GRAY && format != dstFormat) {
        // A red-only texture stores its value in R. RGB luminance weights would darken it.
        dstFormat = out.bitDepth == 16 ? Format::R16 : Format::R8;
    }

    if (static_cast<uint64_t>(width) * Image::BytesPerPixel(dstFormat) > INT32_MAX / height) {
        return false;
    }

    // Borrow native pixels and restrict any conversion to the base mip.
    if (format == dstFormat) {
        out.image.Init2DFromMemory(width, height, 1, format, src.GetGammaSpace(), src.GetPixels());
        return true;
    }

    Image base;
    base.Init2DFromMemory(width, height, 1, format, src.GetGammaSpace(), src.GetPixels());
    return base.ConvertFormat(dstFormat, out.image, src.GetGammaSpace());
}

static void PNGCBAPI png_write_data(png_structp png, png_bytep data, png_size_t length) {
    File *file = static_cast<File *>(png_get_io_ptr(png));
    if (!file->Write(data, length)) {
        png_error(png, "PNG write failed");
    }
}

static void PNGCBAPI png_flush_data(png_structp png) {
}

static bool WritePNGData(File *fp, const PNGWriteSource &src) {
    png_structp png = png_create_write_struct(PNG_LIBPNG_VER_STRING, nullptr, nullptr, nullptr);
    if (!png) {
        return false;
    }

    png_infop info = png_create_info_struct(png);
    if (!info) {
        png_destroy_write_struct(&png, nullptr);
        return false;
    }

    if (setjmp(png_jmpbuf(png))) {
        png_destroy_write_struct(&png, &info);
        return false;
    }

    const Image &image = src.image;
    png_set_write_fn(png, fp, png_write_data, png_flush_data);
    png_set_IHDR(png, info, image.GetWidth(), image.GetHeight(), src.bitDepth, src.colorType, PNG_INTERLACE_NONE, PNG_COMPRESSION_TYPE_DEFAULT, PNG_FILTER_TYPE_DEFAULT);

    // Record the source transfer function without changing stored samples.
    if (image.GetGammaSpace() == Image::GammaSpace::sRGB) {
        png_set_sRGB(png, info, PNG_sRGB_INTENT_PERCEPTUAL);
    } else if (image.GetGammaSpace() == Image::GammaSpace::Linear) {
        png_set_gAMA_fixed(png, info, PNG_GAMMA_LINEAR);
    } else if (image.GetGammaSpace() == Image::GammaSpace::Pow22) {
        png_set_gAMA_fixed(png, info, PNGGammaPow22);
    }

    png_write_info(png, info);

    // libpng needs the IHDR bit depth before enabling the write-side byte swap.
    if (src.bitDepth == 16 && ByteOrder::GetEndianness() == ByteOrder::Endianness::LittleEndian) {
        png_set_swap(png);
    }

    const size_t pitch = static_cast<size_t>(image.GetWidth()) * image.BytesPerPixel();
    for (int row = 0; row < image.GetHeight(); row++) {
        png_write_row(png, image.GetPixels() + row * pitch);
    }

    png_write_end(png, info);
    png_destroy_write_struct(&png, &info);
    return true;
}

bool Image::WritePNG(File *fp) const {
    PNGWriteSource src;
    return fp && PreparePNGWrite(*this, src) && WritePNGData(fp, src);
}

bool Image::WritePNG(const char *filename) const {
    PNGWriteSource src;
    if (!filename || !filename[0] || !PreparePNGWrite(*this, src)) {
        return false;
    }

    File *fp = fileSystem.OpenFile(filename, File::Mode::Write);
    if (!fp) {
        BE_WARNLOG("Image::WritePNG: failed to open file '%s' for writing\n", filename);
        return false;
    }

    const bool written = WritePNGData(fp, src);
    fileSystem.CloseFile(fp);
    return written;
}

BE_NAMESPACE_END
