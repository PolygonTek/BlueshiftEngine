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

/*
-------------------------------------------------------------------------------

    Mat3x4 - 3x4 Matrix (row major)

    Affine transform matrix (assuming 4th row is [0 0 0 1])

-------------------------------------------------------------------------------
*/

#include "Core/Str.h"

BE_NAMESPACE_BEGIN

/// A 3-by-4 matrix for affine transform on 3 dimensional coordinates.
class BE_API Mat3x4 {
public:
    /// Specifies the height of this matrix.
    enum { Rows = 3 };

    /// Specifies the width of this matrix.
    enum { Cols = 4 };

    /// The default constructor does not initialize any members of this class.
    Mat3x4() = default;
    /// Constructs a Mat3x4 by explicitly specifying the three row vectors.
    Mat3x4(const Vec4 &row0, const Vec4 &row1, const Vec4 &row2);
    Mat3x4(const float xx, const float xy, const float xz, const float tx,
           const float yx, const float yy, const float yz, const float ty,
           const float zx, const float zy, const float zz, const float tz);
    Mat3x4(const Mat3 &rot, const Vec3 &pos);
    Mat3x4(const Vec3 &s, const Mat3 &rot, const Vec3 &pos);
    Mat3x4(const Mat3 &m);
    Mat3x4(const Mat4 &m);
    /// Constructs a Mat3x4 from a C array, to the value.
    explicit Mat3x4(const float *data);
    
                        /// Casts this Mat3x4 to a C array.
                        /// This function simply returns a C pointer view to this data structure.
    const float *       Ptr() const { return (const float *)&mat[0]; }
    float *             Ptr() { return (float *)&mat[0]; }
                        /// Casts this Mat3x4 to a C array.
                        /// This function simply returns a C pointer view to this data structure.
                        /// This function is identical to the member function Ptr().
                        operator const float *() const { return (const float *)&mat[0]; }
                        operator float *() { return (float *)&mat[0]; }

                        /// Accesses an element of this matrix.
    Vec4 &              At(int index) { return (*this)[index]; }
                        /// Accesses an element of this matrix using array notation.
    const Vec4 &        operator[](int index) const;
    Vec4 &              operator[](int index);

                        /// Unary operator + allows this structure to be used in an expression '+m'.
    const Mat3x4 &      operator+() const { return *this; }

                        /// Performs an unary negation of this matrix.
    Mat3x4              Negate() const & { return -(*this); }
    Mat3x4 &&           Negate() && { return -std::move(*this); }
                        /// Performs an unary negation of this matrix.
                        /// This function is identical to the member function Negate().
    Mat3x4              operator-() const &;
    Mat3x4 &&           operator-() &&;

                        /// Adds a matrix to this matrix.
    Mat3x4              Add(const Mat3x4 &m) const & { return *this + m; }
    Mat3x4 &&           Add(const Mat3x4 &m) && { *this += m; return std::move(*this); }
                        /// Adds a matrix to this matrix.
    Mat3x4              operator+(const Mat3x4 &rhs) const &;
    Mat3x4 &&           operator+(const Mat3x4 &rhs) && { *this += rhs; return std::move(*this); }

                        /// Subtracts a matrix from this matrix.
    Mat3x4              Sub(const Mat3x4 &m) const & { return *this - m; }
    Mat3x4 &&           Sub(const Mat3x4 &m) && { *this -= m; return std::move(*this); }
                        /// Subtracts a matrix from this matrix.
    Mat3x4              operator-(const Mat3x4 &rhs) const &;
    Mat3x4 &&           operator-(const Mat3x4 &rhs) && { *this -= rhs; return std::move(*this); }

                        /// Multiplies a matrix to this matrix.
    Mat3x4              Mul(const Mat3x4 &m) const & { return *this * m; }
    Mat3x4 &&           Mul(const Mat3x4 &m) && { *this *= m; return std::move(*this); }
                        /// Multiplies a matrix to this matrix.
                        /// This function is identical to the member function Mul().
    Mat3x4              operator*(const Mat3x4 &rhs) const &;
    Mat3x4 &&           operator*(const Mat3x4 &rhs) && { *this *= rhs; return std::move(*this); }

