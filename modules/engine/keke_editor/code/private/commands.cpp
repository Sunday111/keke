#include "commands.hpp"

#include <algorithm>
#include <format>
#include <magic_enum/magic_enum.hpp>

#include "viewport.hpp"

namespace keke
{
namespace
{
using KeyCode = kiki::Key;
constexpr auto title = "Commands";

Viewport* Target(const CommandContext& context)
{
    auto* view = context.editor.Views().Target(context.view);
    return view && !view->close && !view->move_host && (view->window != nullptr) == context.detached ? view : nullptr;
}

std::string ShortcutLabel(Shortcut shortcut)
{
    const auto key = shortcut.key;
    if ((key < KeyCode::A || key > KeyCode::Z) && (key < KeyCode::F1 || key > KeyCode::F12)) return {};
    return std::format("{}{}", shortcut.ctrl ? "Ctrl+" : "", magic_enum::enum_name(key));
}
}  // namespace
void Commands::Register(EditorCommand command)
{
    if (command.id.empty() ||
        command.id.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789-._") != std::string::npos ||
        command.name.empty() || !command.execute)
    {
        throw std::invalid_argument("Invalid editor command");
    }
    if (command.shortcut.key != KeyCode::Count && ShortcutLabel(command.shortcut).empty())
    {
        throw std::invalid_argument("Expected a letter or function key");
    }
    if (command.shortcut.key != KeyCode::Count && std::ranges::any_of(
                                                      entries_,
                                                      [&](const auto& item)
                                                      {
                                                          const auto binding = item.second.shortcut;
                                                          return binding.key == command.shortcut.key &&
                                                                 binding.ctrl == command.shortcut.ctrl;
                                                      }))
    {
        throw std::invalid_argument("Duplicate editor shortcut");
    }
    if (!entries_.try_emplace(command.id, std::move(command)).second)
    {
        throw std::invalid_argument("Duplicate editor command");
    }
}
std::string Commands::Reason(const EditorCommand& command, const CommandContext& context) const
{
    if (command.scope == CommandScope::Main && context.detached) return "Use the main window";
    if (command.scope == CommandScope::View && !Target(context)) return "Select a viewport";
    if (!command.unavailable) return {};
    try
    {
        return command.unavailable(context);
    }
    catch (...)
    {
        return "Command availability check failed";
    }
}
void Commands::Run(const EditorCommand& command, const CommandContext& context)
{
    if (dispatched_ || !Reason(command, context).empty()) return;
    dispatched_ = true;
    command.execute(context);
}
void Commands::Button(kiki::Context& ui, const CommandContext& context, std::string_view id, std::string_view label)
{
    auto it = entries_.find(id);
    if (it == entries_.end()) throw std::logic_error("Unknown editor command");
    const auto& command = it->second;

    ui.BeginDisabled(!Reason(command, context).empty());
    if (ui.Button(label.empty() ? command.name : label)) Run(command, context);
    ui.EndDisabled();
}
void Commands::Open(const CommandContext& context, kiki::Context& ui)
{
    // BeginFrame already moved focus on Tab. Never send the command text to that new control.
    previous_focus_ = ui.KeyPressed(KeyCode::Tab) ? 0 : ui.FocusedId();
    target_ = context.view;
    detached_ = context.detached;
    query_.clear();
    selected_ = 0;
    prompt = open_ = true;
    ui.OpenModal(title);
}
void Commands::Menu(const CommandContext& context)
{
    auto& ui = context.main;
    ui.BeginDisabled(blocked_ || open_);
    if (ui.Button(": Commands") && !dispatched_) Open(context, ui);
    ui.EndDisabled();
}
void Commands::Begin(const CommandContext& context, kiki::Context* focused, bool blocked)
{
    action = Action::None;
    prompt = shortcut_ = dispatched_ = false;
    blocked_ = blocked;
    // A restored widget must not receive the prompt's Enter, arrow keys or text.
    if (std::exchange(restore_focus_, false) && focused && !blocked && !context.main.HasModal() &&
        !focused->HasModal() && !focused->FocusedId() && !focused->IsActive() && !focused->KeyPressed(KeyCode::Tab) &&
        !focused->MouseClicked(kiki::ButtonId::Left) && context.detached == detached_ &&
        (!detached_ || context.view == target_))
    {
        focused->Focus(previous_focus_);
    }
    if (open_)
    {
        auto saved = context;
        saved.view = target_;
        saved.detached = detached_;
        auto* view = Target(saved);
        auto* owner = context.editor.Views().Target(target_);
        auto* host = detached_ ? (owner && owner->window ? &owner->Ui(context.main) : nullptr) : &context.main;
        prompt = true;
        if (!host || focused != host || (detached_ && context.main.HasModal()) || blocked || (target_ && !view))
        {
            if (host && detached_)
            {
                host->CloseModal();
            }
            else if (host && host->BeginModal(title))
            {
                host->CloseModal();
                host->EndModal();
            }
            open_ = false;
            return;
        }
        Prompt(saved, *host, host->KeyboardEvents());
        return;
    }
    if (!focused || blocked || context.main.HasModal() || focused->HasModal() || focused->WantsText() ||
        focused->IsActive())
    {
        return;
    }
    for (auto button : {kiki::ButtonId::Left, kiki::ButtonId::Right, kiki::ButtonId::Middle})
    {
        if (focused->MouseDown(button) || focused->MouseClicked(button)) return;
    }
    auto events = focused->KeyboardEvents();
    for (size_t i = 0; i < events.size(); ++i)
    {
        const auto& event = events[i];
        if (event.key == KeyCode::Tab) return;  // The destination field owns the rest of the frame.
        if (event.key == KeyCode::Count)
        {
            const auto text = focused->Characters().substr(event.offset, event.length);
            if (auto colon = text.find(':'); colon != text.npos)
            {
                Open(context, *focused);
                query_ = text.substr(colon + 1);
                Prompt(context, *focused, events.subspan(i + 1));
                return;
            }
            continue;
        }
        if (event.shift || event.alt || event.super) continue;
        for (const auto& [_, command] : entries_)
        {
            if (command.shortcut.key == event.key && command.shortcut.ctrl == event.ctrl &&
                Reason(command, context).empty())
            {
                shortcut_ = true;
                focused->Focus(0);
                Run(command, context);
                return;
            }
        }
    }
}
void Commands::Prompt(const CommandContext& context, kiki::Context& ui, std::span<const kiki::KeyboardEvent> events)
{
    if (!ui.BeginModal(title))
    {
        open_ = false;
        restore_focus_ = !ui.HasModal();
        return;
    }
    ui.Focus(0);
    std::vector<const EditorCommand*> matches;
    auto filter = [&]
    {
        matches.clear();
        for (const auto& [id, command] : entries_)
        {
            if (id.starts_with(query_)) matches.push_back(&command);
        }
        if (selected_ >= matches.size()) selected_ = 0;
    };
    filter();
    bool enter{}, keypad{};
    for (const auto& event : events)
    {
        if (event.key == KeyCode::Enter || event.key == KeyCode::KeypadEnter)
        {
            enter = event.key == KeyCode::Enter;
            keypad = !enter;
            break;
        }
        if (event.key == KeyCode::Count || event.key == KeyCode::Backspace)
        {
            if (event.key == KeyCode::Count)
            {
                query_ += ui.Characters().substr(event.offset, event.length);
            }
            else if (!query_.empty())
            {
                auto pos = query_.size() - 1;
                while (pos && (static_cast<unsigned char>(query_[pos]) & 0xc0) == 0x80) --pos;
                query_.resize(pos);
            }
            selected_ = 0;
            filter();
        }
        if (matches.empty()) continue;
        if (event.key == KeyCode::DownArrow) selected_ = (selected_ + 1) % matches.size();
        if (event.key == KeyCode::UpArrow) selected_ = (selected_ + matches.size() - 1) % matches.size();
        if (event.key == KeyCode::Tab)
        {
            query_ = matches[selected_]->id;
            selected_ = 0;
            filter();
        }
    }
    const auto input = ui.Reserve(ui.LineHeight());
    ui.Label(input, ":" + query_ + "_", ui.Get(kiki::style::Heading));
    // Consume Enter here so it cannot also press Cancel in a confirmation opened by the command.
    // The input and the selected result may both be scrolled out of a short window.
    if (enter)
    {
        const auto id = ui.Id("##submit");
        ui.Focus(id);
        ui.Interact(id, {.position = ui.WindowPosition(), .size = ui.WindowSize()});
    }
    const bool submit = enter || keypad;
    if (matches.empty()) ui.Text("No matching command");
    const EditorCommand* chosen{};
    constexpr size_t rows = 5;
    std::string selected_reason;
    for (size_t i = (selected_ / rows) * rows; i < matches.size() && i < (selected_ / rows + 1) * rows; ++i)
    {
        const auto& command = *matches[i];
        const auto reason = Reason(command, context);
        const auto label = std::format(":{}  {}  {}", command.id, command.name, ShortcutLabel(command.shortcut));
        // Keep unavailable rows selectable so mouse users can inspect their reason.
        kiki::Style style;
        if (!reason.empty()) style.Set(kiki::style::Text, ui.Get(kiki::style::Quote));
        auto scope = ui.WithStyle(style);
        if (ui.Selectable(label, i == selected_))
        {
            if (reason.empty())
            {
                chosen = &command;
            }
            else
            {
                selected_ = i;
            }
        }
        if (i == selected_)
        {
            if (!reason.empty())
            {
                selected_reason = reason;
            }
            else if (submit)
            {
                chosen = &command;
            }
        }
    }
    if (!selected_reason.empty()) ui.Text(selected_reason, ui.Get(kiki::style::Invalid));
    if (matches.size() > rows)
    {
        const auto pages = (matches.size() + rows - 1) / rows;
        const auto page = selected_ / rows;
        if (ui.Button("Previous")) selected_ = ((page + pages - 1) % pages) * rows;
        ui.SameLine();
        ui.Text(std::format("{} / {}", page + 1, pages));
        ui.SameLine();
        if (ui.Button("Next")) selected_ = ((page + 1) % pages) * rows;
        ui.SameLine();
    }
    if (chosen || ui.Button("Cancel"))
    {
        ui.CloseModal();
        restore_focus_ = true;
        open_ = false;
    }
    ui.EndModal();
    if (chosen)
    {
        Run(*chosen, context);
        if (action == Action::Play || action == Action::Pause || action == Action::Stop || ui.HasModal())
        {
            restore_focus_ = false;
        }
    }
}
}  // namespace keke
