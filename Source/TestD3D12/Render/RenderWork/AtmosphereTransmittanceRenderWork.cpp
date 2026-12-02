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
#include "AtmosphereTransmittanceRenderWork.h"
#include "Render/RenderSystem.h"

AtmosphereTransmittanceRenderWork::AtmosphereTransmittanceRenderWork(uint64_t requestSerial, const AtmosphereSettings &atmosphereSettings, const AtmosphereTransmittanceLUT::LUTSettings &lutSettings) :
    requestSerial(requestSerial), atmosphereSettings(atmosphereSettings), lutSettings(lutSettings) {
}

bool AtmosphereTransmittanceRenderWork::IsReadyToAttach() const {
    return renderSystem->GetAtmosphereTransmittanceLUT().IsPipelineReady();
}

bool AtmosphereTransmittanceRenderWork::RecordCommands(RHI::FrameThreadData *, RHI::CommandList *commandList) {
    assert(!renderSystem->IsUsingRenderThread() || RenderSystem::IsInRenderThread());
    AtmosphereTransmittanceLUT &generator = renderSystem->GetAtmosphereTransmittanceLUT();
    return generator.SetSettings(atmosphereSettings, lutSettings) && generator.Generate(commandList);
}

void AtmosphereTransmittanceRenderWork::OnCompleted(bool commandListSubmitted) {
    renderSystem->CompleteAtmosphereTransmittanceGeneration(requestSerial, commandListSubmitted);
}
