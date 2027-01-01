#pragma once

#include <edt/guid.hpp>
#include <refl/get_static_type_info.hpp>

namespace keke
{
using TypeId = edt::GUID;

template <class T>
consteval TypeId TypeIdOf()
{
    constexpr auto id = refl::GetStaticTypeGUID<T>();
    static_assert(id != TypeId{}, "A reflected type requires a nonzero GUID");
    return id;
}
}  // namespace keke
