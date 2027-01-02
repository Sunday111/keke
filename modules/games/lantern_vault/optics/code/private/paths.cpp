#include <keke_lantern_vault_optics/optics.hpp>
#include <keke_lantern_vault_optics/paths.hpp>
#include <stdexcept>

namespace keke::vault
{
const Object& RequireRoot(const Scene& scene, std::string_view id)
{
    for (const auto& item : scene.objects)
    {
        if (item.id != id) continue;
        if (!item.parent.empty()) throw std::invalid_argument("Lantern Vault requires a root object for " + item.id);
        if (!item.enabled) throw std::invalid_argument("Lantern Vault requires " + item.id + " to be enabled");
        return item;
    }
    throw std::invalid_argument("Lantern Vault is missing " + std::string(id));
}

V2 XY(V3 p)
{
    return {p.x(), p.y()};
}

unsigned Orientation(const Object& mirror)
{
    return static_cast<unsigned>(std::clamp(mirror.properties.at("orientation"), 0.f, 3.f));
}

std::vector<Circuit> Circuits(const Scene& scene, const Object& room, unsigned index)
{
    std::vector<Circuit> result;
    const V2 p = XY(room.position);
    for (const auto& lamp : scene.objects)
    {
        if (lamp.parent != room.id || !lamp.properties.contains("lamp")) continue;
        for (const auto& lens : scene.objects)
        {
            if (lens.parent != lamp.id || !lens.properties.contains("azure")) continue;
            const auto source = XY(room.LocalFrame().Compose(lamp.LocalFrame()).Compose(lens.LocalFrame()).position);
            const bool azure = lens.properties.at("azure") > .5f;
            const auto target = index == 2 ? V2{9, 4.7f} : V2{11.7f, azure ? 1.4f : -1.4f};
            result.push_back(
                {.source = source,
                 .direction = {0, source.y() > p.y() ? -1.f : 1.f},
                 .receiver = p + target,
                 .azure = azure,
                 .enabled = lamp.enabled && lens.enabled});
        }
    }
    if (result.empty() || result.size() > 2) throw std::invalid_argument("Expected one or two lamps in " + room.name);
    return result;
}

}  // namespace keke::vault
namespace lantern_vault
{
std::vector<Trace> TraceLights(const keke::Scene& scene)
{
    using keke::vault::Circuits;
    using keke::vault::depth;
    using keke::vault::Mirror;
    using keke::vault::Orientation;
    using keke::vault::RequireRoot;
    using keke::vault::Vec2f;
    using keke::vault::XY;
    std::vector<Trace> result;
    for (unsigned index = 0; index < 3; ++index)
    {
        const auto& room = RequireRoot(scene, "room" + std::to_string(index));
        const auto p = XY(room.position);
        std::vector<Mirror> mirrors;
        std::vector<std::string> ids;
        for (const auto& item : scene.objects)
        {
            if (item.parent != room.id || !item.enabled || !item.properties.contains("orientation")) continue;
            ids.push_back(item.id);
            mirrors.push_back({.centre = XY(item.position) + p, .orientation = Orientation(item)});
        }
        for (const auto& circuit : Circuits(scene, room, index))
        {
            if (!circuit.enabled) continue;
            const auto path = keke::vault::Trace(circuit, mirrors, p + Vec2f{0, -5}, p + Vec2f{depth, 5}, index == 1);
            auto& row = result.emplace_back();
            row.chamber = room.name;
            row.colour = circuit.azure ? "Azure" : "Amber";
            row.state = path.powered ? "Linked" : path.exhausted ? "Loop" : "Lost";
            for (std::size_t j = 0; j < path.count; ++j)
            {
                auto target = (j == 0 || j + 1 == path.count) ? std::string{} : ids[path.mirror_indices[j]];
                row.points.push_back({.target = std::move(target), .position = path.points[j]});
            }
        }
    }
    return result;
}
}  // namespace lantern_vault
