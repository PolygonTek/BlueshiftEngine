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

class RenderWorld;

namespace BE1 {
    class PhysicsWorld;
    class Vec3;
}

class Scene {
public:
    virtual ~Scene() = default;

    virtual void                Init(RenderWorld *renderWorld, BE1::PhysicsWorld *physicsWorld) = 0;
    virtual void                Shutdown() = 0;

                                /// PhysicsWorld::SIG_PreStep 에서 fixed substep 마다 호출된다.
    virtual void                FixedUpdate(float) {}

                                /// 전체 physics step 이후 frame 당 한 번 호출된다.
    virtual void                Update(uint64_t elapsedUsec) = 0;

                                /// 무한 원근 투영에서도 장면 컬링에는 유한한 원거리가 필요하다.
    virtual float               GetMinCameraFarDistance(const BE1::Vec3 &) const { return 0.0f; }

#ifdef ENABLE_IMGUI
    virtual void                BuildImGui() = 0;
#endif
};
