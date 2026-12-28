#include "TransposeInterop.h"

#define COMMON_ROOT_SIGNATURE "RootFlags(0), " \
    "DescriptorTable(SRV(t0), UAV(u0)), " \
    "RootConstants(num32BitConstants=2, b0)"

cbuffer TransposeCB : register(b0) {
    TransposeComplexParams transposeParams;
}

// inputWidth x inputHeight 행렬이 row-major 로 연속으로 배치된 입력 버퍼
StructuredBuffer<float2> inputBuffer : register(t0);

// inputHeight x inputWidth 행렬이 row-major 로 연속으로 배치될 출력 버퍼
RWStructuredBuffer<float2> outputBuffer : register(u0);

// +1 padding 은 transpose 된 타일을 읽을 때 shared memory bank conflict 를 줄이기 위한 것이다.
groupshared float2 tile[TransposeComplexTileSize][TransposeComplexTileSize + 1];

// 스레드 그룹 하나가 16x16 타일 하나를 처리한다.
// 타일을 shared memory 에 올린 뒤, 타일 내부를 transpose 해서 전치된 타일 위치에 쓴다.
[RootSignature(COMMON_ROOT_SIGNATURE)]
[numthreads(TransposeComplexTileSize, TransposeComplexTileSize, 1)]
void CSMain(uint3 groupId : SV_GroupID, uint3 groupThreadId : SV_GroupThreadID) {
    uint matrixElementCount = transposeParams.inputWidth * transposeParams.inputHeight;
    uint matrixBase = groupId.z * matrixElementCount;

    uint2 srcCoord = groupId.xy * TransposeComplexTileSize + groupThreadId.xy;
    uint srcIndex = matrixBase + srcCoord.y * transposeParams.inputWidth + srcCoord.x;

    tile[groupThreadId.y][groupThreadId.x] = inputBuffer[srcIndex];

    GroupMemoryBarrierWithGroupSync();

    uint2 dstCoord = groupId.yx * TransposeComplexTileSize + groupThreadId.xy;
    uint dstIndex = matrixBase + dstCoord.y * transposeParams.inputHeight + dstCoord.x;

    outputBuffer[dstIndex] = tile[groupThreadId.x][groupThreadId.y];
}
