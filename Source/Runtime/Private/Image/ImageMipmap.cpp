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
#include "Image/Image.h"
#include "ImageInternal.h"

#include <cfloat>
#include <cmath>

BE_NAMESPACE_BEGIN

#ifndef IMAGE_GENERATE_MIPMAPS_CLAMP_INF_NAN
#define IMAGE_GENERATE_MIPMAPS_CLAMP_INF_NAN 1
#endif

template <typename T>
static BE_INLINE T MipMapSample(T value) {
    return value;
}

// IMAGE_GENERATE_MIPMAPS_CLAMP_INF_NAN 이 켜져있으면, float/half 이미지의 밉맵 생성 시 INF/NAN 을 clamp 한다.
#if IMAGE_GENERATE_MIPMAPS_CLAMP_INF_NAN
static BE_INLINE float MipMapSample(float value) {
    if (Math::IsFinite(value)) {
        return value;
    }

    // INF should not propagate through the mip chain.
    if (Math::IsInf(value)) {
        return value < 0.0f ? -FLT_MAX : FLT_MAX;
    }

    return 0.0f; // NaN
}

static BE_INLINE half MipMapSample(half value) {
    if (value.IsFinite()) {
        return value;
    }

    if (value.IsInfinity()) {
        return half(value.IsNegative() ? -(float)HALF_MAX : (float)HALF_MAX);
    }

    return half(0.0f); // NaN
}
#endif

template <typename T>
static BE_INLINE T MipMapStore(double value) {
    return static_cast<T>(value);
}

template <>
BE_INLINE half MipMapStore<half>(double value) {
    return half(static_cast<float>(value));
}

template <typename T>
static BE_INLINE T MipMapAlphaSample(T value, bool) {
    return MipMapSample(value);
}

static BE_INLINE float MipMapAlphaSample(float value, bool alphaWeightedColor) {
    if (alphaWeightedColor) {
        return !(value > 0.0f) ? 0.0f : Min(value, 1.0f); // Includes NaN and infinities.
    }
    return MipMapSample(value);
}

static BE_INLINE half MipMapAlphaSample(half value, bool alphaWeightedColor) {
    return alphaWeightedColor ? half(MipMapAlphaSample(static_cast<float>(value), true)) : MipMapSample(value);
}

template <typename T>
struct MipMapAccumulator {
    typedef T Type;
};

template <>
struct MipMapAccumulator<half> {
    typedef float Type;
};

template <>
struct MipMapAccumulator<float> {
    typedef double Type;
};

template <>
struct MipMapAccumulator<uint32_t> {
    typedef uint64_t Type;
};

template <>
struct MipMapAccumulator<int32_t> {
    typedef int64_t Type;
};

template <typename T>
struct MipMapCoverageAccumulator {
    typedef float Type;
};

template <>
struct MipMapCoverageAccumulator<float> {
    typedef double Type;
};

template <typename T>
static void BuildMipMap1D(T *dst, const T *src, int width, int numComponents, int alphaComponentIndex, bool alphaWeightedColor) {
    typedef typename MipMapAccumulator<T>::Type Accumulator;
    typedef typename MipMapCoverageAccumulator<T>::Type CoverageAccumulator;

    const int dstWidth = Max(width >> 1, 1);
    const size_t xOff = width < 2 ? 0 : numComponents;
    CoverageAccumulator a0 = 0;
    CoverageAccumulator a1 = 0;
    CoverageAccumulator alphaSum = 0;

    for (int x = 0; x < dstWidth; x++) {
        if (alphaComponentIndex >= 0) {
            a0 = MipMapAlphaSample(src[alphaComponentIndex], alphaWeightedColor);
            a1 = MipMapAlphaSample(src[alphaComponentIndex + xOff], alphaWeightedColor);
            alphaSum = a0 + a1;
        }

        for (int i = 0; i < numComponents; i++) {
            if (alphaWeightedColor && i == alphaComponentIndex) {
                *dst++ = MipMapStore<T>(alphaSum / 2);
            } else if (alphaWeightedColor && alphaSum > 0) {
                CoverageAccumulator p0 = MipMapSample(src[0]) * a0;
                CoverageAccumulator p1 = MipMapSample(src[xOff]) * a1;
                *dst++ = (p0 + p1) / alphaSum;
            } else {
                Accumulator p0 = MipMapSample(src[0]);
                Accumulator p1 = MipMapSample(src[xOff]);
                *dst++ = MipMapStore<T>((p0 + p1) / static_cast<Accumulator>(2));
            }
            src++;
        }
        src += xOff;
    }
}

