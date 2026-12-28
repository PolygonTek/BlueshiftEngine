#include "FFTInterop.h"
#include "FFTCommon.hlsli"

#define COMMON_ROOT_SIGNATURE "RootFlags(0), " \
    "DescriptorTable(SRV(t0), SRV(t1), UAV(u0)), " \
    "RootConstants(num32BitConstants=3, b0)"

cbuffer MultiplySpectrum2DCB : register(b0) {
    MultiplySpectrum2DParams multiplyParams;
}

StructuredBuffer<float2> lhsSpectrumBuffer : register(t0);
StructuredBuffer<float2> rhsSpectrumBuffer : register(t1);
RWStructuredBuffer<float2> outputSpectrumBuffer : register(u0);

[RootSignature(COMMON_ROOT_SIGNATURE)]
[numthreads(MultiplySpectrum2DBlockSize, 1, 1)]
void CSMain(uint3 dispatchThreadId : SV_DispatchThreadID) {
    const uint columnIndex = dispatchThreadId.x;
    const uint rowIndex = dispatchThreadId.y;
    const uint planeIndex = dispatchThreadId.z;
    if (columnIndex >= multiplyParams.rowLength) {
        return;
    }

    const uint rowBase = (planeIndex * multiplyParams.rowsPerPlane + rowIndex) * multiplyParams.rowLength;
    const uint elementIndex = rowBase + columnIndex;

    // complex 값끼리 곱한다.
    outputSpectrumBuffer[elementIndex] = ComplexMul(lhsSpectrumBuffer[elementIndex], rhsSpectrumBuffer[elementIndex]) * multiplyParams.scale;
}
