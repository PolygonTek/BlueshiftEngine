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

#include <cmath>
#include <limits>

#include "Platform/Intrinsics.h"
#include "SIMD/SIMD.h"

#define INT8_SIGN_BIT               7
#define INT16_SIGN_BIT              15
#define INT32_SIGN_BIT              31
#define INT64_SIGN_BIT              63

#define INT8_SIGN_MASK              (1 << INT8_SIGN_BIT)
#define INT16_SIGN_MASK             (1 << INT16_SIGN_BIT)
#define INT32_SIGN_MASK             (1UL << INT32_SIGN_BIT)
#define INT64_SIGN_MASK             (1ULL << INT64_SIGN_BIT)

// integer bit detection
#define INT64_SIGNBITSET(i)         (((const uint64_t)(i)) >> INT64_SIGN_BIT)
#define INT64_SIGNBITNOTSET(i)      ((~((const uint64_t)(i))) >> INT64_SIGN_BIT)
#define INT32_SIGNBITSET(i)         (((const uint32_t)(i)) >> INT32_SIGN_BIT)
#define INT32_SIGNBITNOTSET(i)      ((~((const uint32_t)(i))) >> INT32_SIGN_BIT)
#define INT16_SIGNBITSET(i)         (((const uint16_t)(i)) >> INT16_SIGN_BIT)
#define INT16_SIGNBITNOTSET(i)      ((~((const uint16_t)(i))) >> INT16_SIGN_BIT)

/*
-------------------------------------------------------------------------------

floating point bit layouts according to the IEEE 754-1985 and 754-2008 standard

-------------------------------------------------------------------------------
*/

// IEEE half float - 16 bit
#define IEEE_FLT16_MANTISSA_BITS    10
#define IEEE_FLT16_EXPONENT_BITS    5
#define IEEE_FLT16_EXPONENT_BIAS    15
#define IEEE_FLT16_SIGN_BIT         15

// half-float bit detection
#define IEEE_FLT16_SIGNBITSET(f)     ((*(const uint16_t *)&(f)) >> 15)
#define IEEE_FLT16_SIGNBITNOTSET(f)  (((~(*(const uint16_t *)&(f))) & 0x8000) >> 15)
#define IEEE_FLT16_NOTZERO(f)        ((*(const uint16_t *)&(f)) & 0x7fff)

// half-float non-finite, INF, IND and subnormal detection
#define IEEE_FLT16_IS_NAN(x)        (((*(const uint16_t *)&(x)) & 0x7c00) == 0x7c00)
#define IEEE_FLT16_IS_INF(x)        (((*(const uint16_t *)&(x)) & 0x7fff) == 0x7c00)
#define IEEE_FLT16_IS_IND(x)        ((*(const uint16_t *)&(x)) == 0xfe00)
#define IEEE_FLT16_IS_DENORMAL(x)   (((*(const uint16_t *)&(x)) & 0x7c00) == 0x0000 && \
                                    ((*(const uint16_t *)&(x)) & 0x03ff) != 0x0000)

// IEEE single float - 32 bit
#define IEEE_FLT_MANTISSA_BITS      23
#define IEEE_FLT_EXPONENT_BITS      8
#define IEEE_FLT_EXPONENT_BIAS      127
#define IEEE_FLT_SIGN_BIT           31

// float bit detection
#define IEEE_FLT_SIGNBITSET(f)      ((*(const uint32_t *)&(f)) >> 31)
#define IEEE_FLT_SIGNBITNOTSET(f)   ((~(*(const uint32_t *)&(f))) >> 31)
#define IEEE_FLT_NOTZERO(f)         ((*(const uint32_t *)&(f)) & ~(1 << 31))

// float non-finite, INF, IND and subnormal detection
#define IEEE_FLT_IS_NON_FINITE(x)   (((*(const uint32_t *)&x) & 0x7f800000) == 0x7f800000)
#define IEEE_FLT_IS_INF(x)          (((*(const uint32_t *)&x) & 0x7fffffff) == 0x7f800000)
#define IEEE_FLT_IS_IND(x)          ((*(const uint32_t *)&x) == 0xffc00000)
#define IEEE_FLT_IS_DENORMAL(x)     (((*(const uint32_t *)&x) & 0x7f800000) == 0x00000000 && \
                                    ((*(const uint32_t *)&x) & 0x007fffff) != 0x00000000)

// IEEE double - 64 bit
#define IEEE_DBL_MANTISSA_BITS      52
#define IEEE_DBL_EXPONENT_BITS      11
#define IEEE_DBL_EXPONENT_BIAS      1023
#define IEEE_DBL_SIGN_BIT           63

// double bit detection
#define IEEE_DBL_SIGNBITSET(d)      ((*(const uint64_t *)&(d)) >> 63)
#define IEEE_DBL_SIGNBITNOTSET(d)   ((~(*(const uint64_t *)&(d))) >> 63)
#define IEEE_DBL_NOTZERO(d)         ((*(const uint64_t *)&(d)) & ~(UINT64_C(1) << 63))

// double non-finite, INF, IND and subnormal detection
#define IEEE_DBL_IS_NON_FINITE(x)   (((*(const uint64_t *)&(x)) & UINT64_C(0x7ff0000000000000)) == UINT64_C(0x7ff0000000000000))
#define IEEE_DBL_IS_INF(x)          (((*(const uint64_t *)&(x)) & UINT64_C(0x7fffffffffffffff)) == UINT64_C(0x7ff0000000000000))
#define IEEE_DBL_IS_IND(x)          ((*(const uint64_t *)&(x)) == UINT64_C(0xfff8000000000000))
#define IEEE_DBL_IS_DENORMAL(x)     (((*(const uint64_t *)&(x)) & UINT64_C(0x7ff0000000000000)) == UINT64_C(0) && \
                                    ((*(const uint64_t *)&(x)) & UINT64_C(0x000fffffffffffff)) != UINT64_C(0))

// IEEE double extended - 80 bit
#define IEEE_DBLE_MANTISSA_BITS     64
#define IEEE_DBLE_EXPONENT_BITS     15
#define IEEE_DBLE_EXPONENT_BIAS     16383
#define IEEE_DBLE_SIGN_BIT          79

// IEEE quad double - 128 bit
#define IEEE_QDBL_MANTISSA_BITS     112
#define IEEE_QDBL_EXPONENT_BITS     15
#define IEEE_QDBL_EXPONENT_BIAS     16383
#define IEEE_QDBL_SIGN_BIT          127

// degree <-> radian
#define DEG2RAD(a)                  ((a) * BE1::Math::MulDegreeToRadian)
#define RAD2DEG(a)                  ((a) * BE1::Math::MulRadianToDegree)

// seconds <-> miliseconds
#define SEC2MILLI(t)                ((t) * BE1::Math::MulSecondToMilli)
#define MILLI2SEC(t)                ((t) * BE1::Math::MulMilliToSecond)

// seconds <-> microseconds
#define SEC2MICRO(t)                ((t) * BE1::Math::MulSecondToMicro)
#define MICRO2SEC(t)                ((t) * BE1::Math::MulMicroToSecond)

// seconds <-> nanoseconds
#define SEC2NANO(t)                 ((t) * BE1::Math::MulSecondToNano)
#define NANO2SEC(t)                 ((t) * BE1::Math::MulNanoToSecond)

