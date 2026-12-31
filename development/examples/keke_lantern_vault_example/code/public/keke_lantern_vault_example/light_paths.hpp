#pragma once

#include <format>
#include <keke_editor/editor.hpp>
#include <keke_lantern_vault_example/paths.hpp>
#include <kiki/ui.hpp>

namespace lantern_vault
{
inline void RegisterPanels(keke::Editor& editor)
{
    editor.RegisterPanel(
        "Light paths",
        [&editor](kiki::Context& ui, const keke::Scene& scene, std::string_view selected)
        {
            ui.Text("Authored mirror orientations");
            try
            {
                unsigned row = 0;
                for (const auto& trace : TraceLights(scene))
                {
                    ui.Text(std::format("{}   {}   {}", trace.chamber, trace.colour, trace.state));
                    for (std::size_t i = 0; i < trace.points.size(); ++i)
                    {
                        const auto& [id, point] = trace.points[i];
                        const auto label = std::format("{}  ({:.1f}, {:.1f})", i, point.x(), point.y());
                        if (id.empty())
                            ui.Text(label);
                        else if (ui.Button(std::format("{}{}##hit{}", id == selected ? "> " : "", label, ++row)))
                            editor.Select(id);
                    }
                }
            }
            catch (const std::invalid_argument& error)
            {
                ui.Text(error.what());
            }
        });
}
}  // namespace lantern_vault