template <typename T>
static void BuildMipMap2D(T *dst, const T *src, int width, int height, int numComponents, int alphaComponentIndex, bool alphaWeightedColor) {
    typedef typename MipMapAccumulator<T>::Type Accumulator;
    typedef typename MipMapCoverageAccumulator<T>::Type CoverageAccumulator;

    const int dstWidth = Max(width >> 1, 1);
    const int dstHeight = Max(height >> 1, 1);
    const size_t xOff = width < 2 ? 0 : numComponents;
    const size_t yOff = height < 2 ? 0 : static_cast<size_t>(numComponents) * width;
    const size_t xRemainder = width > 1 && (width & 1) ? numComponents : 0;
    CoverageAccumulator a0 = 0;
    CoverageAccumulator a1 = 0;
    CoverageAccumulator a2 = 0;
    CoverageAccumulator a3 = 0;
    CoverageAccumulator alphaSum = 0;

    for (int y = 0; y < dstHeight; y++) {
        for (int x = 0; x < dstWidth; x++) {
            if (alphaComponentIndex >= 0) {
                a0 = MipMapAlphaSample(src[alphaComponentIndex], alphaWeightedColor);
                a1 = MipMapAlphaSample(src[alphaComponentIndex + xOff], alphaWeightedColor);
                a2 = MipMapAlphaSample(src[alphaComponentIndex + yOff], alphaWeightedColor);
                a3 = MipMapAlphaSample(src[alphaComponentIndex + yOff + xOff], alphaWeightedColor);
                alphaSum = a0 + a1 + a2 + a3;
            }

            for (int i = 0; i < numComponents; i++) {
                if (alphaWeightedColor && i == alphaComponentIndex) {
                    *dst++ = MipMapStore<T>(alphaSum / 4);
                } else if (alphaWeightedColor && alphaSum > 0) {
                    CoverageAccumulator p0 = MipMapSample(src[0]) * a0;
                    CoverageAccumulator p1 = MipMapSample(src[xOff]) * a1;
                    CoverageAccumulator p2 = MipMapSample(src[yOff]) * a2;
                    CoverageAccumulator p3 = MipMapSample(src[yOff + xOff]) * a3;
                    *dst++ = (p0 + p1 + p2 + p3) / alphaSum;
                } else {
                    Accumulator p0 = MipMapSample(src[0]);
                    Accumulator p1 = MipMapSample(src[xOff]);
                    Accumulator p2 = MipMapSample(src[yOff]);
                    Accumulator p3 = MipMapSample(src[yOff + xOff]);
                    *dst++ = MipMapStore<T>((p0 + p1 + p2 + p3) / static_cast<Accumulator>(4));
                }
                src++;
            }
            src += xOff;
        }
        src += xRemainder + yOff;
    }
}