// degree <-> short value
#define ANGLE2SHORT(x)              (BE1::Math::Ftoi((x) * 65536.0f / 360.0f) & 65535)
#define SHORT2ANGLE(x)              ((x) * (360.0f / 65536.0f))

// degree <-> byte value            
#define ANGLE2BYTE(x)               (BE1::Math::Ftoi((x) * 256.0f / 360.0f) & 255)
#define BYTE2ANGLE(x)               ((x) * (360.0f / 256.0f))

BE_NAMESPACE_BEGIN

template <typename T>
BE_FORCE_INLINE T Sign(const T x) { return (x > 0) ? 1 : ((x < 0) ? -1 : 0 ); }
template <typename T>
BE_FORCE_INLINE T Square(const T &x) { return x * x; }
template <typename T>
BE_FORCE_INLINE T Cube(const T &x) { return x * x * x; }

template <typename T>
BE_FORCE_INLINE T InchesToMetres(const T x) { return static_cast<T>(x * 0.0254f); }
template <typename T>
BE_FORCE_INLINE T MetresToInches(const T x) { return static_cast<T>(x * 39.37f); }
template <typename T>
BE_FORCE_INLINE T InchesToFeet(const T x) { return static_cast<T>(x / 12.f); }
template <typename T>
BE_FORCE_INLINE T FeetToMiles(const T x) { return static_cast<T>(x / 5280.f); }
template <typename T>
BE_FORCE_INLINE T FeetToInches(const T x) { return static_cast<T>(x * 12.f); }
template <typename T>
BE_FORCE_INLINE T MetresToFeet(const T x) { return InchesToFeet(MetresToInches(x)); }
template <typename T>
BE_FORCE_INLINE T FeetToMetres(const T x) { return FeetToInches(InchesToMetres(x)); }

template <unsigned int Value>
struct Factorial {
    enum { Answer = Value * Factorial<Value - 1>::Answer };
};
 
template<>
struct Factorial<0> {
    enum { Answer = 1 };
};

// Mathematical constants are rounded from their exact values to approximately
// 8 significant decimal digits for float and 16 for double.
class BE_API Math {
public:
    static constexpr float      BigNumber = 1e30f;                      ///< huge finite number which should be larger than any valid number used
    static constexpr float      Pi = 3.1415927f;                        ///< pi
    static constexpr float      TwoPi = 2.0f * Pi;                      ///< pi * 2
    static constexpr float      HalfPi = 0.5f * Pi;                     ///< pi / 2
    static constexpr float      OneFourthPi = 0.25f * Pi;               ///< pi / 4
    static constexpr float      InvPi = 1.0f / Pi;                      ///< 1 / pi
    static constexpr float      InvTwoPi = 1.0f / TwoPi;                ///< 1 / 2pi
    static constexpr float      E = 2.7182818f;                         ///< e
    static constexpr float      Ln2 = 0.69314718f;                      ///< ln( 2 )
    static constexpr float      GoldenRatio = 1.6180340f;               ///< golden ratio

    static constexpr double     DoubleBigNumber = 1e300;                ///< huge finite double which should be larger than any valid number used
    static constexpr double     DoublePi = 3.141592653589793;           ///< double-precision pi
    static constexpr double     DoubleTwoPi = 2.0 * DoublePi;           ///< double-precision pi * 2
    static constexpr double     DoubleHalfPi = 0.5 * DoublePi;          ///< double-precision pi / 2
    static constexpr double     DoubleOneFourthPi = 0.25 * DoublePi;    ///< double-precision pi / 4
    static constexpr double     DoubleInvPi = 1.0 / DoublePi;           ///< double-precision 1 / pi
    static constexpr double     DoubleInvTwoPi = 1.0 / DoubleTwoPi;     ///< double-precision 1 / 2pi
    static constexpr double     DoubleE = 2.718281828459045;            ///< double-precision e
    static constexpr double     DoubleLn2 = 0.6931471805599453;         ///< double-precision ln( 2 )
    static constexpr double     DoubleGoldenRatio = 1.618033988749895;  ///< double-precision golden ratio

    static constexpr float      SqrtTwo = 1.4142136f;                   ///< sqrt( 2 )
    static constexpr float      SqrtThree = 1.7320508f;                 ///< sqrt( 3 )
    static constexpr float      SqrtOneOverTwo = 0.70710678f;           ///< sqrt( 1 / 2 )
    static constexpr float      SqrtOneOverThree = 0.57735027f;         ///< sqrt( 1 / 3 )

    static constexpr float      MulDegreeToRadian = Pi / 180.0f;        ///< degrees to radians multiplier
    static constexpr float      MulRadianToDegree = 180.0f / Pi;        ///< radians to degrees multiplier
    static constexpr float      MulSecondToMilli = 1000.0f;             ///< seconds to milliseconds multiplier
    static constexpr float      MulMilliToSecond = 0.001f;              ///< milliseconds to seconds multiplier
    static constexpr float      MulSecondToMicro = 1000000.0f;          ///< seconds to microseconds multiplier
    static constexpr float      MulMicroToSecond = 0.000001f;           ///< microseconds to seconds multiplier
    static constexpr float      MulSecondToNano = 1000000000.0f;        ///< seconds to nanoseconds multiplier
    static constexpr float      MulNanoToSecond = 0.000000001f;         ///< nanoseconds to seconds multiplier

                                /// Returns true if the single-precision value is positive or negative infinity.
    static bool                 IsInf(float f);
                                /// Returns true if the double-precision value is positive or negative infinity.
    static bool                 IsInf(double f);

                                /// Returns true if the single-precision value is neither infinity nor NaN.
    static bool                 IsFinite(float f);
                                /// Returns true if the double-precision value is neither infinity nor NaN.
    static bool                 IsFinite(double f);

                                /// Returns true if the single-precision value is a non-zero subnormal value.
    static bool                 IsSubnormal(float f);
                                /// Returns true if the double-precision value is a non-zero subnormal value.
    static bool                 IsSubnormal(double f);

                                /// Single-precision square root. Negative and NaN inputs map to zero.
    static float                Sqrt(float x);
                                /// Double-precision square root. Negative and NaN inputs map to zero.
    static double               Sqrt(double x);
                                /// Fast approximate square root for positive normal floats, with approximately 3.04e-4 maximum observed relative error on x86 SSE.
    static float                SqrtFast(float x);

                                /// Single-precision inverse square root for positive normal values. Positive infinity maps to zero; zero, negative, subnormal and NaN inputs map to positive infinity.
    static float                InvSqrt(float x);
                                /// Double-precision inverse square root for positive normal values. Positive infinity maps to zero; zero, negative, subnormal and NaN inputs map to positive infinity.
    static double               InvSqrt(double x);
                                /// Fast approximate inverse square root for positive normal floats, with approximately 0.09% maximum observed relative error.
    static float                InvSqrtFast(float x);

                                /// Single-precision sine of an angle in radians.
    static float                Sin(float a);
                                /// Double-precision sine of an angle in radians.
    static double               Sin(double a);
                                /// Fast approximate sine of an angle in radians, with approximately 1.90e-7 maximum observed absolute error for inputs in [-2 * pi, 2 * pi].
    static float                SinFast(float a);

                                /// Single-precision cosine of an angle in radians.
    static float                Cos(float a);
                                /// Double-precision cosine of an angle in radians.
    static double               Cos(double a);
                                /// Fast approximate cosine of an angle in radians, with approximately 2.62e-7 maximum observed absolute error for inputs in [-2 * pi, 2 * pi].
    static float                CosFast(float a);