                        /// Multiplies this matrix by a scalar.
    Mat3x4              MulScalar(float s) const & { return *this * s; }
    Mat3x4 &&           MulScalar(float s) && { *this *= s; return std::move(*this); }
                        /// Multiplies this matrix by a scalar.
                        /// This function is identical to the member function MulScalar().
    Mat3x4              operator*(float rhs) const &;
    Mat3x4 &&           operator*(float rhs) && { *this *= rhs; return std::move(*this); }

                        /// Transforms the given vector by this matrix
    Vec4                MulVec(const Vec4 &v) const { return *this * v; }
                        /// Transforms the given vector by this matrix.
                        /// This function is identical to the member function MulVec().
    Vec4                operator*(const Vec4 &rhs) const;

                        /// Returns this->Transpose() * v
    Vec4                TransposedMulVec(const Vec4 &v) const;
                        /// Transforms the given vector by the given matrix in the order v * M (!= M * v).
    friend Vec4         operator*(const Vec4 &lhs, const Mat3x4 &rhs) { return rhs.TransposedMulVec(lhs); }

                        /// Assign from another matrix.
    Mat3x4 &            operator=(const Mat3x4 &rhs);
    Mat3x4 &            operator=(const Mat3 &rhs);

                        /// Adds a matrix to this matrix, in-place.
    Mat3x4 &            AddSelf(const Mat3x4 &m) { *this += m; return *this; }
                        /// Adds a matrix to this matrix, in-place.
                        /// This function is identical to the member function AddSelf().
    Mat3x4 &            operator+=(const Mat3x4 &rhs);

                        /// Subtracts a matrix from this matrix, in-place.
    Mat3x4 &            SubSelf(const Mat3x4 &m) { *this -= m; return *this; }
                        /// Subtracts a matrix from this matrix, in-place.
                        /// This function is identical to the member function SubSelf().
    Mat3x4 &            operator-=(const Mat3x4 &rhs);

                        /// Multiplies this matrix with the given matrix, in-place.
    Mat3x4 &            MulSelf(const Mat3x4 &m) { *this *= m; return *this; }
                        /// Multiplies this matrix with the given matrix, in-place.
                        /// This function is identical to the member function MulSelf().
    Mat3x4 &            operator*=(const Mat3x4 &rhs);
    
                        /// Multiplies this matrix with the given scalar, in-place.
    Mat3x4 &            MulScalarSelf(float s) { *this *= s; return *this; }
                        /// Multiplies this matrix with the given scalar, in-place.
                        /// This function is identical to the member function MulScalarSelf().
    Mat3x4 &            operator*=(float rhs);

                        /// Exact compare, no epsilon.
    bool                Equals(const Mat3x4 &a) const;
                        /// Compare with epsilon.
    bool                Equals(const Mat3x4 &a, const float epsilon) const;
                        /// Exact compare, no epsilon.
    bool                operator==(const Mat3x4 &rhs) const;
                        /// Exact compare, no epsilon.
    bool                operator!=(const Mat3x4 &rhs) const;

                        /// Tests if every element is finite.
    bool                IsFinite() const { return mat[0].IsFinite() && mat[1].IsFinite() && mat[2].IsFinite(); }
                        /// Tests if this is the identity matrix, up to the given epsilon.
    bool                IsIdentity(const float epsilon = MATRIX_EPSILON) const;