template <typename T>
static void BuildMipMap3D(T *dst, const T *src, int width, int height, int depth, int numComponents, int alphaComponentIndex, bool alphaWeightedColor) {
    typedef typename MipMapAccumulator<T>::Type Accumulator;
    typedef typename MipMapCoverageAccumulator<T>::Type CoverageAccumulator;

    const int dstWidth = Max(width >> 1, 1);
    const int dstHeight = Max(height >> 1, 1);
    const int dstDepth = Max(depth >> 1, 1);
    const size_t xOff = width < 2 ? 0 : numComponents;
    const size_t yOff = height < 2 ? 0 : static_cast<size_t>(numComponents) * width;
    const size_t zOff = depth < 2 ? 0 : static_cast<size_t>(numComponents) * width * height;
    const size_t xRemainder = width > 1 && (width & 1) ? numComponents : 0;
    const size_t yRemainder = height > 1 && (height & 1) ? static_cast<size_t>(numComponents) * width : 0;
    CoverageAccumulator a0 = 0;
    CoverageAccumulator a1 = 0;
    CoverageAccumulator a2 = 0;
    CoverageAccumulator a3 = 0;
    CoverageAccumulator a4 = 0;
    CoverageAccumulator a5 = 0;
    CoverageAccumulator a6 = 0;
    CoverageAccumulator a7 = 0;
    CoverageAccumulator alphaSum = 0;

    for (int z = 0; z < dstDepth; z++) {
        for (int y = 0; y < dstHeight; y++) {
            for (int x = 0; x < dstWidth; x++) {
                if (alphaComponentIndex >= 0) {
                    a0 = MipMapAlphaSample(src[alphaComponentIndex], alphaWeightedColor);
                    a1 = MipMapAlphaSample(src[alphaComponentIndex + xOff], alphaWeightedColor);
                    a2 = MipMapAlphaSample(src[alphaComponentIndex + yOff], alphaWeightedColor);
                    a3 = MipMapAlphaSample(src[alphaComponentIndex + yOff + xOff], alphaWeightedColor);
                    a4 = MipMapAlphaSample(src[alphaComponentIndex + zOff], alphaWeightedColor);
                    a5 = MipMapAlphaSample(src[alphaComponentIndex + zOff + xOff], alphaWeightedColor);
                    a6 = MipMapAlphaSample(src[alphaComponentIndex + zOff + yOff], alphaWeightedColor);
                    a7 = MipMapAlphaSample(src[alphaComponentIndex + zOff + yOff + xOff], alphaWeightedColor);
                    alphaSum = a0 + a1 + a2 + a3 + a4 + a5 + a6 + a7;
                }

                for (int i = 0; i < numComponents; i++) {
                    if (alphaWeightedColor && i == alphaComponentIndex) {
                        *dst++ = MipMapStore<T>(alphaSum / 8);
                    } else if (alphaWeightedColor && alphaSum > 0) {
                        CoverageAccumulator p0 = MipMapSample(src[0]) * a0;
                        CoverageAccumulator p1 = MipMapSample(src[xOff]) * a1;
                        CoverageAccumulator p2 = MipMapSample(src[yOff]) * a2;
                        CoverageAccumulator p3 = MipMapSample(src[yOff + xOff]) * a3;
                        CoverageAccumulator p4 = MipMapSample(src[zOff]) * a4;
                        CoverageAccumulator p5 = MipMapSample(src[zOff + xOff]) * a5;
                        CoverageAccumulator p6 = MipMapSample(src[zOff + yOff]) * a6;
                        CoverageAccumulator p7 = MipMapSample(src[zOff + yOff + xOff]) * a7;
                        *dst++ = (p0 + p1 + p2 + p3 + p4 + p5 + p6 + p7) / alphaSum;
                    } else {
                        Accumulator p0 = MipMapSample(src[0]);
                        Accumulator p1 = MipMapSample(src[xOff]);
                        Accumulator p2 = MipMapSample(src[yOff]);
                        Accumulator p3 = MipMapSample(src[yOff + xOff]);
                        Accumulator p4 = MipMapSample(src[zOff]);
                        Accumulator p5 = MipMapSample(src[zOff + xOff]);
                        Accumulator p6 = MipMapSample(src[zOff + yOff]);
                        Accumulator p7 = MipMapSample(src[zOff + yOff + xOff]);
                        *dst++ = MipMapStore<T>((p0 + p1 + p2 + p3 + p4 + p5 + p6 + p7) / static_cast<Accumulator>(8));
                    }
                    src++;
                }
                src += xOff;
            }
            src += xRemainder + yOff;
        }
        src += yRemainder + zOff;
    }
}

template <typename T>
static void BuildMipMap(T *dst, const T *src, int width, int height, int depth, int numComponents, int alphaComponentIndex, bool alphaWeightedColor) {
    if (depth > 1) {
        BuildMipMap3D(dst, src, width, height, depth, numComponents, alphaComponentIndex, alphaWeightedColor);
    } else if (height > 1) {
        BuildMipMap2D(dst, src, width, height, numComponents, alphaComponentIndex, alphaWeightedColor);
    } else {
        BuildMipMap1D(dst, src, width, numComponents, alphaComponentIndex, alphaWeightedColor);
    }
}

static void BuildMipMap1DWithGamma(byte *dst, const byte *src, int width, int numComponents, int alphaComponentIndex, bool alphaWeightedColor, const float (&gammaToLinear)[256], float (*linearToGamma)(float)) {
    const int dstWidth = Max(width >> 1, 1);
    const size_t xOff = width < 2 ? 0 : numComponents;
    float a0 = 0;
    float a1 = 0;
    float alphaSum = 0;

    for (int x = 0; x < dstWidth; x++) {
        if (alphaComponentIndex >= 0) {
            a0 = src[alphaComponentIndex];
            a1 = src[alphaComponentIndex + xOff];
            alphaSum = a0 + a1;
        }

        for (int i = 0; i < numComponents; i++) {
            if (alphaWeightedColor && i == alphaComponentIndex) {
                *dst++ = static_cast<byte>(alphaSum / 2);
            } else if (alphaWeightedColor && alphaSum > 0) {
                float p0 = gammaToLinear[src[0]] * a0;
                float p1 = gammaToLinear[src[xOff]] * a1;
                *dst++ = Math::Ftob(255.0f * linearToGamma((p0 + p1) / alphaSum));
            } else {
                if (i != alphaComponentIndex) {
                    float p0 = gammaToLinear[src[0]];
                    float p1 = gammaToLinear[src[xOff]];
                    *dst++ = Math::Ftob(255.0f * linearToGamma((p0 + p1) * 0.5f));
                } else {
                    *dst++ = (a0 + a1) * 0.5f;
                }
            }
            src++;
        }
        src += xOff;
    }
}