                                /// Single-precision sine and cosine of an angle in radians.
    static void                 SinCos(float a, float &s, float &c);
                                /// Double-precision sine and cosine of an angle in radians.
    static void                 SinCos(double a, double &s, double &c);
                                /// Fast approximate sine and cosine of an angle in radians, with approximately 1.90e-7 and 2.61e-7 maximum observed absolute error for inputs in [-2 * pi, 2 * pi].
    static void                 SinCosFast(float a, float &s, float &c);

                                /// Single-precision tangent of an angle in radians.
    static float                Tan(float a);
                                /// Double-precision tangent of an angle in radians.
    static double               Tan(double a);
                                /// Fast approximate tangent of an angle in radians, with approximately 4.42e-4 maximum observed absolute error for inputs in [-pi, pi], excluding 0.01 radians around the poles.
    static float                TanFast(float a);

                                /// Single-precision hyperbolic sine.
    static float                Sinh(float f);
                                /// Double-precision hyperbolic sine.
    static double               Sinh(double f);

                                /// Single-precision hyperbolic cosine.
    static float                Cosh(float f);
                                /// Double-precision hyperbolic cosine.
    static double               Cosh(double f);

                                /// Single-precision hyperbolic tangent.
    static float                Tanh(float f);
                                /// Double-precision hyperbolic tangent.
    static double               Tanh(double f);

                                /// Single-precision inverse sine in radians; input is clamped to [-1, 1] to avoid a silent NaN.
    static float                ASin(float a);
                                /// Double-precision inverse sine in radians; input is clamped to [-1, 1] to avoid a silent NaN.
    static double               ASin(double a);
                                /// Fast approximate inverse sine in radians; input is clamped to [-1, 1], with approximately 6.76e-5 radians maximum observed absolute error for inputs in [-1, 1].
    static float                ASinFast(float a);

                                /// Single-precision inverse cosine in radians; input is clamped to [-1, 1] to avoid a silent NaN.
    static float                ACos(float a);
                                /// Double-precision inverse cosine in radians; input is clamped to [-1, 1] to avoid a silent NaN.
    static double               ACos(double a);
                                /// Fast approximate inverse cosine in radians; input is clamped to [-1, 1], with approximately 6.76e-5 radians maximum observed absolute error for inputs in [-1, 1].
    static float                ACosFast(float a);

                                /// Single-precision inverse tangent in radians.
    static float                ATan(float a);
                                /// Double-precision inverse tangent in radians.
    static double               ATan(double a);
                                /// Fast approximate inverse tangent in radians, with approximately 1.52e-7 radians maximum observed absolute error.
    static float                ATanFast(float a);

                                /// Single-precision two-argument inverse tangent in radians.
    static float                ATan2(float y, float x);
                                /// Double-precision two-argument inverse tangent in radians.
    static double               ATan2(double y, double x);
                                /// Fast approximate two-argument inverse tangent in radians, with approximately 2.42e-7 radians maximum observed absolute error.
    static float                ATan2Fast(float y, float x);

                                /// Single-precision inverse hyperbolic sine.
    static float                ASinh(float f);
                                /// Double-precision inverse hyperbolic sine.
    static double               ASinh(double f);

                                /// Single-precision inverse hyperbolic cosine.
    static float                ACosh(float f);
                                /// Double-precision inverse hyperbolic cosine.
    static double               ACosh(double f);

                                /// Single-precision inverse hyperbolic tangent.
    static float                ATanh(float f);
                                /// Double-precision inverse hyperbolic tangent.
    static double               ATanh(double f);

                                /// Single-precision e raised to the power f.
    static float                Exp(float f);
                                /// Double-precision e raised to the power f.
    static double               Exp(double f);
                                /// Fast approximate e raised to the power f, with approximately 7.85e-5 maximum observed relative error for inputs in [-87, 87]; inputs outside this range use Exp.
    static float                ExpFast(float f);

                                /// Single-precision 2 raised to the power f.
    static float                Exp2(float f);
                                /// Double-precision 2 raised to the power f.
    static double               Exp2(double f);

                                /// Single-precision natural logarithm.
    static float                Log(float f);
                                /// Double-precision natural logarithm.
    static double               Log(double f);
                                /// Fast approximate natural logarithm, with approximately 4.49e-4 maximum observed absolute error for positive normal inputs; other inputs use Log.
    static float                LogFast(float f);

                                /// Single-precision natural logarithm of 1 + f, accurate near zero.
    static float                LogOnePlus(float f);
                                /// Double-precision natural logarithm of 1 + f, accurate near zero.
    static double               LogOnePlus(double f);

                                /// Single-precision base-2 logarithm.
    static float                Log2(float f);
                                /// Double-precision base-2 logarithm.
    static double               Log2(double f);
                                /// Fast approximate base-2 logarithm, with approximately 6.48e-4 maximum observed absolute error for positive normal inputs.
    static float                Log2Fast(float f);

                                /// Single-precision base-2 logarithm of 1 + f, accurate near zero.
    static float                Log2OnePlus(float f);
                                /// Double-precision base-2 logarithm of 1 + f, accurate near zero.
    static double               Log2OnePlus(double f);

                                /// Single-precision base-10 logarithm.
    static float                Log10(float f);
                                /// Double-precision base-10 logarithm.
    static double               Log10(double f);
                                /// Fast approximate base-10 logarithm, with approximately 1.96e-4 maximum observed absolute error for positive normal inputs.
    static float                Log10Fast(float f);

                                /// Single-precision x raised to the power y.
    static float                Pow(float x, float y);
                                /// Double-precision x raised to the power y.
    static double               Pow(double x, double y);
                                /// Fast approximate x raised to the power y for positive normal x, with approximately 3.60e-3 maximum observed relative error for x in [0.125, 8] and y in [-8, 8].
    static float                PowFast(float x, float y);

                                /// Single-precision f multiplied by 2 raised to the integer exponent. (f * 2^exponent)
    static float                Ldexp(float f, int exponent);
                                /// Double-precision f multiplied by 2 raised to the integer exponent. (f * 2^exponent)
    static double               Ldexp(double f, int exponent);

                                /// Decomposes a single-precision value into a normalized fraction and an integral power of two. (f == fraction * 2^exponent)
    static float                Frexp(float f, int &exponent);
                                /// Decomposes a double-precision value into a normalized fraction and an integral power of two. (f == fraction * 2^exponent)
    static double               Frexp(double f, int &exponent);

                                /// Integral base-2 logarithm of a positive normal finite floating point value.
    static int                  ILog2(float f);
                                /// Integral base-2 logarithm of a positive integer value.
    static int                  ILog2(int i);

                                /// Minumum number of bits required to represent ceil(f), where f is positive, normal and finite.
    static int                  BitsForFloat(float f);
                                /// Minumum number of bits required to represent a positive integer i.
    static int                  BitsForInteger(int i);

                                /// Rounds x down to the largest power of 2 less than or equal to x. Requires x > 0.
    static uint32_t             RoundDownPowerOfTwo(uint32_t x);
                                /// Rounds x up to the smallest power of 2 greater than or equal to x. Requires x in [1, 0x80000000u].
    static uint32_t             RoundUpPowerOfTwo(uint32_t x);

