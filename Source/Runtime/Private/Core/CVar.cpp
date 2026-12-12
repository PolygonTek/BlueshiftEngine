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
#include "Core/CVarSystem.h"
#include <cerrno>
#include <charconv>
#include <climits>
#include <cmath>
#include <cstdlib>
#include <cstring>

BE_NAMESPACE_BEGIN

CVar *CVar::allVars = nullptr;

CVar::CVar(const char *name, Type type, int flags, const char *description, bool hasRange)
    : name(name), desc(description), type(type), hasRange(hasRange), flags(flags) {
}

void CVar::Register() {
    // CVar 의 수명은 선언한 쪽에서 관리한다. 재초기화할 때도 살아 있는 변수만 등록한다.
    next = allVars;
    allVars = this;

    if (CVarSystem::activeSystem) {
        CVarSystem::activeSystem->Register(this);
    } else {
        flags |= Flag::Static;
    }
}

CVar::~CVar() {
    if (CVarSystem::activeSystem) {
        CVarSystem::activeSystem->Unregister(this);
    }

    for (CVar **link = &allVars; *link; link = &(*link)->next) {
        if (*link == this) {
            *link = next;
            break;
        }
    }
}

#if defined(_DEBUG)
void CVar::AssertMainThreadAccess() {
    cvarSystem.AssertMainThreadAccess();
}
#endif

bool CVar::CanSet() const {
#if defined(_DEBUG)
    AssertMainThreadAccess();
#endif
    if (flags & Flag::ReadOnly) {
        BE_LOG("%s is readonly\n", name);
        return false;
    }
    return true;
}

bool CVar::ParseValue(const char *text, int &value) {
    char *end = nullptr;
    errno = 0;
    const long long parsed = ::strtoll(text, &end, 0);
    if (end == text || errno == ERANGE || parsed < INT_MIN || parsed > INT_MAX) {
        return false;
    }

    // 이전 inc/dec 명령은 정수도 "%f" 형식으로 저장했다.
    if (*end == '.' && end[1] == '0' && !strpbrk(text, "xX")) {
        ++end;
        while (*end == '0') {
            ++end;
        }
    }

    if (*end != '\0') {
        return false;
    }

    value = static_cast<int>(parsed);
    return true;
}

bool CVar::ParseValue(const char *text, float &value) {
    if (*text == '+') {
        ++text;
        if (*text == '-') {
            return false;
        }
    }

    const char *end = text + strlen(text);
    const auto result = std::from_chars(text, end, value);
    return result.ec == std::errc() && result.ptr == end && std::isfinite(value);
}

bool CVar::ParseValue(const char *text, bool &value) {
    if (!Str::Icmp(text, "true")) {
        value = true;
        return true;
    }

    if (!Str::Icmp(text, "false")) {
        value = false;
        return true;
    }

    int integer;
    if (!ParseValue(text, integer)) {
        return false;
    }

    value = integer != 0;
    return true;
}

template <typename T, size_t N>
static void FormatValue(T value, char (&text)[N]) {
    if constexpr (std::is_same_v<T, bool>) {
        text[0] = value ? '1' : '0';
        text[1] = '\0';
    } else {
        const auto result = std::to_chars(text, text + sizeof(text) - 1, value);
        assert(result.ec == std::errc());
        *result.ptr = '\0';
    }
}

template <typename T>
bool TCVar<T>::Initialize() {
    if constexpr (!std::is_same_v<T, bool>) {
        if (const auto *range = GetRange<T>()) {
            const T minimum = range->GetMinValue();
            const T maximum = range->GetMaxValue();
            bool valid = minimum <= maximum;
            if constexpr (std::is_same_v<T, float>) {
                valid = valid && std::isfinite(minimum) && std::isfinite(maximum);
            }
            if (!valid) {
                BE_ERRLOG("Invalid range for cvar '%s'\n", GetName());
                return false;
            }
        }
    }
    if (!Validate(defaultValue)) {
        return false;
    }
    value = defaultValue;
    cachedString[0] = '\0';
    return true;
}

