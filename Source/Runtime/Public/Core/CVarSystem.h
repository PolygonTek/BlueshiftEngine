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

#include "Containers/Array.h"
#include "Containers/HashIndex.h"

BE_NAMESPACE_BEGIN

class CmdArgs;
class CVar;
class File;

/*
---------------------------------------------------------------------------------------------------

    Console Variable System

---------------------------------------------------------------------------------------------------
*/

class CVarSystem {
public:
    friend class CVar;
    friend class CmdSystem;

    void                    Init();
    void                    Shutdown();

    bool                    IsInitialized() const { return initialized; }

    const char *            CompleteVariable(const char *partial);

    void                    Register(CVar *cvar);

    const Array<CVar *> &   GetArray() const { return cvars; }

    CVar *                  Find(const char *name) const;

    CVar *                  SetCVarString(const char *name, const char *value);
    CVar *                  SetCVarBool(const char *name, const bool value);
    CVar *                  SetCVarFloat(const char *name, const float value);
    CVar *                  SetCVarInteger(const char *name, const int value);

    const char *            GetCVarString(const char *name) const;
    bool                    GetCVarBool(const char *name) const;
    float                   GetCVarFloat(const char *name) const;
    int                     GetCVarInteger(const char *name) const;

    void                    ClearModified();

    void                    WriteVariables(File *fp) const;

private:
#if defined(_DEBUG)
    void                    AssertMainThreadAccess() const;
    uint64_t                mainThreadId = 0;
#endif

    static CVarSystem *     activeSystem;

    Array<CVar *>           cvars;
    HashIndex               cvarHash;
    bool                    initialized = false;

    bool                    Command(const CmdArgs &args);

    void                    Unregister(CVar *cvar);

    enum class Operation : uint8_t {
        Add,
        Subtract
    };

    void                    IncrementCVar(const char *name, const char *amount) { ApplyDelta(name, amount, Operation::Add); }
    void                    DecrementCVar(const char *name, const char *amount) { ApplyDelta(name, amount, Operation::Subtract); }
    void                    ApplyDelta(const char *name, const char *amount, Operation operation);

    static void             Cmd_ListCVars(const CmdArgs &args);
    static void             Cmd_Restart(const CmdArgs &args);
    static void             Cmd_Reset(const CmdArgs &args);
    static void             Cmd_Set(const CmdArgs &args);
    static void             Cmd_Toggle(const CmdArgs &args);
};

extern CVarSystem           cvarSystem;

BE_NAMESPACE_END
