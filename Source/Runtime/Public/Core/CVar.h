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

#if defined(_DEBUG)
#define BE_CVAR_ASSERT_MAIN_THREAD() AssertMainThreadAccess()
#else
#define BE_CVAR_ASSERT_MAIN_THREAD() ((void)0)
#endif

#define CVAR(type, name, value, flags, description) \
    BE1::TCVar<type> name(#name, value, flags, description)

#define CVAR_MINMAX(type, name, value, flags, description, minimum, maximum) \
    BE1::TRangedCVar<type> name(#name, value, flags, description, minimum, maximum)

#include "Core/Str.h"
#include <type_traits>

BE_NAMESPACE_BEGIN

template <typename T> class TRangedCVar;

/*
---------------------------------------------------------------------------------------------------

    Console Variable

---------------------------------------------------------------------------------------------------
*/

class BE_API CVar {
    friend class CVarSystem;

public:
    enum class Type : uint8_t {
        Bool,
        Integer,
        Float,
        String
    };

    enum Flag {
        All                 = -1,
        Modified            = BIT(0),
        Static              = BIT(1),
        ReadOnly            = BIT(2),
        Archive             = BIT(3)
    };

    virtual ~CVar();
    CVar(const CVar &) = delete;
    CVar &operator=(const CVar &) = delete;

    const char *            GetName() const { return name; }
    const char *            GetDescription() const { return desc; }
    Type                    GetType() const { return type; }
    int                     GetFlags() const { BE_CVAR_ASSERT_MAIN_THREAD(); return flags; }

    bool                    IsModified() const { BE_CVAR_ASSERT_MAIN_THREAD(); return flags & Flag::Modified; }
    void                    SetModified() { BE_CVAR_ASSERT_MAIN_THREAD(); flags |= Flag::Modified; }
    void                    ClearModified() { BE_CVAR_ASSERT_MAIN_THREAD(); flags &= ~Flag::Modified; }

    virtual const char *    GetString() const = 0;
    float                   GetFloat() const;
    int                     GetInteger() const;
    bool                    GetBool() const;

    virtual void            SetString(const char *value) = 0;
    void                    SetFloat(float value);
    void                    SetInteger(int value);
    void                    SetBool(bool value);
    void                    Reset() { SetString(nullptr); }

    template <typename T>
    const TRangedCVar<T> *  GetRange() const;

protected:
    CVar(const char *name, Type type, int flags, const char *description, bool hasRange);
    void                    Register();
    bool                    CanSet() const;

    static bool             ParseValue(const char *text, int &value);
    static bool             ParseValue(const char *text, float &value);
    static bool             ParseValue(const char *text, bool &value);

#if defined(_DEBUG)
    // CVar 값과 modified 상태는 CVarSystem::Init() 을 호출한 스레드에서만 접근한다.
    static void             AssertMainThreadAccess();
#endif

private:
    virtual bool            Initialize() = 0;
    virtual const char *    GetDefaultString() const = 0;
    virtual bool            Matches(const char *text) const = 0;

    template <typename T>
    void                    SetNumber(T value);

    const char *            name;
    const char *            desc;
    Type                    type;
    bool                    hasRange;
    int                     flags;
    CVar *                  next = nullptr;

    static CVar *           allVars;
};

template <typename T>
class TCVar : public CVar {
    static_assert(std::is_same_v<T, bool> || std::is_same_v<T, int> || std::is_same_v<T, float>);
    friend class TRangedCVar<T>;

public:
    static constexpr Type ValueType = std::is_same_v<T, bool> ? Type::Bool : (std::is_same_v<T, int> ? Type::Integer : Type::Float);

    TCVar(const char *name, T value, int flags, const char *description)
        : TCVar(name, value, flags, description, false) {
        Register();
    }

    T                       Get() const { BE_CVAR_ASSERT_MAIN_THREAD(); return value; }
    T                       GetDefaultValue() const { return defaultValue; }
    void                    Set(T newValue);

    const char *            GetString() const override;
    void                    SetString(const char *text) override;

private:
    // 범위가 있는 경우에는 minValue 와 maxValue 초기화 이후에 등록한다.
    TCVar(const char *name, T value, int flags, const char *description, bool hasRange)
        : CVar(name, ValueType, flags, description, hasRange), value(value), defaultValue(value) {}

    bool                    Initialize() override;
    const char *            GetDefaultString() const override;
    bool                    Matches(const char *text) const override;
    bool                    Validate(T &candidate) const;
    void                    Assign(T candidate);

    T                       value;
    T                       defaultValue;

    // 부호와 문자열 끝을 포함한다. 숫자를 문자열로 요청한 경우에만 채운다.
    static constexpr int    StringCapacity = std::is_same_v<T, bool> ? 2 : (std::is_same_v<T, int> ? 12 : 24);
    mutable char            cachedString[StringCapacity] = {};
};

template <typename T>
class TRangedCVar final : public TCVar<T> {
    static_assert(std::is_same_v<T, int> || std::is_same_v<T, float>);

public:
    TRangedCVar(const char *name, T value, int flags, const char *description, T minimum, T maximum)
        : TCVar<T>(name, value, flags, description, true), minValue(minimum), maxValue(maximum) {
        this->Register();
    }

    T                       GetMinValue() const { return minValue; }
    T                       GetMaxValue() const { return maxValue; }

private:
    const T                 minValue;
    const T                 maxValue;
};

template <typename T>
BE_INLINE const TRangedCVar<T> *CVar::GetRange() const {
    return hasRange && type == TCVar<T>::ValueType ? static_cast<const TRangedCVar<T> *>(this) : nullptr;
}

template <>
class BE_API TCVar<Str> final : public CVar {
public:
    TCVar(const char *name, const char *value, int flags, const char *description)
        : CVar(name, Type::String, flags, description, false), defaultValue(value) {
        Register();
    }

    const Str &             Get() const { BE_CVAR_ASSERT_MAIN_THREAD(); return value; }
    const Str &             GetDefaultValue() const { return defaultValue; }
    void                    Set(const char *text);
    const char *            GetString() const override { return Get().c_str(); }
    void                    SetString(const char *text) override { Set(text); }

private:
    bool                    Initialize() override;
    const char *            GetDefaultString() const override { return defaultValue.c_str(); }
    bool                    Matches(const char *text) const override { return Get() == text; }

    Str                     value;
    const Str               defaultValue;
};

#undef BE_CVAR_ASSERT_MAIN_THREAD

BE_NAMESPACE_END