                        /// Returns the minimum component.
    float               MinComponent() const { return Min3(mat[0].MinComponent(), mat[1].MinComponent(), mat[2].MinComponent()); }
                        /// Returns the maximum component.
    float               MaxComponent() const { return Max3(mat[0].MaxComponent(), mat[1].MaxComponent(), mat[2].MaxComponent()); }
                        /// Returns the minimum absolute component.
    float               MinAbsComponent() const { return Min3(mat[0].MinAbsComponent(), mat[1].MinAbsComponent(), mat[2].MinAbsComponent()); }
                        /// Returns the maximum absolute component.
    float               MaxAbsComponent() const { return Max3(mat[0].MaxAbsComponent(), mat[1].MaxAbsComponent(), mat[2].MaxAbsComponent()); }

                        /// Sets all the element of this matrix to zero.
    void                SetZero();
                        /// Sets this matrix to equal the identity.
    void                SetIdentity();

                        /// Sets the translation part of this linear transformation matrix.
    void                SetTranslation(const Vec3 &translation);
                        /// Sets the rotation part of this linear transformation matrix.
    void                SetRotation(const Mat3 &rotation, bool keepScale);
                        /// Sets the scale part of this linear transformation matrix.
    void                SetScale(const Vec3 &scale, bool keepRotation);
                        /// Sets the translation and rotation part of this linear transformation matrix.
    void                SetTranslationRotation(const Vec3 &translation, const Mat3 &rotation, bool keepScale);
                        /// Sets the rotation and scale part of this linear transformation matrix.
    void                SetRotationScale(const Mat3 &rotation, const Vec3 &scale);
                        /// Sets linear transformation matrix which is a combination of translation, rotation and scale.
    void                SetTRS(const Vec3 &translation, const Mat3 &rotation, const Vec3 &scale);
                        /// Sets linear transformation matrix which is a combination of translation, rotation and scale.
    void                SetTQS(const Vec3 &translation, const Quat &rotation, const Vec3 &scale);
                        /// Remove the scale part of this matrix.
    Mat3x4 &            RemoveScale();

                        /// Fix degenerate axial cases.
    bool                FixDegeneracies();
                        /// Change tiny numbers to zero.
    bool                FixDenormals();

                        /// Returns the squared Frobenius norm of this matrix.
    float               FrobeniusNormSqr() const;
                        /// Returns the Frobenius norm of this matrix.
    float               FrobeniusNorm() const;

                        /// Decomposes this matrix to translation, rotation and scale parts.
    void                GetTRS(Vec3 &translation, Mat3 &rotation, Vec3 &scale) const;
                        /// Decomposes this matrix to translation, rotation and scale parts.
    void                GetTQS(Vec3 &translation, Quat &rotation, Vec3 &scale) const;

                        /// Returns the determinant of this matrix.
    float               Determinant() const;

                        /// Inverts a (affine) matrix.
    Mat3x4              Inverse() const &;
    Mat3x4 &&           Inverse() && { InverseSelf(); return std::move(*this); }
                        /// Inverts a (affine) matrix, in-place.
    bool                InverseSelf();

                        /// Inverts a orthogonal matrix.
                        /// If a matrix M is made up of only translation, rotation, and scaling,
                        /// then M is orthogonal matrix and this function can be used to compute the inverse.
    Mat3x4              InverseOrthogonal() const &;
    Mat3x4 &&           InverseOrthogonal() && { InverseOrthogonalSelf(); return std::move(*this); }
                        /// Inverts a orthogonal matrix, in-place.
    void                InverseOrthogonalSelf();

                        /// Inverts a orthogonal uniform-scale matrix.
                        /// If a matrix M is made up of only translation, rotation, and uniform scaling,
                        /// then M is orthogonal uniform-scale matrix and this function can be used to compute the inverse.
    Mat3x4              InverseOrthogonalUniformScale() const &;
    Mat3x4 &&           InverseOrthogonalUniformScale() && { InverseOrthogonalUniformScaleSelf(); return std::move(*this); }
                        /// Inverts a orthogonal uniform-scale matrix, in-place.
    void                InverseOrthogonalUniformScaleSelf();

