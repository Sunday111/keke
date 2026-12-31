#include "dock.hpp"

#include <fstream>
#include <iomanip>
#include <ranges>

namespace keke
{
using kiki::Context;
using kiki::Rect;
using kiki::Vec2f;
namespace
{
constexpr std::array docks{Dock::Left, Dock::Right, Dock::Bottom};
constexpr std::array names{"Left", "Right", "Bottom", "Float"};

size_t Index(Dock side)
{
    return static_cast<size_t>(side);
}

bool Contains(Rect r, Vec2f point)
{
    auto offset = point - r.position;
    return offset.x() >= 0 && offset.y() >= 0 && offset.x() < r.size.x() && offset.y() < r.size.y();
}

void Divider(Context& ui, Dock side, Rect bar, float& ratio, Rect area, bool& changed)
{
    kiki::Style style;
    style.Set(kiki::style::WindowPadding, 0.f);
    auto local = ui.WithStyle(style);
    ui.BeginWindow(
        names[Index(side)],
        {.position = bar.position, .size = bar.size, .minimum = {}, .fixed = true, .title = false, .save = false});
    auto id = ui.Id("divider");
    ui.Interact(id, bar);
    if (ui.Held(id) || ui.Hovered()) ui.Fill(bar, ui.Get(kiki::style::Accent));
    if (ui.Held(id) || ui.Released(id))
    {
        auto axis = side == Dock::Bottom ? 1u : 0u;
        float fraction = (ui.MousePosition()[axis] - area.position[axis]) / std::max(area.size[axis], 1.f);
        ratio = std::clamp(side == Dock::Left ? fraction : 1 - fraction, .13f, .39f);
        changed = true;
    }
    ui.EndWindow();
}
}  // namespace

void Workspace::Register(std::string title, Dock side)
{
    if (title.empty() || title.contains('#') || std::ranges::find(panels, title, &Panel::name) != panels.end())
        throw std::invalid_argument("Provide a unique panel title without #");
    panels.push_back({std::move(title), side, side, {{40, 80}, {295, 320}}});
}

bool Workspace::OverFloating(Vec2f point) const
{
    return std::ranges::any_of(
        panels,
        [&](auto& p) { return p.side == Dock::Floating && Contains(p.floating, point); });
}

void Workspace::Reset()
{
    for (auto& p : panels) p.side = p.home;
    fractions = defaults;
    selected = {};
    drag.reset();
    changed = true;
}

void Workspace::Restore(std::filesystem::path file)
{
    settings = std::move(file);
    std::ifstream in(settings);
    std::string version;
    if (!(in >> version) || version != "layout1") return;
    auto ratios = defaults;
    for (auto& value : ratios)
        if (!(in >> value) || !std::isfinite(value) || value < .13f || value > .39f) return;
    auto saved = panels;
    std::array<size_t, 3> active{};
    std::string name, slot;
    bool current;
    Rect frame;
    while (in >> std::ws && !in.eof())
    {
        if (!(in >> std::quoted(name) >> slot >> current >> frame.position.x() >> frame.position.y() >>
              frame.size.x() >> frame.size.y()))
            return;
        auto side = std::ranges::find(names, slot);
        if (side == names.end()) return;
        for (size_t i = 0; i < 2; ++i)
            if (!std::isfinite(frame.position[i]) || !std::isfinite(frame.size[i]) || frame.size[i] <= 0) return;
        auto it = std::ranges::find(saved, name, &Panel::name);
        if (it == saved.end()) continue;
        it->floating = frame;
        size_t id = static_cast<size_t>(side - names.begin());
        it->side = id == docks.size() ? Dock::Floating : docks[id];
        if (current && id < docks.size()) active[id] = static_cast<size_t>(it - saved.begin());
    }
    panels = std::move(saved);
    selected = active;
    fractions = ratios;
}

void Workspace::Save()
{
    changed = false;
    if (settings.empty()) return;
    std::error_code ec;
    std::filesystem::create_directories(settings.parent_path(), ec);
    if (ec) return;
    std::ofstream out(settings);
    out << "layout1";
    for (auto ratio : fractions) out << ' ' << ratio;
    out << '\n';
    for (size_t i = 0; i < panels.size(); ++i)
    {
        auto& p = panels[i];
        auto side = Index(p.side);
        out << std::quoted(p.name) << ' ' << names[side] << ' ' << (side < selected.size() && selected[side] == i)
            << ' ' << p.floating.position.x() << ' ' << p.floating.position.y() << ' ' << p.floating.size.x() << ' '
            << p.floating.size.y() << '\n';
    }
}

Rect Workspace::Draw(Context& ui, Rect area, const std::function<void(std::string_view)>& draw)
{
    const float grip = std::max(3.f, ui.Pixels(kiki::style::ColumnGap));
    std::array<Rect, 3> regions{};
    auto view = area;
    for (auto side : {Dock::Bottom, Dock::Left, Dock::Right})
    {
        auto index = Index(side);
        auto first = std::ranges::find(panels, side, &Panel::side);
        if (first == panels.end()) continue;
        if (panels[selected[index]].side != side) selected[index] = static_cast<size_t>(first - panels.begin());
        auto axis = side == Dock::Bottom ? 1u : 0u;
        auto& pane = regions[index];
        pane = view;
        pane.size[axis] = std::floor(area.size[axis] * fractions[index]);
        view.size[axis] = std::max(1.f, view.size[axis] - pane.size[axis] - grip);
        Rect split = view;
        split.size[axis] = grip;
        if (side == Dock::Left)
        {
            split.position.x() += pane.size.x();
            view.position.x() += pane.size.x() + grip;
        }
        else
        {
            split.position[axis] += view.size[axis];
            pane.position[axis] += view.size[axis] + grip;
        }
        Divider(ui, side, split, fractions[index], area, changed);
    }
    auto tab = [&](size_t i, bool active)
    {
        auto& name = panels[i].name;
        auto id = ui.Id(name);
        kiki::Style style;
        if (active) style.Set(kiki::style::Field, ui.Get(kiki::style::Accent));
        auto local = ui.WithStyle(style);
        bool click = ui.Button(name);
        if (ui.Pressed(id)) drag = Drag{i, ui.MousePosition()};
        return click;
    };
    for (auto side : docks)
    {
        auto slot = Index(side);
        auto pane = regions[slot];
        if (pane.size.x() <= 0 || pane.size.y() <= 0) continue;
        ui.BeginWindow(
            std::string("##dock") + names[slot],
            {.position = pane.position,
             .size = pane.size,
             .minimum = {},
             .fixed = true,
             .title = false,
             .save = false});
        bool first = true;
        for (size_t i = 0; i < panels.size(); ++i)
        {
            if (panels[i].side != side) continue;
            if (!first) ui.SameLine();
            if (tab(i, selected[slot] == i))
            {
                selected[slot] = i;
                changed = true;
            }
            first = false;
        }
        ui.Separator();
        auto& name = panels[selected[slot]].name;
        ui.BeginChild(name, ui.Available());
        draw(name);
        ui.EndChild();
        ui.EndWindow();
    }
    for (size_t i = 0; i < panels.size(); ++i)
    {
        auto& p = panels[i];
        if (p.side != Dock::Floating) continue;
        bool open = true;
        if (ui.BeginWindow(
                "Floating###float_" + p.name,
                {.position = p.floating.position, .size = p.floating.size, .save = false},
                &open))
        {
            tab(i, true);
            ui.Separator();
            draw(p.name);
        }
        if (p.floating.position != ui.WindowPosition() || p.floating.size != ui.WindowSize())
        {
            changed = true;
            p.floating = {ui.WindowPosition(), ui.WindowSize()};
        }
        ui.EndWindow();
        if (!open)
        {
            p.side = p.home;
            changed = true;
        }
    }
    if (ui.KeyPressed(kiki::Key::Escape)) drag.reset();
    if (drag)
    {
        auto mouse = ui.MousePosition();
        auto delta = mouse - drag->start;
        if (std::abs(delta.x()) + std::abs(delta.y()) > 8 * ui.Scale())
        {
            Dock target = Dock::Floating;
            for (auto side : docks)
                if (Contains(regions[Index(side)], mouse)) target = side;
            if (Contains(view, mouse))
            {
                if (mouse.y() > view.position.y() + view.size.y() * .8f)
                    target = Dock::Bottom;
                else if (mouse.x() < view.position.x() + view.size.x() * .2f)
                    target = Dock::Left;
                else if (mouse.x() > view.position.x() + view.size.x() * .8f)
                    target = Dock::Right;
            }
            ui.Overlay(std::string("Dock   /   ") + names[Index(target)]);
            if (!ui.MouseDown(kiki::ButtonId::Left))
            {
                auto& panel = panels[drag->index];
                panel.side = target;
                if (target != Dock::Floating)
                    selected[Index(target)] = drag->index;
                else
                    panel.floating.position = mouse;
                changed = true;
            }
        }
        if (!ui.MouseDown(kiki::ButtonId::Left)) drag.reset();
    }
    if (changed && !ui.MouseDown(kiki::ButtonId::Left)) Save();
    return view;
}
}  // namespace keke