                                /// Returns the absolute value of the integer value (for reference only). Requires x != INT_MIN.
    static int                  Abs(int x);
                                /// Returns the absolute value of the floating point value.
    static float                Abs(float f);
                                /// Returns the absolute value of the double-precision floating point value.
    static double               Abs(double d);

                                /// Returns the largest integer that is less than or equal to the given value.
    static float                Floor(float f);
                                /// Double-precision floor.
    static double               Floor(double d);
                                /// Returns the smallest integer that is greater than or equal to the given value.
    static float                Ceil(float f);
                                /// Double-precision ceiling.
    static double               Ceil(double d);
                                /// Returns the nearest integer; halfway cases round toward positive infinity.
    static float                Round(float f);
                                /// Double-precision nearest integer; halfway cases round toward positive infinity.
    static double               Round(double d);
                                /// Returns f - floor(f).
    static float                Fract(float f);
                                /// Returns d - floor(d).
    static double               Fract(double d);

                                /// Float to int conversion, truncated toward zero and clamped to the representable range. NaN maps to the minimum value.
    static int                  Ftoi(float f);
                                /// Float to char conversion, truncated toward zero and clamped to the representable range. NaN maps to the minimum value.
    static int8_t               Ftoi8(float f);
                                /// Float to short conversion, truncated toward zero and clamped to the representable range. NaN maps to the minimum value.
    static int16_t              Ftoi16(float f);
                                /// Float to unsigned short conversion, truncated toward zero and clamped to the representable range. NaN maps to zero.
    static uint16_t             Ftoui16(float f);
                                /// Float to byte conversion, truncated toward zero and clamped to the range [0, 255]. NaN maps to zero.
    static byte                 Ftob(float f);

                                /// Converts an 8-bit signed normalized integer to [-1, 1], mapping both -128 and -127 to -1.
    static float                SNorm8ToFloat(int8_t value);
                                /// Converts a float to the symmetric 8-bit signed normalized range [-127, 127]. NaN maps to zero.
    static int8_t               FloatToSNorm8(float value);
                                /// Converts a 16-bit signed normalized integer to [-1, 1], mapping both -32768 and -32767 to -1.
    static float                SNorm16ToFloat(int16_t value);
                                /// Converts a float to the symmetric 16-bit signed normalized range [-32767, 32767]. NaN maps to zero.
    static int16_t              FloatToSNorm16(float value);

                                /// Returns factorial number without recursive manner.
    static double               Factorial(unsigned int n);

                                /// Snaps the value to the nearest multiple of the snap size.
    static float                Snap(float value, float snapSize);

                                /// Returns normalized angle in range [0, 360).
    static float                AngleNormalize360(float angle);
                                /// Returns normalized angle in range (-180, 180].
    static float                AngleNormalize180(float angle);
                                /// Returns smallest difference (-180, 180] between two angles.
    static float                AngleDelta(float angle1, float angle2);
                                /// Returns nearest angle in range [baseAngle - 180, baseAngle + 180].
    static float                SyncAngle(float baseAngle, float angle);

                                /// Flip angle in x-axis.
    static float                FlipAngleX(float angle);
                                /// Flip angle in y-axis.
    static float                FlipAngleY(float angle);

                                /// Converts a float to a bit representation with the specified exponent and mantissa sizes.
    static int                  FloatToBits(float f, int exponentBits, int mantissaBits);
                                /// Converts a bit representation with the specified exponent and mantissa sizes to a float.
    static float                BitsToFloat(int i, int exponentBits, int mantissaBits);

                                /// Returns the linearly interpolated value between p0 and p1.
                                /// Values of t outside [0, 1] perform extrapolation.
    template <typename T> 
    static T                    Lerp(const T p0, const T p1, float t);
                                /// Returns linearly interpolated value between byte values p0 and p1.
                                /// t is a Q0.8 fractional parameter in range [0, 255] (x = t / 256).
    static int                  FixedLerp(int p0, int p1, int t);

                                /// Returns the cubic interpolated value between p1 and p2 using p0 and p3 as control points.
                                /// Values of t outside [0, 1] perform extrapolation.
    template <typename T> 
    static T                    Cerp(const T p0, const T p1, const T p2, const T p3, float t);
                                /// Returns cubic interpolated value for the byte control points p0, p1, p2 and p3.
                                /// t is a Q0.7 fractional parameter in range [0, 127] (x = t / 128).
                                /// The result is not clamped to the byte range.
    static int                  FixedCerp(int p0, int p1, int p2, int p3, int t);

                                /// Remaps a value from one range to another, clamping it to the target range endpoints.
                                /// Reversed source and target ranges are supported. Requires sourceBegin != sourceEnd.
    static float                RemapRangeClamped(float value, float sourceBegin, float sourceEnd, float targetBegin = 0.0f, float targetEnd = 1.0f);

                                /// Returns a smooth Hermite transition from 0 to 1 as x moves from edge0 to edge1.
                                /// Returns 0 when x <= edge0 and 1 when x >= edge1. Requires edge0 < edge1.
    static float                SmoothStep(float edge0, float edge1, float x);

                                /// Solves a*x^2 + b*x + c = 0 for its distinct real roots.
                                /// Roots are sorted in ascending order. A zero leading coefficient falls back
                                /// to the corresponding lower-degree equation. Tolerance merges nearby roots.
                                /// On failure or when no real root exists, the output parameters are left unchanged.
                                /// @return The number of distinct real roots, from zero to two.
    static int                  SolveRealQuadratic(float a, float b, float c, float &x1, float &x2, float tolerance = 1e-6f);

                                /// Solves a*x^3 + b*x^2 + c*x + d = 0 for its distinct real roots.
                                /// Roots are sorted in ascending order. Numerically insignificant leading
                                /// coefficients fall back to the corresponding lower-degree equation.
                                /// On failure, the output parameters are left unchanged.
                                /// @return The number of distinct real roots, from zero to three.
    static int                  SolveRealCubic(float a, float b, float c, float d, float &x1, float &x2, float &x3, float tolerance = 1e-6f);
};

BE_INLINE bool Math::IsInf(float f) {
    return IEEE_FLT_IS_INF(f);
}

BE_INLINE bool Math::IsInf(double f) {
    return IEEE_DBL_IS_INF(f);
}

BE_INLINE bool Math::IsFinite(float f) {
    return !IEEE_FLT_IS_NON_FINITE(f);
}

BE_INLINE bool Math::IsFinite(double f) {
    return !IEEE_DBL_IS_NON_FINITE(f);
}

BE_INLINE bool Math::IsSubnormal(float f) {
    return IEEE_FLT_IS_DENORMAL(f);
}

BE_INLINE bool Math::IsSubnormal(double f) {
    return IEEE_DBL_IS_DENORMAL(f);
}

BE_INLINE float Math::Sqrt(float x) {
    return (x >= 0.0f) ? sqrtf(x) : 0.0f;
}

BE_INLINE double Math::Sqrt(double x) {
    return (x >= 0.0) ? sqrt(x) : 0.0;
}

BE_INLINE float Math::SqrtFast(float x) {
#if defined(HAVE_X86_SSE_INTRIN)
    const __m128 value = _mm_set_ss(x);
    return _mm_cvtss_f32(_mm_mul_ss(value, _mm_rsqrt_ss(value)));
#elif defined(HAVE_ARM_NEON_INTRIN)
    const float32x2_t value = vdup_n_f32(x);
    return x * vget_lane_f32(vrsqrte_f32(value), 0);
#else
    return x * InvSqrtFast(x);
#endif
}

