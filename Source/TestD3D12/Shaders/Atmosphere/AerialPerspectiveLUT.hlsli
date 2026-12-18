#ifndef __AERIAL_PERSPECTIVE_LUT_HLSLI__
#define __AERIAL_PERSPECTIVE_LUT_HLSLI__

// 카메라에서 경계까지의 거리 (km). AP 시작점 근처에 경계를 촘촘히 배치한다.
float AerialPerspectiveSliceDistance(uint slice, float startDistanceKm, float sliceDistanceScale) {
    // startDistance + (maxDistance - startDistance) * (slice / sliceCount)^2
    return startDistanceKm + float(slice * slice) * sliceDistanceScale;
}

// AP 시작점부터 표면까지의 광선 거리를 3D LUT 의 w 좌표로 변환한다.
// 시작 거리와 최대 거리는 각각 첫 texel 과 마지막 texel 의 중심에 대응한다.
float AerialPerspectiveLUTCoordW(float distanceFromStart, float sliceDistanceScaleRcp, uint sliceCount) {
    const float d = clamp(distanceFromStart * sliceDistanceScaleRcp, 0.0f, float(sliceCount * sliceCount));
    const float i = floor(sqrt(d));
    const float t = saturate((d - i * i) / (2.0f * i + 1.0f));
    return (i + t + 0.5f) / float(sliceCount + 1);
}

#endif
