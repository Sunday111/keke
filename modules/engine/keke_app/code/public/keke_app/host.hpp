#pragma once
#include <keke_game/game.hpp>
#include <string_view>
namespace keke
{
int RunPlayer(int argc, char** argv, std::string_view slug, GameHost host);
class Editor;
int RunEditor(
    int argc,
    char** argv,
    std::string_view slug,
    std::string_view manifest,
    GameHost host,
    void (*configure)(Editor&) = nullptr);
}  // namespace keke
