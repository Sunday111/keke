#pragma once

#include <keke_scene/scene.hpp>

namespace keke
{
[[nodiscard]] inline V2 SpritePosition(V3 position)
{
    return {640.f + 80.f * position.x(), 360.f - 80.f * position.y()};
}

inline void AppendVisuals(Frame& frame, const Scene& scene, const std::filesystem::path& scene_root = {})
{
    frame.scene_root = scene_root;
    for (const Object& object : scene.objects)
    {
        if (!object.visual || !Active(scene, object)) continue;
        const auto& visual = *object.visual;
        const V3 position = WorldPosition(scene, object);
        if (visual.kind == VisualKind::Sprite)
        {
            const V2 size = 80.f * V2{visual.scale.x(), visual.scale.y()};
            frame.sprites.push_back(
                {SpritePosition(position), size, visual.tint, -visual.rotation, visual.asset, AssetRoot::Scene});
        }
        else
        {
            frame.boxes.push_back(
                {position, visual.scale, visual.tint, visual.rotation, {}, visual.asset, AssetRoot::Scene});
        }
    }
}
}  // namespace keke
