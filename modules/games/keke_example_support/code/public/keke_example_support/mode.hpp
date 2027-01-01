#pragma once
#include <keke_example_support/settings.hpp>

namespace arcade
{
enum class Mode
{
    Solo,
    Pair,
    Computer
};

inline Mode InitialMode(const Settings& settings)
{
    if (settings.Get<int>("players", 1, 2) == 1) return Mode::Solo;
    return settings.Get<bool>("computer", false, true) ? Mode::Computer : Mode::Pair;
}

inline Mode Next(Mode mode)
{
    if (mode == Mode::Solo) return Mode::Pair;
    if (mode == Mode::Pair) return Mode::Computer;
    return Mode::Solo;
}
}  // namespace arcade
