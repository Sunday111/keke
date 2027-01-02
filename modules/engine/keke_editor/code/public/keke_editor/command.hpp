#pragma once
#include <functional>
#include <kiki/input.hpp>
#include <string>

namespace kiki
{
class Context;
}
namespace keke
{
class Editor;
enum class CommandScope : std::uint8_t
{
    Main,
    AnyWindow,
    View
};
struct CommandContext
{
    Editor& editor;
    kiki::Context& main;
    bool playing{}, paused{};
    unsigned view{};
    bool detached{};
};

struct Shortcut
{
    kiki::Key key = kiki::Key::Count;
    bool ctrl{};
};

struct EditorCommand
{
    std::string id, name;
    CommandScope scope = CommandScope::Main;
    Shortcut shortcut{};
    std::function<std::string(const CommandContext&)> unavailable{};
    std::function<void(const CommandContext&)> execute;
};
}  // namespace keke