BE_INLINE float Math::InvSqrt(float x) {
    return (x >= std::numeric_limits<float>::min()) ? 1.0f / sqrtf(x) : INFINITY;
}

BE_INLINE double Math::InvSqrt(double x) {
    return (x >= std::numeric_limits<double>::min()) ? 1.0 / sqrt(x) : std::numeric_limits<double>::infinity();
}

// http://www.lomont.org/papers/2003/InvSqrt.pdf
BE_INLINE float Math::InvSqrtFast(float x) {
    int32_t i = *reinterpret_cast<int32_t *>(&x);   // Get bits for floating point value
    i = 0x5f375a86 - (i >> 1);                      // Initial guess for Newton's method 
    float r = *reinterpret_cast<float *>(&i);       // Convert bits back to float
    r = r * (1.5008907f - ((x * r) * r) * 0.5f);    // Minimax bias halves the maximum relative error without extra work
    return r;
}

BE_INLINE float Math::Sin(float a) {
    return sinf(a);
}

BE_INLINE double Math::Sin(double a) {
    return sin(a);
}

BE_INLINE float Math::SinFast(float a) {
    a -= floorf(a * InvTwoPi + 0.5f) * TwoPi;
    const uint32_t signBit = *reinterpret_cast<const uint32_t *>(&a) & 0x80000000u;
    a = fabsf(a);
    a = Min(a, Pi - a);

    const float s = a * a;
    float result = a * (((((-2.39e-08f * s + 2.7526e-06f) * s - 1.98409e-04f) * s + 8.3333315e-03f) * s - 1.666666664e-01f) * s + 1.0f);
    *reinterpret_cast<uint32_t *>(&result) |= signBit;
    return result;
}

BE_INLINE float Math::Cos(float a) {
    return cosf(a);
}

BE_INLINE double Math::Cos(double a) {
    return cos(a);
}

BE_INLINE float Math::CosFast(float a) {
    return SinFast(HalfPi - a);
}

BE_INLINE void Math::SinCos(float a, float &s, float &c) {
    s = sinf(a);
    c = cosf(a);
}

BE_INLINE void Math::SinCos(double a, double &s, double &c) {
    s = sin(a);
    c = cos(a);
}

BE_INLINE void Math::SinCosFast(float a, float &s, float &c) {
    a -= floorf(a * InvTwoPi + 0.5f) * TwoPi;
    const uint32_t sinSignBit = *reinterpret_cast<const uint32_t *>(&a) & 0x80000000u;
    a = fabsf(a);
    const float cosSign = HalfPi - a;
    const uint32_t cosSignBit = *reinterpret_cast<const uint32_t *>(&cosSign) & 0x80000000u;
    a = Min(a, Pi - a);

    const float t = a * a;
    s = a * (((((-2.39e-08f * t + 2.7526e-06f) * t - 1.98409e-04f) * t + 8.3333315e-03f) * t - 1.666666664e-01f) * t + 1.0f);
    c = ((((-2.605e-07f * t + 2.47609e-05f) * t - 1.3888397e-03f) * t + 4.16666418e-02f) * t - 4.999999963e-01f) * t + 1.0f;

    uint32_t &sinBits = *reinterpret_cast<uint32_t *>(&s);
    sinBits = (sinBits & 0x7fffffffu) | sinSignBit;
    uint32_t &cosBits = *reinterpret_cast<uint32_t *>(&c);
    cosBits = (cosBits & 0x7fffffffu) | cosSignBit;
}

BE_INLINE float Math::Tan(float a) {
    return tanf(a);
}

BE_INLINE double Math::Tan(double a) {
    return tan(a);
}

BE_INLINE float Math::TanFast(float a) {
    a -= floorf(a * InvPi) * Pi;
    const float signedDistanceToPole = HalfPi - a;
    const uint32_t signBit = *reinterpret_cast<const uint32_t *>(&signedDistanceToPole) & 0x80000000u;
    a = fabsf(signedDistanceToPole);
    const float reciprocalSelector = a - OneFourthPi;
    const uint32_t reciprocalMask = 0u - (*reinterpret_cast<const uint32_t *>(&reciprocalSelector) >> 31);
    a = Min(a, HalfPi - a);

    const float t = a * a;
    // Low-order Pade approximation preserves the previous accuracy with fewer dependent operations.
    const float numerator = a * (1.0f - 0.0952380952f * t);
    const float denominator = (0.00952380952f * t - 0.428571429f) * t + 1.0f;
    const uint32_t numeratorBits = *reinterpret_cast<const uint32_t *>(&numerator);
    const uint32_t denominatorBits = *reinterpret_cast<const uint32_t *>(&denominator);
    const uint32_t divisionNumeratorBits = (numeratorBits & ~reciprocalMask) | (denominatorBits & reciprocalMask);
    const uint32_t divisionDenominatorBits = (denominatorBits & ~reciprocalMask) | (numeratorBits & reciprocalMask);
    const float divisionNumerator = *reinterpret_cast<const float *>(&divisionNumeratorBits);
    const float divisionDenominator = *reinterpret_cast<const float *>(&divisionDenominatorBits);
    float result = divisionNumerator / divisionDenominator;

    uint32_t &resultBits = *reinterpret_cast<uint32_t *>(&result);
    resultBits = (resultBits & 0x7fffffffu) | signBit;
    return result;
}

BE_INLINE float Math::Sinh(float a) {
    return sinhf(a);
}

BE_INLINE double Math::Sinh(double a) {
    return sinh(a);
}

BE_INLINE float Math::Cosh(float a) {
    return coshf(a);
}

BE_INLINE double Math::Cosh(double a) {
    return cosh(a);
}

BE_INLINE float Math::Tanh(float a) {
    return tanhf(a);
}

BE_INLINE double Math::Tanh(double a) {
    return tanh(a);
}

BE_INLINE float Math::ASin(float a) {
    if (a <= -1.0f) {
        return -HalfPi;
    }
    if (a >= 1.0f) {
        return HalfPi;
    }
    return asinf(a);
}

BE_INLINE double Math::ASin(double a) {
    if (a <= -1.0) {
        return -DoubleHalfPi;
    }
    if (a >= 1.0) {
        return DoubleHalfPi;
    }
    return asin(a);
}

BE_INLINE float Math::ASinFast(float a) {
    if (IEEE_FLT_SIGNBITSET(a)) {
        if (a <= -1.0f) {
            return -HalfPi;
        }
        a = fabs(a);
        return (((-0.0187293f * a + 0.0742610f) * a - 0.2121144f) * a + 1.5707288f) * sqrt(1.0f - a) - HalfPi;
    } else {
        if (a >= 1.0f) {
            return HalfPi;
        }
        return HalfPi - (((-0.0187293f * a + 0.0742610f) * a - 0.2121144f) * a + 1.5707288f) * sqrt(1.0f - a);
    }
}

BE_INLINE float Math::ACos(float a) {
    if (a <= -1.0f) {
        return Pi;
    }
    if (a >= 1.0f) {
        return 0.0f;
    }
    return acosf(a);
}

BE_INLINE double Math::ACos(double a) {
    if (a <= -1.0) {
        return DoublePi;
    }
    if (a >= 1.0) {
        return 0.0;
    }
    return acos(a);
}