static void BuildMipMap2DWithGamma(byte *dst, const byte *src, int width, int height, int numComponents, int alphaComponentIndex, bool alphaWeightedColor, const float (&gammaToLinear)[256], float (*linearToGamma)(float)) {
    const int dstWidth = Max(width >> 1, 1);
    const int dstHeight = Max(height >> 1, 1);
    const size_t xOff = width < 2 ? 0 : numComponents;
    const size_t yOff = height < 2 ? 0 : static_cast<size_t>(numComponents) * width;
    const size_t xRemainder = width > 1 && (width & 1) ? numComponents : 0;
    float a0 = 0;
    float a1 = 0;
    float a2 = 0;
    float a3 = 0;
    float alphaSum = 0;

    for (int y = 0; y < dstHeight; y++) {
        for (int x = 0; x < dstWidth; x++) {
            if (alphaComponentIndex >= 0) {
                a0 = src[alphaComponentIndex];
                a1 = src[alphaComponentIndex + xOff];
                a2 = src[alphaComponentIndex + yOff];
                a3 = src[alphaComponentIndex + yOff + xOff];
                alphaSum = a0 + a1 + a2 + a3;
            }

            for (int i = 0; i < numComponents; i++) {
                if (alphaWeightedColor && i == alphaComponentIndex) {
                    *dst++ = static_cast<byte>(alphaSum / 4);
                } else if (alphaWeightedColor && alphaSum > 0) {
                    float p0 = gammaToLinear[src[0]] * a0;
                    float p1 = gammaToLinear[src[xOff]] * a1;
                    float p2 = gammaToLinear[src[yOff]] * a2;
                    float p3 = gammaToLinear[src[yOff + xOff]] * a3;
                    *dst++ = Math::Ftob(255.0f * linearToGamma((p0 + p1 + p2 + p3) / alphaSum));
                } else {
                    if (i != alphaComponentIndex) {
                        float p0 = gammaToLinear[src[0]];
                        float p1 = gammaToLinear[src[xOff]];
                        float p2 = gammaToLinear[src[yOff]];
                        float p3 = gammaToLinear[src[yOff + xOff]];
                        *dst++ = Math::Ftob(255.0f * linearToGamma((p0 + p1 + p2 + p3) * 0.25f));
                    } else {
                        *dst++ = (a0 + a1 + a2 + a3) * 0.25f;
                    }
                }
                src++;
            }
            src += xOff;
        }
        src += xRemainder + yOff;
    }
}

