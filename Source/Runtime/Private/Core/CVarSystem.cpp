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
#include "Core/CVarSystem.h"
#include "Core/CVar.h"
#include "Core/Cmds.h"
#include "IO/File.h"
#include <climits>
#include <cstring>
#if defined(_DEBUG)
#include "Platform/PlatformThread.h"
#endif

BE_NAMESPACE_BEGIN

CVarSystem      cvarSystem;
CVarSystem *    CVarSystem::activeSystem = nullptr;

#if defined(_DEBUG)
void CVarSystem::AssertMainThreadAccess() const {
    assert(!initialized || mainThreadId == PlatformThread::GetCurrentThreadId());
}
#endif

void CVarSystem::Init() {
#if defined(_DEBUG)
    mainThreadId = PlatformThread::GetCurrentThreadId();
    assert(mainThreadId != 0);
#endif

    initialized = true;

    cvars.Resize(1024);

    activeSystem = this;
    for (CVar *cvar = CVar::allVars; cvar; cvar = cvar->next) {
        Register(cvar);
    }

    cmdSystem.AddCommand("listCvars", Cmd_ListCVars);
    cmdSystem.AddCommand("cvar_restart", Cmd_Restart);
    cmdSystem.AddCommand("reset", Cmd_Reset);
    cmdSystem.AddCommand("set", Cmd_Set);
    cmdSystem.AddCommand("toggle", Cmd_Toggle);
}

void CVarSystem::Shutdown() {
#if defined(_DEBUG)
    AssertMainThreadAccess();
#endif

    initialized = false;

    cmdSystem.RemoveCommand("listCvars");
    cmdSystem.RemoveCommand("cvar_restart");
    cmdSystem.RemoveCommand("reset");
    cmdSystem.RemoveCommand("set");
    cmdSystem.RemoveCommand("toggle");

    activeSystem = nullptr;
    cvars.Clear();
    cvarHash.Free();
}

const char *CVarSystem::CompleteVariable(const char *partial) {
    int len = Str::Length(partial);
    if (!len) {
        return nullptr;
    }

    const int count = cvars.Count();
    int i;

    // Check full name
    for (i = 0; i < count; i++) {
        if (!Str::Icmp(partial, cvars[i]->name)) {
            return cvars[i]->name;
        }
    }

    // Check partial name
    for (i = 0; i < count; i++) {
        if (!Str::Icmpn(partial, cvars[i]->name, len)) {
            return cvars[i]->name;
        }
    }

    return nullptr;
}

CVar *CVarSystem::Find(const char *name) const {
    if (!name || !*name) {
        return nullptr;
    }

    const int hash = cvarHash.GenerateHash(name, false);
    for (int i = cvarHash.First(hash); i != -1; i = cvarHash.Next(i)) {
        if (!Str::Icmp(cvars[i]->name, name)) {
            return cvars[i];
        }
    }

    return nullptr;
}

void CVarSystem::Register(CVar *cvar) {
#if defined(_DEBUG)
    AssertMainThreadAccess();
#endif
    if (!cvar->name || !*cvar->name || strpbrk(cvar->name, "\\\";")) {
        BE_WARNLOG("Invalid cvar name: %s\n", cvar->name ? cvar->name : "");
        return;
    }

    if (Find(cvar->name) || !cvar->Initialize()) {
        return;
    }

    cvar->ClearModified();
    const int index = cvars.Append(cvar);
    cvarHash.Add(cvarHash.GenerateHash(cvar->name, false), index);
}

void CVarSystem::Unregister(CVar *cvar) {
#if defined(_DEBUG)
    AssertMainThreadAccess();
#endif
    if (!cvar->name) {
        return;
    }
    const int hash = cvarHash.GenerateHash(cvar->name, false);
    for (int i = cvarHash.First(hash); i != -1; i = cvarHash.Next(i)) {
        if (cvars[i] == cvar) {
            cvarHash.RemoveIndex(hash, i);
            cvars.RemoveIndex(i);
            return;
        }
    }
}

void CVarSystem::WriteVariables(File *fp) const {
    const int numCvars = cvars.Count();
    for (int i = 0; i < numCvars; i++) {
        CVar *cvar = cvars[i];

        if (cvar->GetFlags() & CVar::Flag::Archive) {
            fp->Printf("set %s \"%s\"\n", cvar->name, cvar->GetString());
        }
    }
}

CVar *CVarSystem::SetCVarString(const char *name, const char *value) {
    CVar *cvar = Find(name);
    if (cvar) {
        cvar->SetString(value);
    }
    return cvar;
}

CVar *CVarSystem::SetCVarBool(const char *name, bool value) {
    CVar *cvar = Find(name);
    if (cvar) {
        cvar->SetBool(value);
    }
    return cvar;
}

CVar *CVarSystem::SetCVarFloat(const char *name, float value) {
    CVar *cvar = Find(name);
    if (cvar) {
        cvar->SetFloat(value);
    }
    return cvar;
}

CVar *CVarSystem::SetCVarInteger(const char *name, int value) {
    CVar *cvar = Find(name);
    if (cvar) {
        cvar->SetInteger(value);
    }
    return cvar;
}

const char *CVarSystem::GetCVarString(const char *name) const {
    CVar *cvar = Find(name);
    if (!cvar) {
        return "";
    }
    return cvar->GetString();
}

bool CVarSystem::GetCVarBool(const char *name) const {
    CVar *cvar = Find(name);
    if (!cvar) {
        return false;
    }
    return cvar->GetBool();
}

