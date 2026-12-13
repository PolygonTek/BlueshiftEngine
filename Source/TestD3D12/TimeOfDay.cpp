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
#include "TimeOfDay.h"

TimeOfDay::Settings::Settings() {
    // Set the rotation axis to 10° azimuth and 42° elevation so the sun crosses the horizon at 6 AM and 6 PM.
    rotationAxis = BE1::Angles(0.0f, -42.0f, 10.0f).ToXAxis();

    // Each light's X axis points from the celestial body toward the observer.
    referenceSunAxis = BE1::Angles(0.0f, 48.0f, 190.0f + 180.0f).ToMat3();
    referenceMoonAxis = BE1::Angles(0.0f, -48.0f, 10.0f + 180.0f).ToMat3();
    referenceNightSkyAxis = BE1::Mat3::identity;
}

void TimeOfDay::SetSettings(const Settings &newSettings) {
    BE1::Vec3 rotationAxis = newSettings.rotationAxis;
    if (rotationAxis != settings.rotationAxis && !rotationAxis.SafeNormalize()) {
        return;
    }

    if (rotationAxis == settings.rotationAxis &&
        newSettings.referenceSunAxis == settings.referenceSunAxis &&
        newSettings.referenceMoonAxis == settings.referenceMoonAxis &&
        newSettings.referenceNightSkyAxis == settings.referenceNightSkyAxis) {
        return;
    }

    settings = newSettings;
    settings.rotationAxis = rotationAxis;
    UpdateAxes();
}

void TimeOfDay::SetHour(double newHour) {
    if (newHour < 0.0) {
        newHour = std::fmod(newHour, HoursPerDay) + HoursPerDay;
    }
    if (newHour >= HoursPerDay) {
        newHour = std::fmod(newHour, HoursPerDay);
    }

    if (hour != newHour) {
        hour = newHour;
        UpdateAxes();
    }
}

void TimeOfDay::SetTimeScale(double scale) {
    timeScale = scale;
}

void TimeOfDay::Update(double deltaSeconds) {
    if (playing) {
        if (timeScale != 0.0 && deltaSeconds != 0.0) {
            SetHour(hour + deltaSeconds * timeScale / 3600.0);
        }
    }
}

void TimeOfDay::UpdateAxes() {
    // Compute rotations from the noon orientations so setting the time directly gives the same result as playback.
    const float angle = static_cast<float>((hour - ReferenceHour) * (BE1::Math::DoubleTwoPi / HoursPerDay));
    const BE1::Mat3 rotation = BE1::Quat::FromAngleAxis(angle, settings.rotationAxis).ToMat3();

    sunAxis = rotation * settings.referenceSunAxis;
    moonAxis = rotation * settings.referenceMoonAxis;
    nightSkyAxis = rotation * settings.referenceNightSkyAxis;
}