BE_INLINE float Math::ACosFast(float a) {
    if (IEEE_FLT_SIGNBITSET(a)) {
        if (a <= -1.0f) {
            return Pi;
        }
        a = fabs(a);
        return Pi - (((-0.0187293f * a + 0.0742610f) * a - 0.2121144f) * a + 1.5707288f) * sqrt(1.0f - a);
    } else {
        if (a >= 1.0f) {
            return 0.0f;
        }
        return (((-0.0187293f * a + 0.0742610f) * a - 0.2121144f) * a + 1.5707288f) * sqrt(1.0f - a);
    }
}

BE_INLINE float Math::ATan(float a) {
    return atanf(a);
}

BE_INLINE double Math::ATan(double a) {
    return atan(a);
}

BE_INLINE float Math::ATanFast(float a) {
    float s;

    if (fabs(a) > 1.0f) {
        a = 1.0f / a;
        s = a * a;
        s = - (((((((((0.0028662257f * s - 0.0161657367f) * s + 0.0429096138f) * s - 0.0752896400f)
                * s + 0.1065626393f) * s - 0.1420889944f) * s + 0.1999355085f) * s - 0.3333314528f) * s) + 1.0f) * a;
        if (IEEE_FLT_SIGNBITSET(a)) {
            return s - HalfPi;
        } else {
            return s + HalfPi;
        }
    } else {
        s = a * a;
        return (((((((((0.0028662257f * s - 0.0161657367f) * s + 0.0429096138f) * s - 0.0752896400f)
                  * s + 0.1065626393f) * s - 0.1420889944f) * s + 0.1999355085f) * s - 0.3333314528f) * s) + 1.0f) * a;
    }
}

BE_INLINE float Math::ATan2(float y, float x) {
    return atan2f(y, x);
}

BE_INLINE double Math::ATan2(double y, double x) {
    return atan2(y, x);
}

BE_INLINE float Math::ATan2Fast(float y, float x) {
    float a, s;

    if (fabs(y) > fabs(x)) {
        a = x / y;
        s = a * a;
        s = - (((((((((0.0028662257f * s - 0.0161657367f) * s + 0.0429096138f) * s - 0.0752896400f)
                 * s + 0.1065626393f) * s - 0.1420889944f) * s + 0.1999355085f) * s - 0.3333314528f) * s) + 1.0f) * a;
        if (IEEE_FLT_SIGNBITSET(y)) {
            return s - HalfPi;
        } else {
            return s + HalfPi;
        }
    } else {
        a = y / x;
        if (a != a) {
            // Preserve atan2 semantics for 0 / 0, infinity / infinity and NaN inputs.
            return atan2f(y, x);
        }
        s = a * a;
        s = (((((((((0.0028662257f * s - 0.0161657367f) * s + 0.0429096138f) * s - 0.0752896400f)
               * s + 0.1065626393f) * s - 0.1420889944f) * s + 0.1999355085f) * s - 0.3333314528f) * s) + 1.0f) * a;
        if (IEEE_FLT_SIGNBITSET(x)) {
            return IEEE_FLT_SIGNBITSET(y) ? s - Pi : s + Pi;
        }
        return s;
    }
}

BE_INLINE float Math::ASinh(float a) {
    return asinhf(a);
}

BE_INLINE double Math::ASinh(double a) {
    return asinh(a);
}

BE_INLINE float Math::ACosh(float a) {
    return acoshf(a);
}

BE_INLINE double Math::ACosh(double a) {
    return acosh(a);
}

BE_INLINE float Math::ATanh(float a) {
    return atanhf(a);
}

BE_INLINE double Math::ATanh(double a) {
    return atanh(a);
}

BE_INLINE float Math::Exp(float f) {
    return expf(f);
}

BE_INLINE double Math::Exp(double f) {
    return exp(f);
}

BE_INLINE float Math::ExpFast(float f) {
    const uint32_t magnitude = *reinterpret_cast<const uint32_t *>(&f) & 0x7fffffffu;
    if (magnitude > 0x42ae0000u) {
        return Exp(f);
    }

    const float scaled = f * 1.44269504088896340f;
    const float biased = scaled + 12582912.0f;
    const int exponent = *reinterpret_cast<const int *>(&biased) - 0x4b400000;
    const float exponentFloat = biased - 12582912.0f;

    const float x = f - exponentFloat * Ln2;
    const float polynomial = (((0.1656684234f * x + 0.5049632642f) * x + 1.0001641858f) * x + 0.9999280735f);
    const int exponentBits = (exponent + IEEE_FLT_EXPONENT_BIAS) << IEEE_FLT_MANTISSA_BITS;
    const float scale = *reinterpret_cast<const float *>(&exponentBits);
    return scale * polynomial;
}

BE_INLINE float Math::Exp2(float f) {
    return exp2f(f);
}

BE_INLINE double Math::Exp2(double f) {
    return exp2(f);
}

BE_INLINE float Math::Log(float f) {
    return logf(f);
}

BE_INLINE double Math::Log(double f) {
    return log(f);
}

BE_INLINE float Math::LogFast(float f) {
    int i = *reinterpret_cast<int *>(&f);
    if (static_cast<uint32_t>(i) - 0x00800000u > 0x7effffffu) {
        return Log(f);
    }

    const int exponent = ((i >> IEEE_FLT_MANTISSA_BITS) & ((1 << IEEE_FLT_EXPONENT_BITS) - 1)) - IEEE_FLT_EXPONENT_BIAS;
    i = (i & ((1 << IEEE_FLT_MANTISSA_BITS) - 1)) | ((IEEE_FLT_EXPONENT_BIAS - 1) << IEEE_FLT_MANTISSA_BITS);
    const float y = *reinterpret_cast<float *>(&i) * SqrtTwo - 1.0f;
    // Cubic minimax trades a small amount of accuracy for one fewer multiply-add step.
    float result = (((0.31024916f * y - 0.52746093f) * y + 1.00204391f) * y + 0.34697788f);
    result += Ln2 * static_cast<float>(exponent);
    return result;
}

BE_INLINE float Math::LogOnePlus(float f) {
    return log1pf(f);
}

BE_INLINE double Math::LogOnePlus(double f) {
    return log1p(f);
}

BE_INLINE float Math::Log2(float f) {
    return log2f(f);
}

BE_INLINE double Math::Log2(double f) {
    return log2(f);
}

BE_INLINE float Math::Log2Fast(float f) {
    return LogFast(f) * 1.44269504088896340f;
}

BE_INLINE float Math::Log2OnePlus(float f) {
    return LogOnePlus(f) / Ln2;
}

BE_INLINE double Math::Log2OnePlus(double f) {
    return LogOnePlus(f) / DoubleLn2;
}

BE_INLINE float Math::Log10(float f) {
    return log10f(f);
}

BE_INLINE double Math::Log10(double f) {
    return log10(f);
}

BE_INLINE float Math::Log10Fast(float f) {
    return LogFast(f) * 0.43429448190325183f;
}

BE_INLINE float Math::Pow(float x, float y) {
    return powf(x, y);
}

BE_INLINE double Math::Pow(double x, double y) {
    return pow(x, y);
}

BE_INLINE float Math::PowFast(float x, float y) {
    return ExpFast(y * LogFast(x));
}