static void BuildMipMap3DWithGamma(byte *dst, const byte *src, int width, int height, int depth, int numComponents, int alphaComponentIndex, bool alphaWeightedColor, const float (&gammaToLinear)[256], float (*linearToGamma)(float)) {
    const int dstWidth = Max(width >> 1, 1);
    const int dstHeight = Max(height >> 1, 1);
    const int dstDepth = Max(depth >> 1, 1);
    const size_t xOff = width < 2 ? 0 : numComponents;
    const size_t yOff = height < 2 ? 0 : static_cast<size_t>(numComponents) * width;
    const size_t zOff = depth < 2 ? 0 : static_cast<size_t>(numComponents) * width * height;
    const size_t xRemainder = width > 1 && (width & 1) ? numComponents : 0;
    const size_t yRemainder = height > 1 && (height & 1) ? static_cast<size_t>(numComponents) * width : 0;
    float a0 = 0;
    float a1 = 0;
    float a2 = 0;
    float a3 = 0;
    float a4 = 0;
    float a5 = 0;
    float a6 = 0;
    float a7 = 0;
    float alphaSum = 0;

    for (int z = 0; z < dstDepth; z++) {
        for (int y = 0; y < dstHeight; y++) {
            for (int x = 0; x < dstWidth; x++) {
                if (alphaComponentIndex >= 0) {
                    a0 = src[alphaComponentIndex];
                    a1 = src[alphaComponentIndex + xOff];
                    a2 = src[alphaComponentIndex + yOff];
                    a3 = src[alphaComponentIndex + yOff + xOff];
                    a4 = src[alphaComponentIndex + zOff];
                    a5 = src[alphaComponentIndex + zOff + xOff];
                    a6 = src[alphaComponentIndex + zOff + yOff];
                    a7 = src[alphaComponentIndex + zOff + yOff + xOff];
                    alphaSum = a0 + a1 + a2 + a3 + a4 + a5 + a6 + a7;
                }

                for (int i = 0; i < numComponents; i++) {
                    if (alphaWeightedColor && i == alphaComponentIndex) {
                        *dst++ = static_cast<byte>(alphaSum / 8);
                    } else if (alphaWeightedColor && alphaSum > 0) {
                        float p0 = gammaToLinear[src[0]] * a0;
                        float p1 = gammaToLinear[src[xOff]] * a1;
                        float p2 = gammaToLinear[src[yOff]] * a2;
                        float p3 = gammaToLinear[src[yOff + xOff]] * a3;
                        float p4 = gammaToLinear[src[zOff]] * a4;
                        float p5 = gammaToLinear[src[zOff + xOff]] * a5;
                        float p6 = gammaToLinear[src[zOff + yOff]] * a6;
                        float p7 = gammaToLinear[src[zOff + yOff + xOff]] * a7;
                        *dst++ = Math::Ftob(255.0f * linearToGamma((p0 + p1 + p2 + p3 + p4 + p5 + p6 + p7) / alphaSum));
                    } else {
                        if (i != alphaComponentIndex) {
                            float p0 = gammaToLinear[src[0]];
                            float p1 = gammaToLinear[src[xOff]];
                            float p2 = gammaToLinear[src[yOff]];
                            float p3 = gammaToLinear[src[yOff + xOff]];
                            float p4 = gammaToLinear[src[zOff]];
                            float p5 = gammaToLinear[src[zOff + xOff]];
                            float p6 = gammaToLinear[src[zOff + yOff]];
                            float p7 = gammaToLinear[src[zOff + yOff + xOff]];
                            *dst++ = Math::Ftob(255.0f * linearToGamma((p0 + p1 + p2 + p3 + p4 + p5 + p6 + p7) * 0.125f));
                        } else {
                            *dst++ = (a0 + a1 + a2 + a3 + a4 + a5 + a6 + a7) * 0.125f;
                        }
                    }
                    src++;
                }
                src += xOff;
            }
            src += xRemainder + yOff;
        }
        src += yRemainder + zOff;
    }
}

static void BuildMipMapWithGamma(byte *dst, const byte *src, int width, int height, int depth, int numComponents, int alphaComponentIndex, bool alphaWeightedColor, const float (&gammaToLinear)[256], float (*linearToGamma)(float)) {
    if (depth > 1) {
        BuildMipMap3DWithGamma(dst, src, width, height, depth, numComponents, alphaComponentIndex, alphaWeightedColor, gammaToLinear, linearToGamma);
    } else if (height > 1) {
        BuildMipMap2DWithGamma(dst, src, width, height, numComponents, alphaComponentIndex, alphaWeightedColor, gammaToLinear, linearToGamma);
    } else {
        BuildMipMap1DWithGamma(dst, src, width, numComponents, alphaComponentIndex, alphaWeightedColor, gammaToLinear, linearToGamma);
    }
}

static int GetAlphaComponentIndex(Image::Format format) {
    switch (format) {
    case Image::Format::A8:
    case Image::Format::A16_FLOAT:
    case Image::Format::A32_FLOAT:
    case Image::Format::A8B8G8R8:
    case Image::Format::A8R8G8B8:
        return 0;
    case Image::Format::L8A8:
    case Image::Format::L16A16:
    case Image::Format::L16A16_FLOAT:
    case Image::Format::L32A32_FLOAT:
        return 1;
    case Image::Format::R8G8B8A8:
    case Image::Format::R8G8B8A8_SNORM:
    case Image::Format::R8G8B8A8_SINT:
    case Image::Format::R8G8B8A8_UINT:
    case Image::Format::B8G8R8A8:
    case Image::Format::R16G16B16A16_FLOAT:
    case Image::Format::R16G16B16A16:
    case Image::Format::R16G16B16A16_SNORM:
    case Image::Format::R16G16B16A16_SINT:
    case Image::Format::R16G16B16A16_UINT:
    case Image::Format::R32G32B32A32_FLOAT:
    case Image::Format::R32G32B32A32_SINT:
    case Image::Format::R32G32B32A32_UINT:
        return 3;
    default:
        return -1;
    }
}

// Coverage is measured after quantization, using the same >= test as clip(alpha - cutoff).
// Keep all operations in the source component type; no unpacked image or heap scratch is needed.
template <typename T> struct MipAlphaRange { static constexpr double Max = 1.0; };
template <> struct MipAlphaRange<uint8_t> { static constexpr double Max = 255.0; };
template <> struct MipAlphaRange<uint16_t> { static constexpr double Max = 65535.0; };

