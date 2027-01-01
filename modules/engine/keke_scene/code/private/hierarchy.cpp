#include <algorithm>
#include <array>
#include <cmath>
#include <keke_scene/scene.hpp>
#include <unordered_map>

#include "scene_file.hpp"

namespace keke
{
namespace
{
constexpr std::size_t max_depth = 256;

const Object& Find(const Scene& scene, std::string_view id)
{
    const auto it = std::ranges::find(scene.objects, id, &Object::id);
    if (it == scene.objects.end()) throw std::invalid_argument("Unknown object " + std::string(id));
    return *it;
}

template <typename Visitor>
void Ancestors(const Scene& scene, const Object& object, Visitor visit)
{
    const Object* current = &object;
    for (std::size_t depth = 0; depth < max_depth; ++depth)
    {
        visit(*current);
        if (current->parent.empty()) return;
        current = &Find(scene, current->parent);
    }
    throw std::invalid_argument("Hierarchy is cyclic or too deep at " + object.id);
}

bool Finite(V3 value)
{
    return std::isfinite(value.x()) && std::isfinite(value.y()) && std::isfinite(value.z());
}

bool ValidName(std::string_view value)
{
    return !value.empty() && value.find('\0') == std::string_view::npos;
}
}  // namespace

TransformFrame WorldFrame(const Scene& scene, const Object& object)
{
    std::array<const Object*, max_depth> chain{};
    std::size_t count = 0;
    Ancestors(scene, object, [&](const Object& ancestor) { chain[count++] = &ancestor; });
    TransformFrame result;
    while (count) result = result.Compose(chain[--count]->LocalFrame());
    return result;
}

V3 WorldPosition(const Scene& scene, const Object& object)
{
    return WorldFrame(scene, object).position;
}

bool Active(const Scene& scene, const Object& object)
{
    bool enabled = true;
    Ancestors(scene, object, [&](const Object& ancestor) { enabled = enabled && ancestor.enabled; });
    return enabled;
}

void Validate(const Scene& scene)
{
    if (!ValidName(scene.name)) throw std::invalid_argument("A scene needs a name");
    scene_file::ValidateLinks(scene);
    for (const auto& object : scene.objects)
    {
        if (!ValidName(object.name)) throw std::invalid_argument("Each scene object needs an id and name");
        if (!std::isfinite(object.speed)) throw std::invalid_argument("Non-finite speed on " + object.id);
        for (const auto& [name, value] : object.properties)
        {
            if (!ValidName(name) || !std::isfinite(value))
            {
                throw std::invalid_argument("Invalid property " + name + " on " + object.id);
            }
        }
    }
    (void)ResolveHierarchy(scene);
}

std::vector<ResolvedObject> ResolveHierarchy(const Scene& scene)
{
    if (scene.objects.size() > 100000) throw std::invalid_argument("Too many scene objects");
    std::unordered_map<std::string_view, std::size_t> by_id;
    by_id.reserve(scene.objects.size());
    for (std::size_t index = 0; index < scene.objects.size(); ++index)
    {
        const auto& object = scene.objects[index];
        if (!ValidName(object.id)) throw std::invalid_argument("Each scene object needs an id and name");
        if (!by_id.emplace(object.id, index).second) throw std::invalid_argument("Duplicate object id " + object.id);
    }

    std::vector<ResolvedObject> result(scene.objects.size());
    std::vector<std::size_t> depths(scene.objects.size());
    std::vector<std::size_t> stack;
    constexpr auto visiting = max_depth + 1;
    for (std::size_t index = 0; index < scene.objects.size(); ++index)
    {
        if (depths[index]) continue;
        auto current = index;
        ResolvedObject parent{.frame = {}, .active = true};
        std::size_t depth = 0;
        while (true)
        {
            const auto& item = scene.objects[current];
            if (depths[current] == visiting) throw std::invalid_argument("Parent cycle at " + item.id);
            if (depths[current])
            {
                parent = result[current];
                depth = depths[current];
                break;
            }
            depths[current] = visiting;
            stack.push_back(current);
            if (stack.size() > max_depth) throw std::invalid_argument("Hierarchy too deep at " + item.id);
            if (item.parent.empty()) break;
            const auto found = by_id.find(item.parent);
            if (found == by_id.end()) throw std::invalid_argument("Missing parent " + item.parent + " of " + item.id);
            current = found->second;
        }
        while (!stack.empty())
        {
            const auto child = stack.back();
            stack.pop_back();
            const auto& item = scene.objects[child];
            if (++depth > max_depth) throw std::invalid_argument("Hierarchy too deep at " + item.id);
            auto frame = parent.frame.Compose(item.LocalFrame());
            if (!Finite(frame.position) || !Finite(frame.x) || !Finite(frame.y) || !Finite(frame.z))
            {
                throw std::invalid_argument("World transform overflow at " + item.id);
            }
            if (item.visual && item.visual->kind == VisualKind::Sprite &&
                (std::abs(frame.x.z()) > 1.e-5f || std::abs(frame.y.z()) > 1.e-5f))
            {
                throw std::invalid_argument("Sprite requires a planar transform at " + item.id);
            }
            result[child] = {.frame = frame, .active = parent.active && item.enabled};
            parent = result[child];
            depths[child] = depth;
        }
    }
    return result;
}

void Reparent(Scene& scene, std::string_view object_id, std::string_view new_parent, bool keep_world)
{
    auto candidate = scene;
    const auto it = std::ranges::find(candidate.objects, object_id, &Object::id);
    if (it == candidate.objects.end()) throw std::invalid_argument("Unknown object " + std::string(object_id));
    if (keep_world && new_parent != it->parent)
    {
        const auto target = new_parent.empty() ? TransformFrame{} : WorldFrame(scene, Find(scene, new_parent));
        const auto local = RelativePose(target, WorldFrame(scene, *it));
        it->position = local.basis.position;
        it->rotation = local.Rotation();
        it->scale = local.scale;
    }
    it->parent = new_parent;
    Validate(candidate);
    scene = std::move(candidate);
}
}  // namespace keke