                        /// Inverts a orthogonal no-scale matrix.
                        /// If a matrix M is made up of only translation and rotation.
                        /// then M is orthogonal no-scale (orthonormal) matrix and this function can be used to compute the inverse.
    Mat3x4              InverseOrthogonalNoScale() const &;
    Mat3x4 &&           InverseOrthogonalNoScale() && { InverseOrthogonalNoScaleSelf(); return std::move(*this); }
                        /// Inverts a orthogonal no-scale matrix, in-place.
    void                InverseOrthogonalNoScaleSelf();

                        /// Translates by the given offset, in-place.
    Mat3x4 &            Translate(const Vec3 &t) { return Translate(t.x, t.y, t.z); }
    Mat3x4 &            Translate(float tx, float ty, float tz);

                        /// Translates right by the given offset, in-place.
    Mat3x4 &            TranslateRight(const Vec3 &t) { return TranslateRight(t.x, t.y, t.z); }
    Mat3x4 &            TranslateRight(float tx, float ty, float tz);

                        /// Scales by the given factors, in-place.
    Mat3x4 &            Scale(float sx, float sy, float sz);
    Mat3x4 &            Scale(const Vec3 &s) { return Scale(s.x, s.y, s.z); }

                        /// Performs uniform scaling by the given amount, in-place.
    Mat3x4 &            UniformScale(const float s) { return Scale(s, s, s); }

                        /// Returns translation matrix.
    static Mat3x4       FromTranslation(float tx, float ty, float tz);
    static Mat3x4       FromTranslation(const Vec3 &t) { return FromTranslation(t.x, t.y, t.z); }

                        /// Returns scaling matrix.
    static Mat3x4       FromScale(float sx, float sy, float sz);
    static Mat3x4       FromScale(const Vec3 &s) { return FromScale(s.x, s.y, s.z); }

                        /// Transforms the given point vector by this matrix M, i.e. returns M * (x, y, z, 1).
                        /// The suffix "Pos" in this function means that the w component of the input vector is
                        /// assumed to be 1, i.e. the input vector represents a point (a position).
    Vec3                TransformPos(const Vec3 &pos) const;

                        /// Transforms the given direction vector by this matrix M, i.e. returns M * (x, y, z, 0).
                        /// The suffix "Dir" in this function just means that the w component of the input vector is
                        /// assumed to be 0, i.e. the input vector represents a direction.
                        /// The input vector does not need to be normalized.
    Vec3                TransformDir(const Vec3 &dir) const;

                        /// Performs a batch transform of the given array of point vectors.
    void                BatchTransformPos(Vec3 *posArray, int numElements) const;

                        /// Performs a batch transform of the given array of direction vectors.
    void                BatchTransformDir(Vec3 *dirArray, int numElements) const;

                        /// Transform current matrix by matrix M, in-place.
                        /// i.e. (*this) = M * (*this)
    Mat3x4 &            TransformSelf(const Mat3x4 &a);
                        /// Transform current matrix by inverse of matrix M, in-place.
                        /// i.e. (*this) = M^{-1} * (*this)
                        /// M^{-1} = R^T * T^{-1}
    Mat3x4 &            UntransformSelf(const Mat3x4 &a);

                        /// Returns upper left 2x2 part.
    Mat2                ToMat2() const;
                        /// Returns upper left 3x3 part.
    Mat3                ToMat3() const;
                        /// Returns 4x4 square matrix.
    Mat4                ToMat4() const;
                        /// Returns scale magnitudes.
    Vec3                ToScaleVec3() const;
                        /// Returns signed scale, representing reflections with three negative components.
    Vec3                ToSignedScaleVec3() const;
                        /// Returns translation vector part.
    Vec3                ToTranslationVec3() const;
                        /// Returns the rotation part as a 3x3 matrix with scale and reflection removed.
    Mat3                ToRotationMat3() const;

                        /// Returns "_00 _01 _02 _03 _10 _11 _12 _13 _20 _21 _22 _23".
    const char *        ToString() const { return ToString(4); }
                        /// Returns "_00 _01 _02 _03 _10 _11 _12 _13 _20 _21 _22 _23" with the given precisions.
    const char *        ToString(int precision) const;