template <typename T>
static BE_INLINE double ReadMipAlpha(T value) {
    const double alpha = static_cast<double>(value);
    return !(alpha > 0.0) ? 0.0 : Min(alpha, MipAlphaRange<T>::Max);
}

template <typename T>
static BE_INLINE T ScaleMipAlpha(T value, double scale) {
    return MipMapStore<T>(Min(ReadMipAlpha(value) * scale, MipAlphaRange<T>::Max));
}

template <typename T>
static BE_INLINE bool PassesMipAlphaTest(T value, float cutoff) {
    return static_cast<float>(value) / static_cast<float>(MipAlphaRange<T>::Max) >= cutoff;
}

template <typename T>
static uint64_t CountMipAlphaCoverage(const T *alpha, uint64_t numPixels, int stride, float cutoff, double scale) {
    uint64_t covered = 0;
    for (uint64_t i = 0; i < numPixels; i++) {
        covered += PassesMipAlphaTest(ScaleMipAlpha(alpha[i * stride], scale), cutoff);
    }
    return covered;
}

template <typename CountFn>
static double FindMipAlphaScale(const CountFn &countCoverage, double desiredCount, double referenceAlpha, double minAlpha, double maxAlpha, double opaqueAlpha) {
    double bestScale = 1.0;
    double bestError = std::fabs(static_cast<double>(countCoverage(1.0)) - desiredCount);
    if (bestError == 0.0 || maxAlpha == 0.0) {
        return bestScale;
    }

    const auto consider = [&](double scale, uint64_t count) {
        const double error = std::fabs(static_cast<double>(count) - desiredCount);
        if (error < bestError || (error == bestError && std::fabs(scale - 1.0) < std::fabs(bestScale - 1.0))) {
            bestError = error;
            bestScale = scale;
        }
    };
    consider(0.0, 0);
    // Include the largest attainable coverage, even when it requires a scale greater than four.
    const double maxScale = std::nextafter(opaqueAlpha / minAlpha, DBL_MAX);
    consider(maxScale, countCoverage(maxScale));

    // Search a bounded alpha reference instead of an unbounded scale. This is approximate for
    // float/16-bit inputs; retaining scale 1 guarantees no worse texel coverage than the raw mip.
    double low = 0.0;
    double high = maxAlpha;
    for (int iteration = 0; iteration < 16; iteration++) {
        const double middle = (low + high) * 0.5;
        const double scale = referenceAlpha / middle;
        const uint64_t count = countCoverage(scale);
        consider(scale, count);
        if (static_cast<double>(count) < desiredCount) {
            high = middle;
        } else {
            low = middle;
        }
    }
    return bestScale;
}

template <typename T>
static void ScaleMipAlphaToCoverage(T *alpha, uint64_t numPixels, int stride, float cutoff, double coverage) {
    double minAlpha = MipAlphaRange<T>::Max;
    double maxAlpha = 0.0;

    for (uint64_t i = 0; i < numPixels; i++) {
        const double value = ReadMipAlpha(alpha[i * stride]);
        if (value > 0.0) {
            minAlpha = Min(minAlpha, value);
            maxAlpha = Max(maxAlpha, value);
        }
    }

    const auto countCoverage = [&](double scale) {
        return CountMipAlphaCoverage(alpha, numPixels, stride, cutoff, scale);
    };

    const double scale = FindMipAlphaScale(countCoverage, coverage * numPixels, cutoff * MipAlphaRange<T>::Max, minAlpha, maxAlpha, MipAlphaRange<T>::Max);
    if (scale != 1.0) {
        for (uint64_t i = 0; i < numPixels; i++) {
            alpha[i * stride] = ScaleMipAlpha(alpha[i * stride], scale);
        }
    }
}

