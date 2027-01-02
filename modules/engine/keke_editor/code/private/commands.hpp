#pragma once
#include <keke_editor/editor.hpp>
#include <map>
#include <span>

namespace keke
{
class Commands
{
public:
    void Register(EditorCommand command);
    void Begin(const CommandContext& context, kiki::Context* focused, bool blocked);
    void Menu(const CommandContext& context);
    void Button(kiki::Context& ui, const CommandContext& context, std::string_view id, std::string_view label = {});
    Action action{};
    bool prompt{};
    bool Captured() const { return prompt || shortcut_; }

private:
    std::map<std::string, EditorCommand, std::less<>> entries_;
    bool shortcut_{}, dispatched_{}, open_{}, blocked_{};
    unsigned target_{};
    uint64_t previous_focus_{};
    bool restore_focus_{};
    bool detached_{};
    std::string query_;
    size_t selected_{};
    void Open(const CommandContext& context, kiki::Context& ui);
    void Prompt(const CommandContext& context, kiki::Context& ui, std::span<const kiki::KeyboardEvent> events);
    std::string Reason(const EditorCommand& command, const CommandContext& context) const;
    void Run(const EditorCommand& command, const CommandContext& context);
};
}  // namespace keke