                        /// Creates from the string.
    static Mat3x4       FromString(const char *str);

                        /// Returns dimension of this type.
    constexpr int       GetDimension() const { return Rows * Cols; }

    ALIGN_AS32 static const Mat3x4 zero;
    ALIGN_AS32 static const Mat3x4 identity;

    Vec4                mat[Rows];
};

BE_INLINE Mat3x4::Mat3x4(const Vec4 &row0, const Vec4 &row1, const Vec4 &row2) {
    mat[0] = row0;
    mat[1] = row1;
    mat[2] = row2;
}

BE_INLINE Mat3x4::Mat3x4(const float xx, const float xy, const float xz, const float tx,
    const float yx, const float yy, const float yz, const float ty,
    const float zx, const float zy, const float zz, const float tz) {
    mat[0][0] = xx;
    mat[0][1] = xy;
    mat[0][2] = xz;
    mat[0][3] = tx;

    mat[1][0] = yx;
    mat[1][1] = yy;
    mat[1][2] = yz;
    mat[1][3] = ty;

    mat[2][0] = zx;
    mat[2][1] = zy;
    mat[2][2] = zz;
    mat[2][3] = tz;
}

BE_INLINE Mat3x4::Mat3x4(const Mat3 &rot, const Vec3 &pos) {
    mat[0][0] = rot[0][0];
    mat[0][1] = rot[1][0];
    mat[0][2] = rot[2][0];
    mat[0][3] = pos[0];

    mat[1][0] = rot[0][1];
    mat[1][1] = rot[1][1];
    mat[1][2] = rot[2][1];
    mat[1][3] = pos[1];

    mat[2][0] = rot[0][2];
    mat[2][1] = rot[1][2];
    mat[2][2] = rot[2][2];
    mat[2][3] = pos[2];
}

BE_INLINE Mat3x4::Mat3x4(const Vec3 &s, const Mat3 &rot, const Vec3 &pos) {
    mat[0][0] = rot[0][0] * s[0];
    mat[0][1] = rot[1][0] * s[1];
    mat[0][2] = rot[2][0] * s[2];
    mat[0][3] = pos[0];

    mat[1][0] = rot[0][1] * s[0];
    mat[1][1] = rot[1][1] * s[1];
    mat[1][2] = rot[2][1] * s[2];
    mat[1][3] = pos[1];

    mat[2][0] = rot[0][2] * s[0];
    mat[2][1] = rot[1][2] * s[1];
    mat[2][2] = rot[2][2] * s[2];
    mat[2][3] = pos[2];
}

BE_INLINE Mat3x4::Mat3x4(const Mat3 &m) {
    mat[0][0] = m[0][0];
    mat[0][1] = m[1][0];
    mat[0][2] = m[2][0];
    mat[0][3] = 0;

    mat[1][0] = m[0][1];
    mat[1][1] = m[1][1];
    mat[1][2] = m[2][1];
    mat[1][3] = 0;

    mat[2][0] = m[0][2];
    mat[2][1] = m[1][2];
    mat[2][2] = m[2][2];
    mat[2][3] = 0;
}

BE_INLINE Mat3x4::Mat3x4(const float *data) {
    memcpy(mat, data, sizeof(float) * Rows * Cols);
}

BE_INLINE void Mat3x4::SetRotationScale(const Mat3 &rotation, const Vec3 &scale) {
    mat[0][0] = rotation[0][0] * scale[0];
    mat[0][1] = rotation[1][0] * scale[1];
    mat[0][2] = rotation[2][0] * scale[2];

    mat[1][0] = rotation[0][1] * scale[0];
    mat[1][1] = rotation[1][1] * scale[1];
    mat[1][2] = rotation[2][1] * scale[2];

    mat[2][0] = rotation[0][2] * scale[0];
    mat[2][1] = rotation[1][2] * scale[1];
    mat[2][2] = rotation[2][2] * scale[2];
}