BE_INLINE float Math::Ldexp(float f, int exponent) {
    return ldexpf(f, exponent);
}

BE_INLINE double Math::Ldexp(double f, int exponent) {
    return ldexp(f, exponent);
}

BE_INLINE float Math::Frexp(float f, int &exponent) {
    return frexpf(f, &exponent);
}

BE_INLINE double Math::Frexp(double f, int &exponent) {
    return frexp(f, &exponent);
}

BE_INLINE int Math::ILog2(float f) {
    assert(f >= std::numeric_limits<float>::min() && f <= std::numeric_limits<float>::max());
    return (((*reinterpret_cast<int32_t *>(&f)) >> IEEE_FLT_MANTISSA_BITS) & ((1 << IEEE_FLT_EXPONENT_BITS) - 1)) - IEEE_FLT_EXPONENT_BIAS;
}

BE_INLINE int Math::ILog2(int i) {
    assert(i > 0);
    return static_cast<int>(FloorLog2(static_cast<uint32_t>(i)));
}

BE_INLINE int Math::BitsForFloat(float f) {
    assert(f >= std::numeric_limits<float>::min() && f <= std::numeric_limits<float>::max());
    if (f <= 1.0f) {
        return 1;
    }
    return ILog2(ceilf(f)) + 1;
}

BE_INLINE int Math::BitsForInteger(int i) {
    assert(i > 0);
    return ILog2(i) + 1;
}

BE_INLINE uint32_t Math::RoundDownPowerOfTwo(uint32_t x) {
    assert(x > 0);

    x |= x >> 1;
    x |= x >> 2;
    x |= x >> 4;
    x |= x >> 8;
    x |= x >> 16;
    x >>= 1;
    x++;
    return x;
}

BE_INLINE uint32_t Math::RoundUpPowerOfTwo(uint32_t x) {
    assert(x > 0 && x <= 0x80000000u);

    x--;
    x |= x >> 1;
    x |= x >> 2;
    x |= x >> 4;
    x |= x >> 8;
    x |= x >> 16;
    x++;
    return x;
}

BE_INLINE int Math::Abs(int x) {
    assert(x != std::numeric_limits<int>::min());
    return x < 0 ? -x : x;
}

BE_INLINE float Math::Abs(float f) {
    return std::abs(f);
}

BE_INLINE double Math::Abs(double d) {
    return std::abs(d);
}

BE_INLINE float Math::Floor(float f) {
    return floorf(f);
}

BE_INLINE double Math::Floor(double d) {
    return std::floor(d);
}

BE_INLINE float Math::Ceil(float f) {
    return ceilf(f);
}

BE_INLINE double Math::Ceil(double d) {
    return std::ceil(d);
}

BE_INLINE float Math::Fract(float f) {
    return f - floorf(f);
}

BE_INLINE double Math::Fract(double d) {
    return d - std::floor(d);
}

BE_INLINE float Math::Round(float f) {
    return floorf(f + 0.5f);
}

BE_INLINE double Math::Round(double d) {
    // Compare the fractional part to avoid rounding d + 0.5 across an integer or halfway boundary.
    const double integral = std::floor(d);
    return integral + (d - integral >= 0.5 ? 1.0 : 0.0);
}

BE_INLINE int Math::Ftoi(float f) {
    constexpr float lowerBound = static_cast<float>(std::numeric_limits<int>::min());
    constexpr float upperBound = static_cast<float>(std::numeric_limits<int>::max());

    // The negated ordered comparison intentionally maps NaN to the lower bound.
    if (!(f > lowerBound)) {
        return std::numeric_limits<int>::min();
    }
    if (f >= upperBound) {
        return std::numeric_limits<int>::max();
    }
    return static_cast<int>(f);
}

BE_INLINE int8_t Math::Ftoi8(float f) {
#ifdef HAVE_X86_SSE_INTRIN
    __m128 x = _mm_load_ss(&f);
    x = _mm_max_ss(x, SIMD_4::F4_min_char);
    x = _mm_min_ss(x, SIMD_4::F4_max_char);
    return static_cast<int8_t>(_mm_cvttss_si32(x));
#else
    // Clamp before conversion so out-of-range conversion cannot occur.
    // The negated ordered comparison intentionally maps NaN to the lower bound.
    if (!(f > -128.0f)) {
        return -128;
    }
    if (f >= 127.0f) {
        return 127;
    }
    return static_cast<int8_t>(f);
#endif
}

BE_INLINE int16_t Math::Ftoi16(float f) {
#ifdef HAVE_X86_SSE_INTRIN
    __m128 x = _mm_load_ss(&f);
    x = _mm_max_ss(x, SIMD_4::F4_min_short);
    x = _mm_min_ss(x, SIMD_4::F4_max_short);
    return static_cast<int16_t>(_mm_cvttss_si32(x));
#else
    // Clamp before conversion so out-of-range conversion cannot occur.
    // The negated ordered comparison intentionally maps NaN to the lower bound.
    if (!(f > -32768.0f)) {
        return -32768;
    }
    if (f >= 32767.0f) {
        return 32767;
    }
    return static_cast<int16_t>(f);
#endif
}

BE_INLINE float Math::SNorm8ToFloat(int8_t value) {
    return Max(-1.0f, value * (1.0f / 127.0f));
}

BE_INLINE int8_t Math::FloatToSNorm8(float value) {
    value = value != value ? 0.0f : Clamp(value, -1.0f, 1.0f);
    value *= 127.0f;
    return static_cast<int8_t>(value + (value >= 0.0f ? 0.5f : -0.5f));
}

BE_INLINE float Math::SNorm16ToFloat(int16_t value) {
    return Max(-1.0f, value * (1.0f / 32767.0f));
}

BE_INLINE int16_t Math::FloatToSNorm16(float value) {
    value = value != value ? 0.0f : Clamp(value, -1.0f, 1.0f);
    value *= 32767.0f;
    return static_cast<int16_t>(value + (value >= 0.0f ? 0.5f : -0.5f));
}

BE_INLINE uint16_t Math::Ftoui16(float f) {
    // Clamp before conversion so out-of-range conversion cannot occur.
    // The negated ordered comparison intentionally maps NaN to zero.
    if (!(f > 0.0f)) {
        return 0;
    }
    if (f >= 65535.0f) {
        return 65535;
    }
    return static_cast<uint16_t>(f);
}

BE_INLINE byte Math::Ftob(float f) {
#ifdef HAVE_X86_SSE_INTRIN
    // If a converted result is negative the value (0) is returned and if the
    // converted result is larger than the maximum byte the value (255) is returned.
    __m128 x = _mm_load_ss(&f);
    x = _mm_max_ss(x, SIMD_4::F4_zero);
    x = _mm_min_ss(x, SIMD_4::F4_255);
    return static_cast<byte>(_mm_cvttss_si32(x));
#else
    // Clamp before conversion so out-of-range conversion cannot occur.
    // The negated ordered comparison intentionally maps NaN to zero.
    if (!(f > 0.0f)) {
        return 0;
    }
    if (f >= 255.0f) {
        return 255;
    }
    return static_cast<byte>(f);
#endif
}

