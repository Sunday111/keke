#pragma once

#include <keke_game/game.hpp>
#include <string_view>

namespace keke
{
int RunCli(
    int argc,
    char** argv,
    std::string_view slug,
    const GameHost& host,
    const std::filesystem::path& source_scene = {});
}
