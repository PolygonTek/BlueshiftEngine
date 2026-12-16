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

    Mat3 - 3x3 Matrix (column major)

-------------------------------------------------------------------------------
*/

#include "Core/Str.h"

BE_NAMESPACE_BEGIN

/// A 3-by-3 matrix for linear transformations of 3D geometry.
class BE_API Mat3 {
public:
    /// Specifies the height of this matrix.
    enum { Rows = 3 };

    /// Specifies the width of this matrix.
    enum { Cols = 3 };

    /// The default constructor does not initialize any members of this class.
    Mat3() = default;
    /// Constructs a Mat3 by explicitly specifying the three column vectors.
    Mat3(const Vec3 &col0, const Vec3 &col1, const Vec3 &col2);
    /// Constructs a Mat3 by explicitly specifying all the matrix elements.
    Mat3(float _00, float _01, float _02,
         float _10, float _11, float _12,
         float _20, float _21, float _22);
    /// Constructs a Mat3 from a C array, to the value.
    explicit Mat3(const float data[3][3]);
    explicit Mat3(const float *data);

                        /// Casts this Mat3 to a C array.
                        /// This function simply returns a C pointer view to this data structure.
    const float *       Ptr() const { return (const float *)&mat[0]; }
    float *             Ptr() { return (float *)&mat[0]; }
                        /// Casts this Mat3 to a C array.
                        /// This function simply returns a C pointer view to this data structure.
                        /// This function is identical to the member function Ptr().
                        operator const float *() const { return (const float *)&mat[0]; }
                        operator float *() { return (float *)&mat[0]; }

                        /// Accesses an element of this matrix.
    Vec3 &              At(int index) { return (*this)[index]; }
                        /// Accesses an element of this matrix using array notation.
    const Vec3 &        operator[](int index) const;
    Vec3 &              operator[](int index);

                        /// Unary operator + allows this structure to be used in an expression '+m'.
    const Mat3 &        operator+() const { return *this; }

                        /// Performs an unary negation of this matrix.
    Mat3                Negate() const & { return -(*this); }
    Mat3 &&             Negate() && { return -std::move(*this); }
                        /// Performs an unary negation of this matrix.
                        /// This function is identical to the member function Negate().
    Mat3                operator-() const &;
    Mat3 &&             operator-() &&;
        
                        /// Adds a matrix to this matrix.
    Mat3                Add(const Mat3 &m) const & { return *this + m; }
    Mat3 &&             Add(const Mat3 &m) && { *this += m; return std::move(*this); }
                        /// Adds a matrix to this matrix.
    Mat3                operator+(const Mat3 &rhs) const &;
    Mat3 &&             operator+(const Mat3 &rhs) && { *this += rhs; return std::move(*this); }

                        /// Subtracts a matrix from this matrix.
    Mat3                Sub(const Mat3 &m) const & { return *this - m; }
    Mat3 &&             Sub(const Mat3 &m) && { *this -= m; return std::move(*this); }
                        /// Subtracts a matrix from this matrix.
    Mat3                operator-(const Mat3 &rhs) const &;
    Mat3 &&             operator-(const Mat3 &rhs) && { *this -= rhs; return std::move(*this); }

                        /// Multiplies a matrix to this matrix.
    Mat3                Mul(const Mat3 &m) const & { return *this * m; }
    Mat3 &&             Mul(const Mat3 &m) && { *this *= m; return std::move(*this); }
                        /// Multiplies a matrix to this matrix.
                        /// This function is identical to the member function Mul().
    Mat3                operator*(const Mat3 &rhs) const &;
    Mat3 &&             operator*(const Mat3 &rhs) && { *this *= rhs; return std::move(*this); }

                        /// Returns this->Transpose() * m
    Mat3                TransposedMul(const Mat3 &m) const;

                        /// Multiplies this matrix by a scalar.
    Mat3                MulScalar(float s) const & { return *this * s; }
    Mat3 &&             MulScalar(float s) && { *this *= s; return std::move(*this); }
                        /// Multiplies this matrix by a scalar.
                        /// This function is identical to the member function MulScalar().
    Mat3                operator*(float rhs) const &;
    Mat3 &&             operator*(float rhs) && { *this *= rhs; return std::move(*this); }
                        /// Multiplies the given matrix by a scalar.
    friend Mat3         operator*(float lhs, const Mat3 &rhs) { return rhs * lhs; }
    friend Mat3 &&      operator*(float lhs, Mat3 &&rhs) { rhs *= lhs; return std::move(rhs); }

                        /// Transforms the given vector by this matrix.
    Vec3                MulVec(const Vec3 &v) const { return *this * v; }
                        /// Transforms the given vector by this matrix.
                        /// This function is identical to the member function MulVec().
    Vec3                operator*(const Vec3 &rhs) const;

                        /// Returns this->Transpose() * v
    Vec3                TransposedMulVec(const Vec3 &v) const;
                        /// Transforms the given vector by the given matrix in the order v * M (!= M * v).
    friend Vec3         operator*(const Vec3 &lhs, const Mat3 &rhs) { return rhs.TransposedMulVec(lhs); }

                        /// Assign from another matrix.
    Mat3 &              operator=(const Mat3 &rhs);

                        /// Adds a matrix to this matrix, in-place.
    Mat3 &              AddSelf(const Mat3 &m) { *this += m; return *this; }
                        /// Adds a matrix to this matrix, in-place.
                        /// This function is identical to the member function AddSelf().
    Mat3 &              operator+=(const Mat3 &rhs);

