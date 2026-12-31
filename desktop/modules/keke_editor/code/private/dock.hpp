#pragma once

#include <filesystem>
#include <kiki/ui.hpp>
#include <optional>

namespace keke
{
enum class Dock
{
    Left,
    Right,
    Bottom,
    Floating
};

class Workspace
{
public:
    void Register(std::string title, Dock side);
    void Restore(std::filesystem::path file);
    void Reset();
    bool OverFloating(kiki::Vec2f point) const;
    kiki::Rect Draw(kiki::Context&, kiki::Rect area, const std::function<void(std::string_view)>& draw);

private:
    struct Panel
    {
        std::string name;
        Dock side, home;
        kiki::Rect floating;
    };
    struct Drag
    {
        size_t index;
        kiki::Vec2f start;
    };
    static constexpr std::array<float, 3> defaults{.2f, .24f, .24f};
    std::array<float, 3> fractions = defaults;
    std::array<size_t, 3> selected{};
    std::optional<Drag> drag;
    std::vector<Panel> panels;
    std::filesystem::path settings;
    bool changed = false;

    void Save();
};
}  // namespace keke
