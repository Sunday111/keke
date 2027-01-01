#pragma once
#include <functional>
#include <keke_game/game.hpp>
#include <string_view>
namespace keke
{
using GameFactory = std::function<decltype(CreateGame)>;
int RunPlayer(int argc, char** argv, std::string_view slug, GameFactory factory = CreateGame);
class Editor;
int RunEditor(
    int argc,
    char** argv,
    std::string_view slug,
    std::string_view manifest,
    void (*configure)(Editor&) = nullptr,
    GameFactory factory = CreateGame);
}  // namespace keke