                        /// Subtracts a matrix from this matrix, in-place.
    Mat3 &              SubSelf(const Mat3 &m) { *this -= m; return *this; }
                        /// Subtracts a matrix from this matrix, in-place.
                        /// This function is identical to the member function SubSelf().
    Mat3 &              operator-=(const Mat3 &rhs);
    
                        /// Multiplies this matrix with the given matrix, in-place.
    Mat3 &              MulSelf(const Mat3 &m) { *this *= m; return *this; }
                        /// Multiplies this matrix with the given matrix, in-place.
                        /// This function is identical to the member function MulSelf().
    Mat3 &              operator*=(const Mat3 &rhs);
    
                        /// Multiplies this matrix with the given scalar, in-place.
    Mat3 &              MulScalarSelf(float s) { *this *= s; return *this; }
                        /// Multiplies this matrix with the given scalar, in-place.
                        /// This function is identical to the member function MulScalarSelf().
    Mat3 &              operator*=(float rhs);

                        /// Exact compare, no epsilon.
    bool                Equals(const Mat3 &m) const;
                        /// Compare with epsilon.
    bool                Equals(const Mat3 &m, const float epsilon) const;
                        /// Exact compare, no epsilon.
    bool                operator==(const Mat3 &rhs) const { return Equals(rhs); }
                        /// Exact compare, no epsilon.
    bool                operator!=(const Mat3 &rhs) const { return !Equals(rhs); }

                        /// Tests if every element is finite.
    bool                IsFinite() const { return mat[0].IsFinite() && mat[1].IsFinite() && mat[2].IsFinite(); }
                        /// Tests if this is the identity matrix, up to the given epsilon.
    bool                IsIdentity(const float epsilon = MATRIX_EPSILON) const;
                        /// Tests if this is the upper triangular matrix, up to the given epsilon.
    bool                IsUpperTriangular(const float epsilon = MATRIX_EPSILON) const;
                        /// Tests if this is the lower triangular matrix, up to the given epsilon.
    bool                IsLowerTriangular(const float epsilon = MATRIX_EPSILON) const;
                        /// Tests if this is the symmetric matrix, up to the given epsilon.
    bool                IsSymmetric(const float epsilon = MATRIX_EPSILON) const;
                        /// Tests if this matrix is orthogonal, including reflection matrices.
    bool                IsOrthogonal(const float epsilon = MATRIX_EPSILON) const;
                        /// Tests if this is the diagonal matrix, up to the given epsilon.
    bool                IsDiagonal(const float epsilon = MATRIX_EPSILON) const;
                        /// Tests if this is the singular matrix.
    bool                IsSingular() const;

                        /// Returns the minimum component.
    float               MinComponent() const { return Min3(mat[0].MinComponent(), mat[1].MinComponent(), mat[2].MinComponent()); }
                        /// Returns the maximum component.
    float               MaxComponent() const { return Max3(mat[0].MaxComponent(), mat[1].MaxComponent(), mat[2].MaxComponent()); }
                        /// Returns the minimum absolute component.
    float               MinAbsComponent() const { return Min3(mat[0].MinAbsComponent(), mat[1].MinAbsComponent(), mat[2].MinAbsComponent()); }
                        /// Returns the maximum absolute component.
    float               MaxAbsComponent() const { return Max3(mat[0].MaxAbsComponent(), mat[1].MaxAbsComponent(), mat[2].MaxAbsComponent()); }

                        /// Returns the squared Frobenius norm of this matrix.
    float               FrobeniusNormSqr() const;
                        /// Returns the Frobenius norm of this matrix.
    float               FrobeniusNorm() const;

                        /// Sets all the element of this matrix to zero.
    void                SetZero();
                        /// Sets this matrix to equal the identity.
    void                SetIdentity();

                        /// Sets matrix by given view direction.
                        /// No need to normalize viewDir direction vector.
    bool                SetFromLookAt(const Vec3 &viewDir, const Vec3 &up = Vec3::unitZ);

                        /// Fix degenerate axial cases.
    bool                FixDegeneracies();
                        /// Change tiny numbers to zero.
    bool                FixDenormals();

                        /// Returns the sum of the diagonal elements of this matrix.
                        /// Mathematically, this means sum of all eigenvalues
    float               Trace() const;
                        /// Returns the determinant of this matrix
                        /// Mathematically, this means multiplication of all eigenvalues
    float               Determinant() const;
        
                        /// Transposes this matrix.
                        /// This operation swaps all elements with respect to the diagonal.
    Mat3                Transpose() const &;
    Mat3 &&             Transpose() && { return std::move(TransposeSelf()); }
                        /// Transposes this matrix, in-place.
    Mat3 &              TransposeSelf();

                        /// Returns the symmetric part, 0.5 * (A + A^T), of this matrix.
    Mat3                Symmetrize() const &;
    Mat3                Symmetrize() && { SymmetrizeSelf(); return std::move(*this); }
                        /// Replaces this matrix with its symmetric part, 0.5 * (A + A^T).
    Mat3 &              SymmetrizeSelf();

                        /// Returns the skew-symmetric part, 0.5 * (A - A^T), of this matrix.
    Mat3                SkewSymmetrize() const &;
    Mat3                SkewSymmetrize() && { SkewSymmetrizeSelf(); return std::move(*this); }
                        /// Replaces this matrix with its skew-symmetric part, 0.5 * (A - A^T).
    Mat3 &              SkewSymmetrizeSelf();