BE_INLINE double Math::Factorial(unsigned int n) {
    const double table[16] = { 1., 1., 2., 6., 24., 120., 720., 5040., 40320., 362880., 3628800., 39916800., 479001600., 6227020800., 87178291200., 1307674368000. };

    // 171! exceeds the maximum finite double. Avoid excessive work for very large inputs.
    if (n > 170) {
        return std::numeric_limits<double>::infinity();
    }

    double result = table[(n > 15) ? 15 : n];

    while (n >= 16) {
        result = result * double(n);
        n--;
    }
    return result;
}

BE_INLINE float Math::Snap(float value, float snapSize) {
    assert(snapSize > 0);
    return Math::Round(value / snapSize) * snapSize;
}

BE_INLINE float Math::AngleNormalize360(float angle) {
    if ((angle >= 360.0f) || (angle < 0.0f)) {
        angle -= floorf(angle / 360.0f) * 360.0f;
    }
    return angle;
}

BE_INLINE float Math::AngleNormalize180(float angle) {
    angle = AngleNormalize360(angle);
    if (angle > 180.0f) {
        angle -= 360.0f;
    }
    return angle;
}

BE_INLINE float Math::AngleDelta(float angle1, float angle2) {
    return AngleNormalize180(angle1 - angle2);
}

BE_INLINE float Math::SyncAngle(float baseAngle, float angle) {
    return Math::Round((baseAngle - angle) / 360.0f) * 360.0f + angle;
}

BE_INLINE float Math::FlipAngleX(float angle) {
    float s, c;
    SinCos(angle, s, c);
    return ATan2(s, -c);
}

BE_INLINE float Math::FlipAngleY(float angle) {
    float s, c;
    SinCos(angle, s, c);
    return ATan2(-s, c);
}

template <typename T>
BE_INLINE T Math::Lerp(const T p0, const T p1, float t) {
    return p0 + ((p1 - p0) * t); 
}

// Fixed point linear interpolation
// f(x) = ax + b
// p0: f(0)
// p1: f(1)
// t: Q0.8 interpolation parameter in range [0, 255]
BE_INLINE int Math::FixedLerp(int p0, int p1, int t) {
    assert(p0 >= 0 && p0 <= 255);
    assert(p1 >= 0 && p1 <= 255);
    assert(t >= 0 && t <= 255);

    constexpr int fractionBits = 8;

    // p0 : f(0) = b
    // p1 : f(1) = a + b
    //
    // a = p1 - p0
    // b = p0
    return ((p0 << fractionBits) + (p1 - p0) * t) >> fractionBits;
}

template <typename T>
BE_INLINE T Math::Cerp(const T p0, const T p1, const T p2, const T p3, float t) {
    T a = p3 - 3 * p2 + 3 * p1 - p0;
    T b = p2 - 2 * p1 + p0 - a; // simplified version of (-p3 + 4 * p2 - 5 * p1 + 2 * p0)
    T c = p2 - p0;
    T d = 2 * p1;
    return (t * (t * (t * a + b) + c) + d) * 0.5f;
}

// Fixed point cubic interpolation
// f(x) = ax^3 + bx^2 + cx + d
// p0: f(-1)
// p1: f(0)
// p2: f(1)
// p3: f(2)
// t: Q0.7 interpolation parameter in range [0, 127]
BE_INLINE int Math::FixedCerp(int p0, int p1, int p2, int p3, int t) {
    assert(p0 >= 0 && p0 <= 255);
    assert(p1 >= 0 && p1 <= 255);
    assert(p2 >= 0 && p2 <= 255);
    assert(p3 >= 0 && p3 <= 255);
    assert(t >= 0 && t <= 127);

    constexpr int fractionBits = 7;
    constexpr int scale = 1 << fractionBits;
    constexpr int scaleSquared = scale * scale;
    constexpr int scaleCubed = scaleSquared * scale;

    // Multiplication is used instead of signed left shifts because spline
    // coefficients can be negative even when all control points are byte values.
#if 0
    // Hermite cubic spline with 4 points
    // f'(x) = 3ax^2 + 2bx + c
    //
    // p1 : f(0) = d
    // p2 : f(1) = a + b + c + d 
    // p2 - p0 : f'(0) = c
    // p3 - p1 : f'(1) = 3a + 2b + c
    //
    // |  0  0  0  1 | | a |   | p1      |
    // |  1  1  1  1 | | b | = | p2      |
    // |  0  0  1  0 | | c |   | p2 - p0 |
    // |  3  2  1  0 | | d |   | p3 - p1 |
    //
    // |  2 -2  1  1 | | p1      |   | a | 
    // | -3  3 -2 -1 | | p2      | = | b |
    // |  0  0  1  0 | | p2 - p0 |   | c |
    // |  1  0  0  0 | | p3 - p1 |   | d |
    //
    // a = 2*p1 - 2*p2 + (p2 - p0) + (p3 - p1) = p3 - p2 + p1 - p0
    // b = -3*p1 + 3*p2 - 2*(p2 - p0) - (p3 - p1) = -p3 + p2 - 2*p1 + 2*p0
    // c = p2 - p0
    // d = p1
    int p01 = p0 - p1;
    int a = (p3 - p2) - p01;
    int b = p01 - a;
    int c = p2 - p0;
    int d = p1;
    int value = t * (t * (t * a + b * scale) + c * scaleSquared) + d * scaleCubed;
    return value >> (fractionBits * 3);
#else
    // Catmull-Rom cubic spline with 4 points
    // f'(x) = 3ax^2 + 2bx + c
    //
    // p1 : f(0) = d
    // p2 : f(1) = a + b + c + d
    // (p2 - p0)/2 : f'(0) = c
    // (p3 - p1)/2 : f'(1) = 3a + 2b + c
    //
    // |  0  0  0  1 | | a |   | p1      |
    // |  1  1  1  1 | | b | = | p2      |
    // |  0  0  2  0 | | c |   | p2 - p0 |
    // |  6  4  2  0 | | d |   | p3 - p1 |
    //
    //    |  4 -4  1  1 | | p1      |   | a | 
    // 1/2| -6  6 -2 -1 | | p2      | = | b |
    //    |  0  0  1  0 | | p2 - p0 |   | c |
    //    |  2  0  0  0 | | p3 - p1 |   | d |
    //
    // a = 4*p1 - 4*p2 + (p2 - p0) + (p3 - p1) = (p3 - 3*p2 + 3*p1 - p0) / 2
    // b = -6*p1 + 6*p2 - 2*(p2 - p0) - (p3 - p1) = (-p3 + 4*p2 - 5p1 + 2*p0) / 2
    // c = (p2 - p0) / 2
    // d = p1
    int a = p3 - 3 * p2 + 3 * p1 - p0;
    int b = p2 - 2 * p1 + p0 - a;
    int c = p2 - p0;
    int d = 2 * p1;

    int value = t * (t * (t * a + b * scale) + c * scaleSquared) + d * scaleCubed;
    return value >> (fractionBits * 3 + 1);
#endif
}

BE_INLINE float Math::RemapRangeClamped(float value, float sourceBegin, float sourceEnd, float targetBegin, float targetEnd) {
    assert(sourceBegin != sourceEnd);
    const float t = Clamp01((value - sourceBegin) / (sourceEnd - sourceBegin));
    return Lerp(targetBegin, targetEnd, t);
}

BE_INLINE float Math::SmoothStep(float edge0, float edge1, float x) {
    assert(edge0 < edge1);
    const float t = RemapRangeClamped(x, edge0, edge1);
    return t * t * (3.0f - 2.0f * t);
}

BE_NAMESPACE_END