template <>
void ScaleMipAlphaToCoverage<uint8_t>(uint8_t *alpha, uint64_t numPixels, int stride, float cutoff, double coverage) {
    uint64_t histogram[256] = {};
    for (uint64_t i = 0; i < numPixels; i++) {
        histogram[alpha[i * stride]]++;
    }

    // Find the first stored alpha that passes, including cutoffs exactly on a UNorm value.
    int threshold = static_cast<int>(std::ceil(cutoff * 255.0));
    while (threshold > 1 && PassesMipAlphaTest(static_cast<uint8_t>(threshold - 1), cutoff)) {
        threshold--;
    }

    uint64_t currentCount = 0;
    for (int value = threshold; value < 256; value++) {
        currentCount += histogram[value];
    }

    const double desiredCount = coverage * numPixels;
    double scale = 1.0;
    double bestError = std::fabs(static_cast<double>(currentCount) - desiredCount);
    if (bestError == 0.0) {
        return;
    }

    const auto consider = [&](double candidate, uint64_t count) {
        const double error = std::fabs(static_cast<double>(count) - desiredCount);
        if (error < bestError || (error == bestError && std::fabs(candidate - 1.0) < std::fabs(scale - 1.0))) {
            bestError = error;
            scale = candidate;
        }
    };
    // Each occupied bin adds/removes a whole group of texels at threshold / value.
    // Check both sides of these boundaries to find the best attainable coverage exactly,
    // without repeated image scans, and prefer the scale closest to one on equal errors.
    uint64_t covered = numPixels - histogram[0];
    for (int value = 1; value < 256; value++) {
        if (!histogram[value]) {
            continue;
        }
        const uint8_t alphaValue = static_cast<uint8_t>(value);
        double above = static_cast<double>(threshold) / value;
        while (ScaleMipAlpha(alphaValue, above) < threshold) {
            above = std::nextafter(above, DBL_MAX);
        }
        consider(above, covered);
        covered -= histogram[value];
        double below = std::nextafter(above, 0.0);
        while (ScaleMipAlpha(alphaValue, below) >= threshold) {
            below = std::nextafter(below, 0.0);
        }
        consider(below, covered);
    }
    if (scale != 1.0) {
        uint8_t scaledAlpha[256];
        for (int value = 0; value < 256; value++) {
            scaledAlpha[value] = ScaleMipAlpha(static_cast<uint8_t>(value), scale);
        }
        for (uint64_t i = 0; i < numPixels; i++) {
            alpha[i * stride] = scaledAlpha[alpha[i * stride]];
        }
    }
}

template <typename T>
static void PreserveMipAlphaCoverage(Image &image, int sliceIndex, int alphaIndex, float cutoff) {
    const int stride = image.NumComponents();
    const uint64_t numBasePixels = static_cast<uint64_t>(image.GetWidth()) * image.GetHeight() * image.GetDepth();
    const T *baseAlpha = reinterpret_cast<const T *>(image.GetPixels(0, sliceIndex)) + alphaIndex;
    const double coverage = static_cast<double>(CountMipAlphaCoverage(baseAlpha, numBasePixels, stride, cutoff, 1.0)) / numBasePixels;

    for (int mipLevel = 1; mipLevel < image.NumMipmaps(); mipLevel++) {
        T *alpha = reinterpret_cast<T *>(image.GetPixels(mipLevel, sliceIndex)) + alphaIndex;
        const uint64_t numPixels = static_cast<uint64_t>(image.GetWidth(mipLevel)) * image.GetHeight(mipLevel) * image.GetDepth(mipLevel);
        ScaleMipAlphaToCoverage(alpha, numPixels, stride, cutoff, coverage);
    }
}