                        /// Inverts this matrix.
    Mat3                Inverse() const &;
    Mat3 &&             Inverse() && { InverseSelf(); return std::move(*this); }
                        /// Inverts this matrix, in-place.
                        /// @return False if determinant is zero.
    bool                InverseSelf();

                        /// Solves A * x = b using Doolittle LU decomposition with partial pivoting.
                        /// The matrix must be finite and numerically nonsingular relative to its
                        /// largest-magnitude element and the requested tolerance.
                        /// On failure, solution is left unchanged. rightHandSide may alias solution.
                        /// @return False if the inputs are invalid or no finite solution is representable.
    bool                Solve(const Vec3 &rightHandSide, Vec3 &solution, float tolerance = MATRIX_EPSILON) const;

                        /// Computes A = L * L^T, where L is lower triangular.
                        /// The matrix must be finite, symmetric, and numerically positive definite
                        /// relative to its largest-magnitude element and the requested tolerance.
                        /// On failure, lowerTriangular is left unchanged.
                        /// @return False if the input requirements are not met.
    bool                CholeskyDecompose(Mat3 &lowerTriangular, float tolerance = MATRIX_EPSILON) const;

                        /// Solves A * x = b for this symmetric positive semi-definite matrix.
                        /// Positive-definite matrices use Cholesky factorization. Numerically
                        /// rank-deficient matrices return the minimum-norm least-squares solution
                        /// using a symmetric eigendecomposition fallback.
                        /// On failure, solution is left unchanged. rightHandSide may alias solution.
                        /// @return False if the inputs are non-finite, tolerance is invalid, this
                        /// matrix is non-symmetric or indefinite, or no finite solution is representable.
    bool                SolveSymmetricPSD(const Vec3 &rightHandSide, Vec3 &solution, float tolerance = MATRIX_EPSILON) const;

                        /// Computes the column-pivoted QR factorization A * P = Q * R.
                        /// Q is orthogonal, and R is upper triangular with non-negative diagonal entries.
                        /// columnPermutation[j] is the original column represented by pivoted column j.
                        /// rank is the numerical rank relative to the largest diagonal entry of R.
                        /// Rank-deficient matrices are successfully decomposed.
                        /// On failure, all output parameters are left unchanged.
                        /// @return False if this matrix is not finite or the factors cannot be
                        /// represented by finite floats.
    bool                QRDecomposeColumnPivoted(Mat3 &orthogonalFactor, Mat3 &upperTriangularFactor, int columnPermutation[3], int &rank, float tolerance = MATRIX_EPSILON) const;

                        /// Decomposes this symmetric matrix into eigenvalues and eigenvectors.
                        /// Eigenvalues are sorted in descending order and the corresponding
                        /// orthonormal eigenvectors are stored in the columns of eigenVectors.
                        /// On failure, the output parameters are left unchanged.
                        /// @return False if this matrix is non-finite or non-symmetric, or the
                        /// iteration fails to converge.
    bool                EigenDecomposeSymmetric(Vec3 &eigenValues, Mat3 &eigenVectors, float epsilon = MATRIX_EPSILON) const;

                        /// Computes A = U * diag(singularValues) * V^T using one-sided Jacobi SVD.
                        /// Singular values are non-negative and sorted in descending order.
                        /// Numerically zero singular values may be clamped to zero and their
                        /// corresponding left singular vectors complete an orthonormal basis.
                        /// On failure, the output parameters are left unchanged.
    bool                SingularValueDecompose(Mat3 &leftVectors, Vec3 &singularValues, Mat3 &rightVectors, float tolerance = MATRIX_EPSILON) const;

                        /// Computes the spectral condition number sigmaMax / sigmaMin.
                        /// Singular values at or below tolerance * sigmaMax are treated as zero.
                        /// A numerically rank-deficient matrix returns positive infinity.
                        /// On failure, conditionNumber is left unchanged.
    bool                ConditionNumber(float &conditionNumber, float tolerance = MATRIX_EPSILON) const;

                        /// Computes the Moore-Penrose pseudoinverse using SVD.
                        /// Singular values at or below tolerance * sigmaMax are treated as zero.
                        /// On failure, pseudoInverse is left unchanged.
    bool                PseudoInverse(Mat3 &pseudoInverse, float tolerance = MATRIX_EPSILON) const;

                        /// Computes the right polar decomposition A = Q * S, where Q is
                        /// orthogonal and S is symmetric positive semi-definite.
                        /// Q may contain a reflection when this matrix has negative determinant.
                        /// Uses scaled Higham-Newton iteration with an SVD fallback for singular
                        /// or numerically ill-conditioned matrices.
                        /// On failure, the output parameters are left unchanged.
    bool                PolarDecompose(Mat3 &orthogonalFactor, Mat3 &symmetricFactor, float tolerance = MATRIX_EPSILON) const;

                        /// Orthonormalizes the basis formed by the column vectors of this matrix.
    Mat3                OrthoNormalize() const &;
    Mat3 &&             OrthoNormalize() && { return std::move(OrthoNormalizeSelf()); }
                        /// Orthonormalizes the basis formed by the column vectors of this matrix, in-place.
    Mat3 &              OrthoNormalizeSelf();

                        /// Rotates about the given axis by the given angle in radians, in-place.
    Mat3 &              Rotate(const Vec3 &axis, float angle);

                        /// Rotates about one of the principal axes by the given angle in radians, in-place.
                        /// Calling RotateX, RotateY or RotateZ is slightly faster than calling the more generic Rotate() function.
    Mat3 &              RotateX(float ex);
    Mat3 &              RotateY(float ey);
    Mat3 &              RotateZ(float ez);

