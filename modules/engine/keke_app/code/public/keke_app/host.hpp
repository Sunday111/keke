#pragma once
#include <keke_game/game.hpp>
#include <string_view>
namespace keke
{
int RunPlayer(int argc, char** argv, std::string_view slug, GameHost host);
}  // namespace keke