template <typename T>
bool TCVar<T>::Validate(T &candidate) const {
    if constexpr (std::is_same_v<T, float>) {
        if (!std::isfinite(candidate)) {
            BE_WARNLOG("Non-finite value for cvar '%s'\n", GetName());
            return false;
        }
    }
    if constexpr (!std::is_same_v<T, bool>) {
        if (const auto *range = GetRange<T>()) {
            const T minimum = range->GetMinValue();
            const T maximum = range->GetMaxValue();
            const T clamped = BE1::Clamp(candidate, minimum, maximum);
            if (clamped != candidate) {
                if constexpr (std::is_same_v<T, int>) {
                    BE_WARNLOG("cvar '%s' out of range (%d outside [%d, %d])\n", GetName(), candidate, minimum, maximum);
                } else {
                    BE_WARNLOG("cvar '%s' out of range (%.9g outside [%.9g, %.9g])\n", GetName(), candidate, minimum, maximum);
                }
                candidate = clamped;
            }
        }
    }
    return true;
}

template <typename T>
void TCVar<T>::Assign(T candidate) {
    if (Validate(candidate) && value != candidate) {
        value = candidate;
        cachedString[0] = '\0';
        SetModified();
    }
}

template <typename T>
void TCVar<T>::Set(T newValue) {
    if (CanSet()) {
        Assign(newValue);
    }
}

template <typename T>
void TCVar<T>::SetString(const char *text) {
    if (!CanSet()) {
        return;
    }
    T candidate = defaultValue;
    if (text && !ParseValue(text, candidate)) {
        BE_WARNLOG("Invalid value '%s' for cvar '%s'\n", text, GetName());
        return;
    }
    Assign(candidate);
}

template <typename T>
bool TCVar<T>::Matches(const char *text) const {
    T candidate;
    return ParseValue(text, candidate) && Get() == candidate;
}

template <typename T>
const char *TCVar<T>::GetString() const {
    const T current = Get();
    if (!cachedString[0]) {
        FormatValue(current, cachedString);
    }
    return cachedString;
}

template <typename T>
const char *TCVar<T>::GetDefaultString() const {
    char text[24];
    FormatValue(defaultValue, text);
    return va("%s", text);
}

template class BE_API TCVar<bool>;
template class BE_API TCVar<int>;
template class BE_API TCVar<float>;

bool TCVar<Str>::Initialize() {
    value = defaultValue;
    return true;
}

void TCVar<Str>::Set(const char *text) {
    if (!CanSet()) {
        return;
    }

    const char *candidate = text ? text : defaultValue.c_str();
    if (value != candidate) {
        value = candidate;
        SetModified();
    }
}

bool CVar::GetBool() const {
    return type == Type::Float ? GetFloat() != 0.0f : GetInteger() != 0;
}

int CVar::GetInteger() const {
    switch (type) {
    case Type::Bool:
        return static_cast<const TCVar<bool> *>(this)->Get() ? 1 : 0;
    case Type::Integer:
        return static_cast<const TCVar<int> *>(this)->Get();
    case Type::Float: {
        const float number = static_cast<const TCVar<float> *>(this)->Get();
        if (number >= -static_cast<float>(INT_MIN)) {
            return INT_MAX;
        }
        return number <= static_cast<float>(INT_MIN) ? INT_MIN : static_cast<int>(number);
    }
    case Type::String:
        return Str::ToI32(GetString());
    }
    return 0;
}

float CVar::GetFloat() const {
    if (type == Type::Float) {
        return static_cast<const TCVar<float> *>(this)->Get();
    }

    if (type == Type::String) {
        return static_cast<float>(atof(GetString()));
    }

    return static_cast<float>(GetInteger());
}

template <typename T>
void CVar::SetNumber(T newValue) {
    switch (type) {
    case Type::Bool:
        static_cast<TCVar<bool> *>(this)->Set(newValue != 0);
        break;
    case Type::Integer:
        if constexpr (std::is_same_v<T, float>) {
            if (newValue < static_cast<float>(INT_MIN) || newValue >= -static_cast<float>(INT_MIN)) {
                BE_WARNLOG("Integer overflow for cvar '%s'\n", name);
                return;
            }
        }
        static_cast<TCVar<int> *>(this)->Set(static_cast<int>(newValue));
        break;
    case Type::Float:
        static_cast<TCVar<float> *>(this)->Set(static_cast<float>(newValue));
        break;
    case Type::String: {
        char text[24];
        FormatValue(newValue, text);
        SetString(text);
        break;
    }
    }
}

void CVar::SetFloat(float newValue) {
    if (!std::isfinite(newValue)) {
        BE_WARNLOG("Non-finite value for cvar '%s'\n", name);
        return;
    }

    SetNumber(newValue);
}

void CVar::SetInteger(int newValue) {
    SetNumber(newValue);
}

void CVar::SetBool(bool newValue) {
    SetNumber(newValue);
}

BE_NAMESPACE_END