                        /// Sets rotation matrix about one of the principal axes by the given angle in radians.
    static Mat3         FromRotationX(float ex);
    static Mat3         FromRotationY(float ey);
    static Mat3         FromRotationZ(float ez);

                        /// Returns 3x3 matrix from the given sequence of Euler rotation angles in radians.
                        /// The FromRotationABC function returns a matrix M = A(ea) * B(eb) * C(ec).
                        /// Rotation C is applied first, followed by B and then A.
    static Mat3         FromRotationXYZ(float ex, float ey, float ez);
    static Mat3         FromRotationXZY(float ex, float ez, float ey);
    static Mat3         FromRotationYXZ(float ey, float ex, float ez);
    static Mat3         FromRotationYZX(float ey, float ez, float ex);
    static Mat3         FromRotationZXY(float ez, float ex, float ey);
    static Mat3         FromRotationZYX(float ez, float ey, float ex);

    static Mat3         FromRotationXYX(float ex2, float ey, float ex1);
    static Mat3         FromRotationXZX(float ex2, float ez, float ex1);
    static Mat3         FromRotationYXY(float ey2, float ex, float ey1);
    static Mat3         FromRotationYZY(float ey2, float ez, float ey1);
    static Mat3         FromRotationZXZ(float ez2, float ex, float ez1);
    static Mat3         FromRotationZYZ(float ez2, float ey, float ez1);

                        /// Decomposes the matrix and outputs the angles of rotation in parameters ex, ey and ez, in radians.
                        /// The matrix must be orthonormal.
                        /// These functions are adapted from http://www.geometrictools.com/Documentation/EulerAngles.pdf
    void                ToRotationXYZ(float &ex, float &ey, float &ez) const;
    void                ToRotationXZY(float &ex, float &ez, float &ey) const;
    void                ToRotationYXZ(float &ey, float &ex, float &ez) const;
    void                ToRotationYZX(float &ey, float &ez, float &ex) const;
    void                ToRotationZXY(float &ez, float &ex, float &ey) const;
    void                ToRotationZYX(float &ez, float &ey, float &ex) const;

    void                ToRotationXYX(float &ex2, float &ey, float &ex1) const;
    void                ToRotationXZX(float &ex2, float &ez, float &ex1) const;
    void                ToRotationYXY(float &ey2, float &ex, float &ey1) const;
    void                ToRotationYZY(float &ey2, float &ez, float &ey1) const;
    void                ToRotationZXZ(float &ez2, float &ex, float &ez1) const;
    void                ToRotationZYZ(float &ez2, float &ey, float &ez1) const;

                        /// Scales by the given factors, in-place.
    Mat3 &              Scale(const Vec3 &scale);

                        /// Returns scaling matrix.
    static Mat3         FromScale(float sx, float sy, float sz);
    static Mat3         FromScale(const Vec3 &s) { return FromScale(s.x, s.y, s.z); }

    static Mat3         FromOuterProduct(const Vec3 &a, const Vec3 &b);

                        /// Transforms the given 3-vector by this matrix M, i.e. returns M * (x, y, z).
                        /// This function is identical to the member function MulVec().
    Vec3                Transform(const Vec3 &vector) const;

                        /// Performs a batch transform of the given array of vectors.
    void                BatchTransform(Vec3 *vectorArray, int numElements) const;

                        /// Converts this 3x3 matrix to 4x4 matrix.
    Mat4                ToMat4() const;

                        /// Returns scale part.
    Vec3                ToScaleVec3() const;

                        /// Converts this 3x3 matrix to to axis-angle rotation representation.
    Rotation            ToRotation() const;

                        /// Converts this 3x3 matrix to quaternion.
    Quat                ToQuat() const;

                        /// Converts this 3x3 matrix to Euler angles.
    Angles              ToAngles() const;

                        /// Returns "_00 _01 _02 _10 _11 _12 _20 _21 _22".
    const char *        ToString() const { return ToString(4); }
                        /// Returns "_00 _01 _02 _10 _11 _12 _20 _21 _22" with the given precisions.
    const char *        ToString(int precision) const;

                        /// Creates from the string.
    static Mat3         FromString(const char *str);

                        /// Returns dimension of this type.
    constexpr int       GetDimension() const { return Rows * Cols; }

    ALIGN_AS16 static const Mat3 zero;
    ALIGN_AS16 static const Mat3 identity;

    Vec3                mat[Cols];
};

#if defined(ENABLE_SIMD4_INTRIN)
static_assert(sizeof(Mat3) == sizeof(float) * 9, "SIMD Mat3 operations require tightly packed elements");
#endif

BE_INLINE Mat3::Mat3(const Vec3 &col0, const Vec3 &col1, const Vec3 &col2) {
    mat[0] = col0;
    mat[1] = col1;
    mat[2] = col2;
}

BE_INLINE Mat3::Mat3(
    float _00, float _01, float _02,
    float _10, float _11, float _12,
    float _20, float _21, float _22) {
    mat[0][0] = _00;
    mat[0][1] = _01;
    mat[0][2] = _02;

    mat[1][0] = _10;
    mat[1][1] = _11;
    mat[1][2] = _12;

    mat[2][0] = _20;
    mat[2][1] = _21;
    mat[2][2] = _22;
}

BE_INLINE Mat3::Mat3(const float data[3][3]) {
    memcpy(mat, data, sizeof(float) * Rows * Cols);
}

BE_INLINE Mat3::Mat3(const float *data) {
    memcpy(mat, data, sizeof(float) * Rows * Cols);
}

