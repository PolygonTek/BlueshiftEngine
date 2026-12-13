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

#include "Math/Matrix.h"

class TimeOfDay {
public:
    struct Settings {
        BE1::Vec3               rotationAxis;           ///< Shared rotation axis in world space.
        BE1::Mat3               referenceSunAxis;       ///< Orientation of the sun's directional light at noon. Light travels along axis[0].
        BE1::Mat3               referenceMoonAxis;      ///< Orientation of the moon's directional light at noon.
        BE1::Mat3               referenceNightSkyAxis;  ///< Local-to-world rotation of the night sky at noon.

        Settings();
    };

    const Settings &            GetSettings() const { return settings; }
    void                        SetSettings(const Settings &settings);

    double                      GetHour() const { return hour; }
    void                        SetHour(double hour);

    double                      GetTimeScale() const { return timeScale; }
    void                        SetTimeScale(double scale);

    bool                        IsPlaying() const { return playing; }
    void                        SetPlaying(bool playing) { this->playing = playing; }

    void                        Update(double deltaSeconds);

    const BE1::Mat3 &           GetSunAxis() const { return sunAxis; }
    const BE1::Mat3 &           GetMoonAxis() const { return moonAxis; }
    const BE1::Mat3 &           GetNightSkyAxis() const { return nightSkyAxis; }

private:
    static constexpr double     HoursPerDay = 24.0;
    static constexpr double     ReferenceHour = 12.0;

    void                        UpdateAxes();

    Settings                    settings;
    double                      hour = ReferenceHour;    // [0, 24)
    double                      timeScale = 1.0;         // 실제 1초 동안 진행할 게임 시간 (초).
    bool                        playing = false;

    BE1::Mat3                   sunAxis = settings.referenceSunAxis;
    BE1::Mat3                   moonAxis = settings.referenceMoonAxis;
    BE1::Mat3                   nightSkyAxis = settings.referenceNightSkyAxis;
};
