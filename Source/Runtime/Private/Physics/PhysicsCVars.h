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

#include "Core/CVar.h"

BE_NAMESPACE_BEGIN

/*
-------------------------------------------------------------------------------

    Physics Console Variables

-------------------------------------------------------------------------------
*/

extern TCVar<bool>      physics_enable;
extern TCVar<int>       physics_showWireframe;
extern TCVar<int>       physics_showAABB;
extern TCVar<int>       physics_showContactPoints;
extern TCVar<int>       physics_showNormals;
extern TCVar<int>       physics_showConstraints;
extern TCVar<bool>      physics_noDeactivation;
extern TCVar<bool>      physics_enableCCD;

BE_NAMESPACE_END
