#pragma once
#include <string_view>
namespace keke
{
int RunPlayer(int argc, char** argv, std::string_view slug);
class Editor;
int RunEditor(
    int argc,
    char** argv,
    std::string_view slug,
    std::string_view manifest,
    void (*configure)(Editor&) = nullptr);
}  // namespace keke
