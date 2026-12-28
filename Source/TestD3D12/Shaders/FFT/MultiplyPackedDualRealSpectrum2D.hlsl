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

#include "MultiplyPackedSpectrum2DCommon.hlsli"

[RootSignature(COMMON_ROOT_SIGNATURE)]
[numthreads(MultiplySpectrum2DBlockSize, 1, 1)]
void CSMain(uint3 dispatchThreadId : SV_DispatchThreadID) {
    // W x H 입력의 전치된 spectrum 은 plane 당 길이 H 인 행 W 개로 저장한다.
    const uint columnIndex = dispatchThreadId.x;
    const uint rowIndex = dispatchThreadId.y;
    const uint planeIndex = dispatchThreadId.z;
    if (columnIndex >= multiplyParams.rowLength) {
        return;
    }

    const uint rowBase = (planeIndex * multiplyParams.rowsPerPlane + rowIndex) * multiplyParams.rowLength;
    const uint elementIndex = rowBase + columnIndex;

    // 0 번과 W/2 번 행에는 각각 첫 번째와 두 번째 입력의 가로 FFT 에서 얻은 DC/Nyquist 를
    // packed complex 로 묶어 세로 FFT 한 결과가 들어있다. 두 행 모두 켤레 대칭 위치는 H 를 기준으로 구한다.
    if (rowIndex == 0 || rowIndex == (multiplyParams.rowsPerPlane >> 1u)) {
        outputSpectrumBuffer[elementIndex] = PackDCNyquistRowProduct(rowBase, columnIndex, multiplyParams.rowLength) * multiplyParams.scale;
    } else {
        // 나머지 element 는 complex 값이므로 그냥 곱하기만 하면 된다.
        outputSpectrumBuffer[elementIndex] = ComplexMul(lhsSpectrumBuffer[elementIndex], rhsSpectrumBuffer[elementIndex]) * multiplyParams.scale;
    }
}