BE_INLINE void Mat3x4::SetTranslation(const Vec3 &t) {
    mat[0][3] = t[0];
    mat[1][3] = t[1];
    mat[2][3] = t[2];
}

BE_INLINE Mat3x4 &Mat3x4::RemoveScale() {
    Vec3 invScale = 1.0f / ToSignedScaleVec3();

    mat[0][0] *= invScale.x;
    mat[0][1] *= invScale.y;
    mat[0][2] *= invScale.z;

    mat[1][0] *= invScale.x;
    mat[1][1] *= invScale.y;
    mat[1][2] *= invScale.z;

    mat[2][0] *= invScale.x;
    mat[2][1] *= invScale.y;
    mat[2][2] *= invScale.z;

    return *this;
}

BE_INLINE const Vec4 &Mat3x4::operator[](int index) const {
    assert(index >= 0 && index < Rows);
    return mat[index];
}

BE_INLINE Vec4 &Mat3x4::operator[](int index) {
    assert(index >= 0 && index < Rows);
    return mat[index];
}

BE_INLINE bool Mat3x4::Equals(const Mat3x4 &a) const {
#if defined(ENABLE_SIMD4_INTRIN)
    const simd4f eq0 = loadu_ps(mat[0].Ptr()) == loadu_ps(a.mat[0].Ptr());
    const simd4f eq1 = loadu_ps(mat[1].Ptr()) == loadu_ps(a.mat[1].Ptr());
    const simd4f eq2 = loadu_ps(mat[2].Ptr()) == loadu_ps(a.mat[2].Ptr());
    return all_b32(eq0 & eq1 & eq2);
#else
    if (mat[0].Equals(a[0]) &&
        mat[1].Equals(a[1]) &&
        mat[2].Equals(a[2])) {
        return true;
    }
    return false;
#endif
}

BE_INLINE bool Mat3x4::Equals(const Mat3x4 &a, const float epsilon) const {
    if (mat[0].Equals(a[0], epsilon) &&
        mat[1].Equals(a[1], epsilon) &&
        mat[2].Equals(a[2], epsilon)) {
        return true;
    }
    return false;
}

BE_INLINE bool Mat3x4::operator==(const Mat3x4 &a) const {
    return Equals(a);
}

BE_INLINE bool Mat3x4::operator!=(const Mat3x4 &a) const {
    return !Equals(a);
}

BE_INLINE bool Mat3x4::IsIdentity(const float epsilon) const {
    return Equals(Mat3x4::identity, epsilon);
}

BE_INLINE void Mat3x4::SetZero() {
    *this = Mat3x4::zero;
}

BE_INLINE void Mat3x4::SetIdentity() {
    *this = Mat3x4::identity;
}

BE_INLINE bool Mat3x4::FixDegeneracies() {
    bool r = mat[0].ToVec3().FixDegenerateNormal();
    r |= mat[1].ToVec3().FixDegenerateNormal();
    r |= mat[2].ToVec3().FixDegenerateNormal();
    return r;
}

BE_INLINE bool Mat3x4::FixDenormals() {
    bool r = mat[0].ToVec3().FixDenormals();
    r |= mat[1].ToVec3().FixDenormals();
    r |= mat[2].ToVec3().FixDenormals();
    return r;
}

BE_INLINE float Mat3x4::FrobeniusNormSqr() const {
    return mat[0].LengthSqr() + mat[1].LengthSqr() + mat[2].LengthSqr();
}

BE_INLINE float Mat3x4::FrobeniusNorm() const {
    return Math::Sqrt(FrobeniusNormSqr());
}

BE_INLINE float Mat3x4::Determinant() const {
    // 2x2 sub-determinants
    float det2_01_01 = mat[0][0] * mat[1][1] - mat[0][1] * mat[1][0];
    float det2_01_02 = mat[0][0] * mat[1][2] - mat[0][2] * mat[1][0];
    float det2_01_12 = mat[0][1] * mat[1][2] - mat[0][2] * mat[1][1];

    return mat[2][0] * det2_01_12 - mat[2][1] * det2_01_02 + mat[2][2] * det2_01_01;
}