bool Image::GenerateMipmaps(bool preserveAlphaCoverage, float alphaCutoff) {
    if (IsEmpty()) {
        return false;
    }

    if (numMipLevels <= 1) {
        return true;
    }

    if (IsCompressed()) {
        BE_WARNLOG("Image::GenerateMipmaps: Couldn't generate mipmaps for a compressed image.\n");
        return false;
    }

    if (IsPacked()) {
        BE_WARNLOG("Image::GenerateMipmaps: Couldn't generate mipmaps for a packed format image.\n");
        return false;
    }

    if (IsDepthFormat() || IsDepthStencilFormat()) {
        BE_WARNLOG("Image::GenerateMipmaps: Couldn't generate mipmaps for a depth/stencil image.\n");
        return false;
    }

    const ImageFormatInfo *formatInfo = GetImageFormatInfo(format);
    const int numComponents = NumComponents();
    const int bytesPerPixel = BytesPerPixel();
    if (numComponents <= 0 || bytesPerPixel <= 0 || bytesPerPixel % numComponents != 0) {
        BE_WARNLOG("Image::GenerateMipmaps: Unsupported format %s.\n", FormatName());
        return false;
    }

    const int bytesPerComponent = bytesPerPixel / numComponents;
    const bool isSigned = HasFlag(formatInfo->type, FormatType::SNorm) || HasFlag(formatInfo->type, FormatType::SInt);
    const bool useGammaLut = bytesPerComponent == 1 && HasFlag(formatInfo->type, FormatType::UNorm) && (gammaSpace == GammaSpace::sRGB || gammaSpace == GammaSpace::Pow22);
    if (!IsFloatFormat() && bytesPerComponent != 1 && bytesPerComponent != 2 && bytesPerComponent != 4) {
        BE_WARNLOG("Image::GenerateMipmaps: Unsupported component size for format %s.\n", FormatName());
        return false;
    }

    preserveAlphaCoverage = preserveAlphaCoverage && HasAlpha();

    const int alphaComponentIndex = GetAlphaComponentIndex(format);
    if (preserveAlphaCoverage) {
        if (!Math::IsFinite(alphaCutoff) || alphaCutoff < 0.0f || alphaCutoff > 1.0f) {
            BE_WARNLOG("Image::GenerateMipmaps: Alpha cutoff must be finite and in [0, 1].\n");
            return false;
        }

        if (alphaComponentIndex < 0 || (!IsFloatFormat() && (!HasFlag(formatInfo->type, FormatType::UNorm) || (bytesPerComponent != 1 && bytesPerComponent != 2)))) {
            BE_WARNLOG("Image::GenerateMipmaps: Alpha coverage requires UNorm or float alpha.\n");
            return false;
        }
    }

    const int numSlices = GetArraySize();

    for (int sliceIndex = 0; sliceIndex < numSlices; sliceIndex++) {
        for (int mipLevel = 1; mipLevel < numMipLevels; mipLevel++) {
            const int srcMipLevel = mipLevel - 1;
            const int w = GetWidth(srcMipLevel);
            const int h = GetHeight(srcMipLevel);
            const int d = GetDepth(srcMipLevel);

            const byte *src = GetPixels(srcMipLevel, sliceIndex);
            byte *dst = GetPixels(mipLevel, sliceIndex);

            if (IsFloatFormat()) {
                if (IsHalfFormat()) {
                    BuildMipMap<half>((half *)dst, (const half *)src, w, h, d, numComponents, alphaComponentIndex, preserveAlphaCoverage);
                } else {
                    BuildMipMap<float>((float *)dst, (const float *)src, w, h, d, numComponents, alphaComponentIndex, preserveAlphaCoverage);
                }
            } else if (useGammaLut) { // bytesPerComponent == 1 && UNorm && (gammaSpace == sRGB || gammaSpace == Pow22)
                if (gammaSpace == GammaSpace::sRGB) {
                    BuildMipMapWithGamma(dst, src, w, h, d, numComponents, alphaComponentIndex, preserveAlphaCoverage, Image::sRGBToLinearTable, Image::LinearToGammaApprox);
                } else {
                    BuildMipMapWithGamma(dst, src, w, h, d, numComponents, alphaComponentIndex, preserveAlphaCoverage, Image::pow22ToLinearTable, Image::LinearToGammaFast);
                }
            } else if (bytesPerComponent == 1) {
                if (isSigned) {
                    BuildMipMap<int8_t>((int8_t *)dst, (const int8_t *)src, w, h, d, numComponents, alphaComponentIndex, preserveAlphaCoverage);
                } else {
                    BuildMipMap<uint8_t>((uint8_t *)dst, (const uint8_t *)src, w, h, d, numComponents, alphaComponentIndex, preserveAlphaCoverage);
                }
            } else if (bytesPerComponent == 2) {
                if (isSigned) {
                    BuildMipMap<int16_t>((int16_t *)dst, (const int16_t *)src, w, h, d, numComponents, alphaComponentIndex, preserveAlphaCoverage);
                } else {
                    BuildMipMap<uint16_t>((uint16_t *)dst, (const uint16_t *)src, w, h, d, numComponents, alphaComponentIndex, preserveAlphaCoverage);
                }
            } else if (bytesPerComponent == 4) {
                if (isSigned) {
                    BuildMipMap<int32_t>((int32_t *)dst, (const int32_t *)src, w, h, d, numComponents, alphaComponentIndex, preserveAlphaCoverage);
                } else {
                    BuildMipMap<uint32_t>((uint32_t *)dst, (const uint32_t *)src, w, h, d, numComponents, alphaComponentIndex, preserveAlphaCoverage);
                }
            }
        }

        // Generate the whole raw chain first so corrected/clipped alpha never feeds the next mip.
        if (preserveAlphaCoverage && alphaCutoff > 0.0f) {
            if (IsHalfFormat()) {
                PreserveMipAlphaCoverage<half>(*this, sliceIndex, alphaComponentIndex, alphaCutoff);
            } else if (IsFloatFormat()) {
                PreserveMipAlphaCoverage<float>(*this, sliceIndex, alphaComponentIndex, alphaCutoff);
            } else if (bytesPerComponent == 1) {
                PreserveMipAlphaCoverage<uint8_t>(*this, sliceIndex, alphaComponentIndex, alphaCutoff);
            } else {
                PreserveMipAlphaCoverage<uint16_t>(*this, sliceIndex, alphaComponentIndex, alphaCutoff);
            }
        }
    }
    mipAlphaCutoff = preserveAlphaCoverage ? alphaCutoff : -1.0f;
    return true;
}

BE_NAMESPACE_END
