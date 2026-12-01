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

#include "RenderWork.h"
#include "Render/Atmosphere/AtmosphereTransmittanceLUT.h"

class AtmosphereTransmittanceRenderWork : public RenderWork {
public:
    AtmosphereTransmittanceRenderWork(uint64_t requestSerial, const AtmosphereTransmittanceLUT::AtmosphereSettings &atmosphere, const AtmosphereTransmittanceLUT::LUTSettings &lut);

    const char *                    GetDebugName() const override { return "AtmosphereTransmittanceRenderWork"; }
    bool                            IsReadyToAttach() const override;
    bool                            RecordCommands(RHI::FrameThreadData *frameThreadData, RHI::CommandList *commandList) override;
    void                            OnCompleted(bool commandListSubmitted) override;

private:
    uint64_t                        requestSerial;
    AtmosphereTransmittanceLUT::AtmosphereSettings atmosphere;
    AtmosphereTransmittanceLUT::LUTSettings lut;
};