BE_INLINE const Vec3 &Mat3::operator[](int index) const {
    assert(index >= 0 && index < Cols);
    return mat[index];
}

BE_INLINE Vec3 &Mat3::operator[](int index) {
    assert(index >= 0 && index < Cols);
    return mat[index];
}

BE_INLINE Mat3 Mat3::operator-() const & {
    return Mat3(
        -mat[0][0], -mat[0][1], -mat[0][2],
        -mat[1][0], -mat[1][1], -mat[1][2],
        -mat[2][0], -mat[2][1], -mat[2][2]);
}

BE_INLINE Mat3 &&Mat3::operator-() && {
    mat[0][0] = -mat[0][0];
    mat[0][1] = -mat[0][1];
    mat[0][2] = -mat[0][2];
    mat[1][0] = -mat[1][0];
    mat[1][1] = -mat[1][1];
    mat[1][2] = -mat[1][2];
    mat[2][0] = -mat[2][0];
    mat[2][1] = -mat[2][1];
    mat[2][2] = -mat[2][2];
    return std::move(*this);
}

BE_INLINE Mat3 Mat3::operator+(const Mat3 &a) const & {
    return Mat3(
        mat[0].x + a[0].x, mat[0].y + a[0].y, mat[0].z + a[0].z,
        mat[1].x + a[1].x, mat[1].y + a[1].y, mat[1].z + a[1].z,
        mat[2].x + a[2].x, mat[2].y + a[2].y, mat[2].z + a[2].z);
}

BE_INLINE Mat3 Mat3::operator-(const Mat3 &a) const & {
    return Mat3(
        mat[0].x - a[0].x, mat[0].y - a[0].y, mat[0].z - a[0].z,
        mat[1].x - a[1].x, mat[1].y - a[1].y, mat[1].z - a[1].z,
        mat[2].x - a[2].x, mat[2].y - a[2].y, mat[2].z - a[2].z);
}

BE_INLINE Mat3 Mat3::operator*(const Mat3 &a) const & {
#if defined(ENABLE_SIMD4_INTRIN)
    const float *lhs = Ptr();
    const float *rhs = a.Ptr();

    const simd4f c0 = loadu_ps(lhs + 0);
    const simd4f c1 = loadu_ps(lhs + 3);
    const simd4f c2 = shuffle_ps<1, 2, 3, 0>(loadu_ps(lhs + 5));

    Mat3 dst;
    float *dstPtr = dst.Ptr();

    simd4f v = loadu_ps(rhs + 0);
    simd4f result = shuffle_ps<0, 0, 0, 0>(v) * c0;
    result = madd_ps(shuffle_ps<1, 1, 1, 1>(v), c1, result);
    result = madd_ps(shuffle_ps<2, 2, 2, 2>(v), c2, result);
    storeu_ps(result, dstPtr + 0);

    v = loadu_ps(rhs + 3);
    result = shuffle_ps<0, 0, 0, 0>(v) * c0;
    result = madd_ps(shuffle_ps<1, 1, 1, 1>(v), c1, result);
    result = madd_ps(shuffle_ps<2, 2, 2, 2>(v), c2, result);
    storeu_ps(result, dstPtr + 3);

    v = shuffle_ps<1, 2, 3, 0>(loadu_ps(rhs + 5));
    result = shuffle_ps<0, 0, 0, 0>(v) * c0;
    result = madd_ps(shuffle_ps<1, 1, 1, 1>(v), c1, result);
    result = madd_ps(shuffle_ps<2, 2, 2, 2>(v), c2, result);
    dst[2].Set(x_ps(result), y_ps(result), z_ps(result));

    return dst;
#else
    Mat3 dst;
    float *dstPtr = dst.Ptr();
    const float *m1Ptr = Ptr();
    const float *m2Ptr = a.Ptr();

    for (int r = 0; r < Rows; r++) {
        for (int c = 0; c < Cols; c++) {
            *dstPtr = 
                m1Ptr[0 * Rows + c] * m2Ptr[0] +
                m1Ptr[1 * Rows + c] * m2Ptr[1] +
                m1Ptr[2 * Rows + c] * m2Ptr[2];
            dstPtr++;
        }
        m2Ptr += Rows;
    }
#endif
    return dst;
}

BE_INLINE Mat3 Mat3::TransposedMul(const Mat3 &a) const {
#if defined(ENABLE_SIMD4_INTRIN)
    simd4f r0, r1, r2;
    load_transposed3x3(Ptr(), r0, r1, r2);

    Mat3 dst;
    storeu_ps(lincomb3x3(a[0].Ptr(), r0, r1, r2), dst.Ptr());
    storeu_ps(lincomb3x3(a[1].Ptr(), r0, r1, r2), dst.Ptr() + 3);
    const simd4f last = lincomb3x3(a[2].Ptr(), r0, r1, r2);
    dst[2].Set(x_ps(last), y_ps(last), z_ps(last));
    return dst;
#else
    Mat3 dst;
    float *dstPtr = dst.Ptr();
    const float *m1Ptr = Ptr();
    const float *m2Ptr = a.Ptr();

    for (int r = 0; r < Rows; r++) {
        for (int c = 0; c < Cols; c++) {
            *dstPtr =
                m1Ptr[c * Cols + 0] * m2Ptr[0] +
                m1Ptr[c * Cols + 1] * m2Ptr[1] +
                m1Ptr[c * Cols + 2] * m2Ptr[2];
            dstPtr++;
        }
        m2Ptr += Rows;
    }
    return dst;
#endif
}

