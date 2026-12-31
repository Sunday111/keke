#pragma once

#include <algorithm>
#include <keke_scene/scene.hpp>
#include <span>

namespace keke
{
[[nodiscard]] inline V2 SpritePosition(V3 position)
{
    return {640.f + 80.f * position.x(), 360.f - 80.f * position.y()};
}

inline Sprite SceneSprite(const TransformFrame& frame, const Visual& visual)
{
    return {
        SpritePosition(frame.position),
        80.f * V2{visual.scale.x(), visual.scale.y()},
        visual.tint,
        -visual.rotation,
        visual.asset,
        AssetRoot::Scene,
        {frame.x.x(), -frame.x.y()},
        {-frame.y.x(), frame.y.y()}};
}

inline Box SceneMesh(const TransformFrame& frame, const Visual& visual)
{
    return {
        frame.position,
        visual.scale,
        visual.tint,
        visual.rotation,
        {},
        visual.asset,
        AssetRoot::Scene,
        frame.Axes()};
}

struct VisualOwners
{
    std::vector<std::string> sprites, meshes;
};

inline void AppendResolvedVisuals(
    Frame& frame,
    const Scene& scene,
    std::span<const ResolvedObject> resolved,
    const std::filesystem::path& scene_root = {},
    VisualOwners* owners = nullptr)
{
    frame.scene_root = scene_root;
    if (resolved.size() != scene.objects.size()) throw std::invalid_argument("Stale visual hierarchy");
    for (std::size_t i = 0; i < scene.objects.size(); ++i)
    {
        const auto& visual = scene.objects[i].visual;
        if (!visual || !resolved[i].active) continue;
        if (owners)
            (visual->kind == VisualKind::Sprite ? owners->sprites : owners->meshes).push_back(scene.objects[i].id);
        if (visual->kind == VisualKind::Sprite)
            frame.sprites.push_back(SceneSprite(resolved[i].frame, *visual));
        else
            frame.boxes.push_back(SceneMesh(resolved[i].frame, *visual));
    }
}
inline void AppendVisuals(
    Frame& frame,
    const Scene& scene,
    const std::filesystem::path& scene_root = {},
    VisualOwners* owners = nullptr)
{
    if (std::ranges::none_of(scene.objects, [](const Object& object) { return object.visual.has_value(); }))
    {
        frame.scene_root = scene_root;
        return;
    }
    AppendResolvedVisuals(frame, scene, ResolveHierarchy(scene), scene_root, owners);
}
}  // namespace keke
