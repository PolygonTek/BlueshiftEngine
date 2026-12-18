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

#ifndef __SHADERTYPES_H__
#define __SHADERTYPES_H__

#ifdef __cplusplus

#include <cstdint>
#include <DirectXMath.h>

#define column_major
#define row_major

using float2 = DirectX::XMFLOAT2;
using float3 = DirectX::XMFLOAT3;
using float4 = DirectX::XMFLOAT4;
using float3x4 = DirectX::XMFLOAT3X4;
using float3x3 = DirectX::XMFLOAT3X3;
using float4x4 = DirectX::XMFLOAT4X4;
using int2 = DirectX::XMINT2;
using int3 = DirectX::XMINT3;
using int4 = DirectX::XMINT4;
using uint = uint32_t;
using uint2 = DirectX::XMUINT2;
using uint3 = DirectX::XMUINT3;
using uint4 = DirectX::XMUINT4;

namespace ShaderTypes {
    inline bool Equal(const float2 &a, const float2 &b) noexcept {
        return DirectX::XMVector2Equal(DirectX::XMLoadFloat2(&a), DirectX::XMLoadFloat2(&b));
    }

    inline bool Equal(const float3 &a, const float3 &b) noexcept {
        return DirectX::XMVector3Equal(DirectX::XMLoadFloat3(&a), DirectX::XMLoadFloat3(&b));
    }

    inline bool Equal(const float4 &a, const float4 &b) noexcept {
        return DirectX::XMVector4Equal(DirectX::XMLoadFloat4(&a), DirectX::XMLoadFloat4(&b));
    }
}

#endif // __cplusplus

#endif // __SHADERTYPES_H__