BE_INLINE Vec3 Mat3::operator*(const Vec3 &vec) const {
#if defined(ENABLE_SIMD4_INTRIN)
    const float *m = Ptr();
    const simd4f c0 = loadu_ps(m + 0);
    const simd4f c1 = loadu_ps(m + 3);
    const simd4f c2 = shuffle_ps<1, 2, 3, 0>(loadu_ps(m + 5));

    simd4f result = c0 * set1_ps(vec.x);
    result = madd_ps(set1_ps(vec.y), c1, result);
    result = madd_ps(set1_ps(vec.z), c2, result);
    return Vec3(x_ps(result), y_ps(result), z_ps(result));
#else
    return Vec3(
        mat[0].x * vec.x + mat[1].x * vec.y + mat[2].x * vec.z,
        mat[0].y * vec.x + mat[1].y * vec.y + mat[2].y * vec.z,
        mat[0].z * vec.x + mat[1].z * vec.y + mat[2].z * vec.z);
#endif
}

BE_INLINE Vec3 Mat3::TransposedMulVec(const Vec3 &vec) const {
#if defined(ENABLE_SIMD4_INTRIN)
    simd4f r0, r1, r2;
    load_transposed3x3(Ptr(), r0, r1, r2);
    const simd4f result = lincomb3x3(vec.Ptr(), r0, r1, r2);
    return Vec3(
        x_ps(result),
        x_ps(shuffle_ps<1, 1, 1, 1>(result)),
        x_ps(shuffle_ps<2, 2, 2, 2>(result)));
#else
    return Vec3(
        mat[0].x * vec.x + mat[0].y * vec.y + mat[0].z * vec.z,
        mat[1].x * vec.x + mat[1].y * vec.y + mat[1].z * vec.z,
        mat[2].x * vec.x + mat[2].y * vec.y + mat[2].z * vec.z);
#endif
}

BE_INLINE Vec3 Mat3::Transform(const Vec3 &vec) const {
    return *this * vec;
}

BE_INLINE void Mat3::BatchTransform(Vec3 *vectorArray, int numElements) const {
    for (int i = 0; i < numElements; i++) {
        vectorArray[i] = Transform(vectorArray[i]);
    }
}

BE_INLINE Mat3 Mat3::operator*(float a) const & {
    return Mat3(
        mat[0].x * a, mat[0].y * a, mat[0].z * a,
        mat[1].x * a, mat[1].y * a, mat[1].z * a,
        mat[2].x * a, mat[2].y * a, mat[2].z * a);
}

BE_INLINE Mat3 &Mat3::operator=(const Mat3 &rhs) {
    mat[0][0] = rhs[0][0];
    mat[0][1] = rhs[0][1];
    mat[0][2] = rhs[0][2];

    mat[1][0] = rhs[1][0];
    mat[1][1] = rhs[1][1];
    mat[1][2] = rhs[1][2];

    mat[2][0] = rhs[2][0];
    mat[2][1] = rhs[2][1];
    mat[2][2] = rhs[2][2];

    return *this;
}

BE_INLINE Mat3 &Mat3::operator+=(const Mat3 &a) {
    mat[0].x += a[0].x;
    mat[0].y += a[0].y;
    mat[0].z += a[0].z;

    mat[1].x += a[1].x;
    mat[1].y += a[1].y;
    mat[1].z += a[1].z;

    mat[2].x += a[2].x;
    mat[2].y += a[2].y;
    mat[2].z += a[2].z;

    return *this;
}

BE_INLINE Mat3 &Mat3::operator-=(const Mat3 &a) {
    mat[0].x -= a[0].x;
    mat[0].y -= a[0].y;
    mat[0].z -= a[0].z;

    mat[1].x -= a[1].x;
    mat[1].y -= a[1].y;
    mat[1].z -= a[1].z;

    mat[2].x -= a[2].x;
    mat[2].y -= a[2].y;
    mat[2].z -= a[2].z;

    return *this;
}