BE_INLINE Mat3x4 Mat3x4::Inverse() const & {
    ALIGN_AS32 Mat3x4 invMat = *this;
    invMat.InverseSelf();
    return invMat;
}

BE_INLINE Mat3x4 Mat3x4::InverseOrthogonal() const & {
    ALIGN_AS32 Mat3x4 invMat = *this;
    invMat.InverseOrthogonalSelf();
    return invMat;
}

BE_INLINE Mat3x4 Mat3x4::InverseOrthogonalUniformScale() const & {
    ALIGN_AS32 Mat3x4 invMat = *this;
    invMat.InverseOrthogonalUniformScaleSelf();
    return invMat;
}

BE_INLINE Mat3x4 Mat3x4::InverseOrthogonalNoScale() const & {
    ALIGN_AS32 Mat3x4 invMat = *this;
    invMat.InverseOrthogonalNoScaleSelf();
    return invMat;
}

BE_INLINE Mat3x4 &Mat3x4::operator=(const Mat3x4 &rhs) {
    mat[0][0] = rhs[0][0];
    mat[0][1] = rhs[0][1];
    mat[0][2] = rhs[0][2];
    mat[0][3] = rhs[0][3];

    mat[1][0] = rhs[1][0];
    mat[1][1] = rhs[1][1];
    mat[1][2] = rhs[1][2];
    mat[1][3] = rhs[1][3];

    mat[2][0] = rhs[2][0];
    mat[2][1] = rhs[2][1];
    mat[2][2] = rhs[2][2];
    mat[2][3] = rhs[2][3];

    return *this;
}

BE_INLINE Mat3x4 &Mat3x4::operator=(const Mat3 &rhs) {
    mat[0][0] = rhs[0][0];
    mat[0][1] = rhs[1][0];
    mat[0][2] = rhs[2][0];
    mat[0][3] = 0;

    mat[1][0] = rhs[0][1];
    mat[1][1] = rhs[1][1];
    mat[1][2] = rhs[2][1];
    mat[1][3] = 0;

    mat[2][0] = rhs[0][2];
    mat[2][1] = rhs[1][2];
    mat[2][2] = rhs[2][2];
    mat[2][3] = 0;

    return *this;
}

BE_INLINE Mat2 Mat3x4::ToMat2() const {
    return Mat2(
        mat[0][0], mat[0][1],
        mat[1][0], mat[1][1]);
}

BE_INLINE Mat3 Mat3x4::ToMat3() const {
    return Mat3(
        mat[0][0], mat[1][0], mat[2][0],
        mat[0][1], mat[1][1], mat[2][1],
        mat[0][2], mat[1][2], mat[2][2]);
}

BE_INLINE Vec3 Mat3x4::ToTranslationVec3() const {
    return Vec3(mat[0][3], mat[1][3], mat[2][3]);
}

BE_INLINE Mat3 Mat3x4::ToRotationMat3() const {
    Vec3 invScale = 1.0f / ToSignedScaleVec3();
    Mat3 rotation = ToMat3();
    rotation[0] *= invScale.x;
    rotation[1] *= invScale.y;
    rotation[2] *= invScale.z;
    return rotation;
}

BE_INLINE Mat3x4 Mat3x4::FromTranslation(float tx, float ty, float tz) {
    return Mat3x4(
        1, 0, 0, tx,
        0, 1, 0, ty,
        0, 0, 1, tz);
}

BE_INLINE Mat3x4 Mat3x4::FromScale(float sx, float sy, float sz) {
    return Mat3x4(
        sx, 0, 0, 0,
        0, sy, 0, 0,
        0, 0, sz, 0);
}

BE_INLINE const char *Mat3x4::ToString(int precision) const {
    return Str::FloatArrayToString((const float *)(*this), GetDimension(), precision);
}

BE_NAMESPACE_END
