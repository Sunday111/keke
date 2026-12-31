#pragma once
#include <string_view>
namespace keke
{
int RunPlayer(int argc, char** argv, std::string_view slug);
class Editor;
int RunEditor(int argc, char** argv, std::string_view slug, void (*configure)(Editor&) = nullptr);
}  // namespace keke
