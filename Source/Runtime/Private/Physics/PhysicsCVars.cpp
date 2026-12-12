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
#include "Core/CVar.h"

BE_NAMESPACE_BEGIN

CVAR(bool, physics_enable, true, 0, "");
CVAR(int, physics_showWireframe, 0, 0, "show debug wireframe in physics engine");
CVAR(int, physics_showAABB, 0, 0, "show debug AABB in physics engine");
CVAR(int, physics_showContactPoints, 0, 0, "");
CVAR(int, physics_showNormals, 0, 0, "");
CVAR(int, physics_showConstraints, 0, 0, "");
CVAR(bool, physics_noDeactivation, false, 0, "");
CVAR(bool, physics_enableCCD, true, 0, "");

BE_NAMESPACE_END