float CVarSystem::GetCVarFloat(const char *name) const {
    CVar *cvar = Find(name);
    if (!cvar) {
        return 0.0f;
    }
    return cvar->GetFloat();
}

int CVarSystem::GetCVarInteger(const char *name) const {
    CVar *cvar = Find(name);
    if (!cvar) {
        return 0;
    }
    return cvar->GetInteger();
}

void CVarSystem::ClearModified() {
    for (int i = 0; i < cvars.Count(); i++) {
        CVar *cvar = cvars[i];
        cvar->ClearModified();
    }
}

bool CVarSystem::Command(const CmdArgs &args) {
    CVar *cvar = Find(args.Argv(0));
    if (!cvar) {
        return false;
    }

    if (args.Argc() == 1) {
        // Print cvar information if no parameters are specified
        BE_LOG("%s is: \"%s\" default: \"%s\"\ndescription: %s\n", cvar->name, cvar->GetString(), cvar->GetDefaultString(), cvar->desc);
        return true;
    }

    if (args.Argc() != 2) {
        BE_LOG("usage: %s <value>\n", cvar->name);
        return true;
    }

    cvar->SetString(args.Argv(1));
    return true;
}

void CVarSystem::ApplyDelta(const char *name, const char *amount, Operation operation) {
    CVar *cvar = Find(name);
    if (!cvar) {
        return;
    }

    if (cvar->GetType() == CVar::Type::Integer) {
        int delta;
        if (!CVar::ParseValue(amount, delta)) {
            BE_WARNLOG("Invalid integer amount '%s' for cvar '%s'\n", amount, name);
            return;
        }
        const int64_t current = cvar->GetInteger();
        const int64_t result = operation == Operation::Add ? current + delta : current - delta;
        if (result < INT_MIN || result > INT_MAX) {
            BE_WARNLOG("Integer overflow for cvar '%s'\n", name);
            return;
        }
        cvar->SetInteger(static_cast<int>(result));
    } else {
        float delta;
        if (!CVar::ParseValue(amount, delta)) {
            BE_WARNLOG("Invalid amount '%s' for cvar '%s'\n", amount, name);
            return;
        }
        const float current = cvar->GetFloat();
        cvar->SetFloat(operation == Operation::Add ? current + delta : current - delta);
    }
}

//--------------------------------------------------------------------------------------------------
//
//  CVar command
//
//--------------------------------------------------------------------------------------------------

void CVarSystem::Cmd_ListCVars(const CmdArgs &args) {
    const char *partialString;
    int len;

    if (args.Argc() > 1) {
        partialString = args.Argv(1);
        len = Str::Length(partialString);
    } else {
        partialString = nullptr;
        len = 0;
    }

    int num = 0;
    for (int i = 0; i < cvarSystem.cvars.Count(); i++) {
        CVar *cvar = cvarSystem.cvars[i];

        if (partialString && Str::Icmpn(partialString, cvar->name, len)) {
            continue;
        }

        const int cvarFlags = cvar->GetFlags();
        char flags[32];
        flags[0] = cvarFlags & CVar::Flag::Archive  ? 'A' : ' ';
        flags[1] = cvarFlags & CVar::Flag::ReadOnly ? 'R' : ' ';
        flags[2] = 0;

        static constexpr const char *typeNames[] = { "bool", "integer", "float", "string" };
        BE_LOG("%4s %8s %s = %s\n", flags, typeNames[static_cast<int>(cvar->GetType())], cvar->name, cvar->GetString());

        num++;
    }

    BE_LOG("%i total cvars", num);
    if (partialString) {
        BE_LOG(" beginning with \"%s\"", partialString);
    }
    BE_LOG("\n");
}

void CVarSystem::Cmd_Restart(const CmdArgs &args) {
    for (int i = 0; i < cvarSystem.cvars.Count(); i++) {
        CVar *cvar = cvarSystem.cvars[i];
        cvar->Reset();
    }

    BE_LOG("all cvars set to default\n");
}

void CVarSystem::Cmd_Reset(const CmdArgs &args) {
    if (args.Argc() > 1) {
        cvarSystem.SetCVarString(args.Argv(1), nullptr);
    } else {
        BE_LOG("usage: reset <variable>\n");
    }
}

void CVarSystem::Cmd_Set(const CmdArgs &args) {
    if (args.Argc() == 3) {
        cvarSystem.SetCVarString(args.Argv(1), args.Argv(2));
    } else {
        BE_LOG("usage: set <variable> <value>\n");
    }
}

void CVarSystem::Cmd_Toggle(const CmdArgs &args) {
    if (args.Argc() == 1) {
        BE_LOG("usage:\n");
        BE_LOG("toggle <variable> - toggles between 0 and 1\n");
        BE_LOG("toggle <variable> <value> - toggles between 0 and <value>\n");
        BE_LOG("toggle <variable> [string-1] [string-2]...[string-n] - cycles through all strings\n");
        return;
    }

    const char *arg = args.Argv(1);
    CVar *cvar = cvarSystem.Find(arg);
    if (!cvar) {
        BE_LOG("unknown variable\n");
        return;
    }

    if (args.Argc() == 2) {
        cvar->SetBool(!cvar->GetBool());
    } else if (args.Argc() == 3) {
        cvar->SetString(cvar->Matches(args.Argv(2)) ? "0" : args.Argv(2));
    } else {
        int next = 2;
        for (int i = 2; i < args.Argc(); ++i) {
            if (cvar->Matches(args.Argv(i))) {
                next = i + 1 < args.Argc() ? i + 1 : 2;
                break;
            }
        }
        cvar->SetString(args.Argv(next));
    }
}

BE_NAMESPACE_END