BE_INLINE Mat3 &Mat3::operator*=(const Mat3 &rhs) {
#if defined(ENABLE_SIMD4_INTRIN)
    float *lhs = Ptr();
    const float *right = rhs.Ptr();

    const simd4f c0 = loadu_ps(lhs + 0);
    const simd4f c1 = loadu_ps(lhs + 3);
    const simd4f c2 = shuffle_ps<1, 2, 3, 0>(loadu_ps(lhs + 5));

    simd4f v = loadu_ps(right + 0);
    simd4f result = shuffle_ps<0, 0, 0, 0>(v) * c0;
    result = madd_ps(shuffle_ps<1, 1, 1, 1>(v), c1, result);
    result = madd_ps(shuffle_ps<2, 2, 2, 2>(v), c2, result);
    storeu_ps(result, lhs + 0);

    v = loadu_ps(right + 3);
    result = shuffle_ps<0, 0, 0, 0>(v) * c0;
    result = madd_ps(shuffle_ps<1, 1, 1, 1>(v), c1, result);
    result = madd_ps(shuffle_ps<2, 2, 2, 2>(v), c2, result);
    storeu_ps(result, lhs + 3);

    v = shuffle_ps<1, 2, 3, 0>(loadu_ps(right + 5));
    result = shuffle_ps<0, 0, 0, 0>(v) * c0;
    result = madd_ps(shuffle_ps<1, 1, 1, 1>(v), c1, result);
    result = madd_ps(shuffle_ps<2, 2, 2, 2>(v), c2, result);
    mat[2].Set(x_ps(result), y_ps(result), z_ps(result));
#else
    float dst[3];

    dst[0] = mat[0][0] * rhs.mat[0][0] + mat[1][0] * rhs.mat[0][1] + mat[2][0] * rhs.mat[0][2];
    dst[1] = mat[0][0] * rhs.mat[1][0] + mat[1][0] * rhs.mat[1][1] + mat[2][0] * rhs.mat[1][2];
    dst[2] = mat[0][0] * rhs.mat[2][0] + mat[1][0] * rhs.mat[2][1] + mat[2][0] * rhs.mat[2][2];
    mat[0][0] = dst[0];
    mat[1][0] = dst[1];
    mat[2][0] = dst[2];

    dst[0] = mat[0][1] * rhs.mat[0][0] + mat[1][1] * rhs.mat[0][1] + mat[2][1] * rhs.mat[0][2];
    dst[1] = mat[0][1] * rhs.mat[1][0] + mat[1][1] * rhs.mat[1][1] + mat[2][1] * rhs.mat[1][2];
    dst[2] = mat[0][1] * rhs.mat[2][0] + mat[1][1] * rhs.mat[2][1] + mat[2][1] * rhs.mat[2][2];
    mat[0][1] = dst[0];
    mat[1][1] = dst[1];
    mat[2][1] = dst[2];

    dst[0] = mat[0][2] * rhs.mat[0][0] + mat[1][2] * rhs.mat[0][1] + mat[2][2] * rhs.mat[0][2];
    dst[1] = mat[0][2] * rhs.mat[1][0] + mat[1][2] * rhs.mat[1][1] + mat[2][2] * rhs.mat[1][2];
    dst[2] = mat[0][2] * rhs.mat[2][0] + mat[1][2] * rhs.mat[2][1] + mat[2][2] * rhs.mat[2][2];
    mat[0][2] = dst[0];
    mat[1][2] = dst[1];
    mat[2][2] = dst[2];
#endif

    return *this;
}

BE_INLINE Mat3 &Mat3::operator*=(float rhs) {
    mat[0].x *= rhs;
    mat[0].y *= rhs;
    mat[0].z *= rhs;

    mat[1].x *= rhs;
    mat[1].y *= rhs;
    mat[1].z *= rhs;

    mat[2].x *= rhs;
    mat[2].y *= rhs;
    mat[2].z *= rhs;

    return *this;
}

BE_INLINE float Mat3::FrobeniusNormSqr() const {
    return mat[0].LengthSqr() + mat[1].LengthSqr() + mat[2].LengthSqr();
}

BE_INLINE float Mat3::FrobeniusNorm() const {
    return Math::Sqrt(FrobeniusNormSqr());
}

BE_INLINE float Mat3::Trace() const {
    return mat[0][0] + mat[1][1] + mat[2][2];
};

BE_INLINE bool Mat3::Equals(const Mat3 &a) const {
#if defined(ENABLE_SIMD4_INTRIN)
    const float *lhs = Ptr();
    const float *rhs = a.Ptr();

    // Overlap the last two loads to cover all nine elements without reading past the matrix.
    const simd4f eq0 = loadu_ps(lhs + 0) == loadu_ps(rhs + 0);
    const simd4f eq1 = loadu_ps(lhs + 4) == loadu_ps(rhs + 4);
    const simd4f eq2 = loadu_ps(lhs + 5) == loadu_ps(rhs + 5);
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

BE_INLINE bool Mat3::Equals(const Mat3 &a, const float epsilon) const {
    if (mat[0].Equals(a[0], epsilon) &&
        mat[1].Equals(a[1], epsilon) &&
        mat[2].Equals(a[2], epsilon)) {
        return true;
    }
    return false;
}

BE_INLINE void Mat3::SetZero() {
    *this = Mat3::zero;
}

BE_INLINE void Mat3::SetIdentity() {
    *this = Mat3::identity;
}

BE_INLINE bool Mat3::IsIdentity(const float epsilon) const {
    return Equals(Mat3::identity, epsilon);
}

BE_INLINE bool Mat3::IsUpperTriangular(const float epsilon) const {
    return (Math::Abs(mat[0][1]) <= epsilon) &&
           (Math::Abs(mat[0][2]) <= epsilon) &&
           (Math::Abs(mat[1][2]) <= epsilon);
}

BE_INLINE bool Mat3::IsLowerTriangular(const float epsilon) const {
    return (Math::Abs(mat[1][0]) <= epsilon) &&
           (Math::Abs(mat[2][0]) <= epsilon) &&
           (Math::Abs(mat[2][1]) <= epsilon);
}

BE_INLINE bool Mat3::IsSymmetric(const float epsilon) const {
    if (Math::Abs(mat[0][1] - mat[1][0]) > epsilon) {
        return false;
    }
    if (Math::Abs(mat[0][2] - mat[2][0]) > epsilon) {
        return false;
    }
    if (Math::Abs(mat[1][2] - mat[2][1]) > epsilon) {
        return false;
    }
    return true;
}

BE_INLINE bool Mat3::IsOrthogonal(const float epsilon) const {
    if (epsilon < 0.0f || !Math::IsFinite(epsilon) || !IsFinite()) {
        return false;
    }

    if (Math::Abs(mat[0].Dot(mat[0]) - 1.0f) > epsilon ||
        Math::Abs(mat[1].Dot(mat[1]) - 1.0f) > epsilon ||
        Math::Abs(mat[2].Dot(mat[2]) - 1.0f) > epsilon) {
        return false;
    }

    if (Math::Abs(mat[0].Dot(mat[1])) > epsilon ||
        Math::Abs(mat[0].Dot(mat[2])) > epsilon ||
        Math::Abs(mat[1].Dot(mat[2])) > epsilon) {
        return false;
    }

    return true;
}

BE_INLINE bool Mat3::IsDiagonal(const float epsilon) const {
    if (Math::Abs(mat[0][1]) > epsilon ||
        Math::Abs(mat[0][2]) > epsilon ||
        Math::Abs(mat[1][0]) > epsilon ||
        Math::Abs(mat[1][2]) > epsilon ||
        Math::Abs(mat[2][0]) > epsilon ||
        Math::Abs(mat[2][1]) > epsilon) {
        return false;
    }
    return true;
}

BE_INLINE bool Mat3::IsSingular() const {
    return Determinant() == 0 ? true : false;
}

BE_INLINE bool Mat3::FixDegeneracies() {
    bool r = mat[0].FixDegenerateNormal();
    r |= mat[1].FixDegenerateNormal();
    r |= mat[2].FixDegenerateNormal();
    return r;
}

BE_INLINE bool Mat3::FixDenormals() {
    bool r = mat[0].FixDenormals();
    r |= mat[1].FixDenormals();
    r |= mat[2].FixDenormals();
    return r;
}

BE_INLINE Mat3 Mat3::Inverse() const & {
    Mat3 invMat = *this;
    bool r = invMat.InverseSelf();
    assert(r);
    return invMat;
}

BE_INLINE Mat3 Mat3::OrthoNormalize() const & {
    Mat3 ortho = *this;
    ortho[0].Normalize();
    ortho[2].SetFromCross(mat[0], mat[1]);
    ortho[2].Normalize();
    ortho[1].SetFromCross(mat[2], mat[0]);
    ortho[1].Normalize();
    return ortho;
}

BE_INLINE Mat3 &Mat3::OrthoNormalizeSelf() {
    mat[0].Normalize();
    mat[2].SetFromCross(mat[0], mat[1]);
    mat[2].Normalize();
    mat[1].SetFromCross(mat[2], mat[0]);
    mat[1].Normalize();
    return *this;
}

BE_INLINE Mat3 Mat3::Transpose() const & {
    return Mat3(
        mat[0][0], mat[1][0], mat[2][0],
        mat[0][1], mat[1][1], mat[2][1],
        mat[0][2], mat[1][2], mat[2][2]);
}

BE_INLINE Mat3 &Mat3::TransposeSelf() {
    float tmp0 = mat[0][1];
    mat[0][1] = mat[1][0];
    mat[1][0] = tmp0;
    float tmp1 = mat[0][2];
    mat[0][2] = mat[2][0];
    mat[2][0] = tmp1;
    float tmp2 = mat[1][2];
    mat[1][2] = mat[2][1];
    mat[2][1] = tmp2;

    return *this;
}

BE_INLINE Mat3 Mat3::Symmetrize() const & {
    Mat3 symmetric = *this;
    symmetric.SymmetrizeSelf();
    return symmetric;
}

BE_INLINE Mat3 &Mat3::SymmetrizeSelf() {
    float xy = 0.5f * (mat[0][1] + mat[1][0]);
    float xz = 0.5f * (mat[0][2] + mat[2][0]);
    float yz = 0.5f * (mat[1][2] + mat[2][1]);

    mat[0][1] = mat[1][0] = xy;
    mat[0][2] = mat[2][0] = xz;
    mat[1][2] = mat[2][1] = yz;

    return *this;
}

BE_INLINE Mat3 Mat3::SkewSymmetrize() const & {
    Mat3 skewSymmetric = *this;
    skewSymmetric.SkewSymmetrizeSelf();
    return skewSymmetric;
}

BE_INLINE Mat3 &Mat3::SkewSymmetrizeSelf() {
    float xy = 0.5f * (mat[0][1] - mat[1][0]);
    float xz = 0.5f * (mat[0][2] - mat[2][0]);
    float yz = 0.5f * (mat[1][2] - mat[2][1]);

    mat[0][0] = mat[1][1] = mat[2][2] = 0.0f;
    mat[0][1] = xy;
    mat[1][0] = -xy;
    mat[0][2] = xz;
    mat[2][0] = -xz;
    mat[1][2] = yz;
    mat[2][1] = -yz;

    return *this;
}

BE_INLINE Mat3 Mat3::FromScale(float sx, float sy, float sz) {
    return Mat3(
        sx, 0, 0,
        0, sy, 0,
        0, 0, sz);
}

BE_INLINE Mat3 Mat3::FromOuterProduct(const Vec3 &a, const Vec3 &b) {
    return Mat3(
        a * b[0],
        a * b[1],
        a * b[2]);
}

BE_INLINE Vec3 Mat3::ToScaleVec3() const {
    return Vec3(
        Math::Sqrt(mat[0][0] * mat[0][0] + mat[0][1] * mat[0][1] + mat[0][2] * mat[0][2]),
        Math::Sqrt(mat[1][0] * mat[1][0] + mat[1][1] * mat[1][1] + mat[1][2] * mat[1][2]),
        Math::Sqrt(mat[2][0] * mat[2][0] + mat[2][1] * mat[2][1] + mat[2][2] * mat[2][2]));
}

BE_INLINE const char *Mat3::ToString(int precision) const {
    return Str::FloatArrayToString((const float *)(*this), GetDimension(), precision);
}

BE_NAMESPACE_END
