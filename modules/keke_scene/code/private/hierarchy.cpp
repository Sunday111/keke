#include <algorithm>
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

V3 WorldPosition(const Scene& scene, const Object& object)
{
    V3 position{};
    Ancestors(scene, object, [&](const Object& ancestor) { position += ancestor.position; });
    return position;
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
    if (scene.objects.size() > 100000) throw std::invalid_argument("Too many scene objects");
    std::unordered_map<std::string_view, const Object*> by_id;
    by_id.reserve(scene.objects.size());
    for (const auto& object : scene.objects)
    {
        if (!ValidName(object.id) || !ValidName(object.name))
            throw std::invalid_argument("Each scene object needs an id and name");
        if (!by_id.emplace(object.id, &object).second) throw std::invalid_argument("Duplicate object id " + object.id);
        if (!Finite(object.position) || !std::isfinite(object.speed))
            throw std::invalid_argument("Non-finite position or speed on " + object.id);
        for (const auto& [name, value] : object.properties)
            if (!ValidName(name) || !std::isfinite(value))
                throw std::invalid_argument("Invalid property " + name + " on " + object.id);
    }

    struct Node
    {
        const Object* object;
        std::size_t depth;
        V3 position;
        bool visiting;
    };
    std::unordered_map<const Object*, Node> states;
    states.reserve(scene.objects.size());
    std::vector<Node*> stack;
    for (const auto& object : scene.objects)
    {
        const auto* current = &object;
        while (current)
        {
            auto& node = states[current];
            if (node.visiting) throw std::invalid_argument("Parent cycle at " + current->id);
            if (node.depth) break;
            node.object = current;
            node.visiting = true;
            stack.push_back(&node);
            if (stack.size() > max_depth) throw std::invalid_argument("Hierarchy too deep at " + object.id);
            if (current->parent.empty())
                current = nullptr;
            else
            {
                const auto found = by_id.find(current->parent);
                if (found == by_id.end())
                    throw std::invalid_argument("Missing parent " + current->parent + " of " + current->id);
                current = found->second;
            }
        }

        V3 position{};
        std::size_t depth = 0;
        if (current)
        {
            position = states.at(current).position;
            depth = states.at(current).depth;
        }
        while (!stack.empty())
        {
            auto& node = *stack.back();
            stack.pop_back();
            position += node.object->position;
            if (!Finite(position)) throw std::invalid_argument("World position overflow at " + node.object->id);
            if (++depth > max_depth) throw std::invalid_argument("Hierarchy too deep at " + node.object->id);
            node.position = position;
            node.depth = depth;
            node.visiting = false;
        }
    }
}

void Reparent(Scene& scene, std::string_view object_id, std::string_view new_parent, bool keep_world)
{
    auto candidate = scene;
    const auto it = std::ranges::find(candidate.objects, object_id, &Object::id);
    if (it == candidate.objects.end()) throw std::invalid_argument("Unknown object " + std::string(object_id));
    if (keep_world)
    {
        const auto target = new_parent.empty() ? V3{} : WorldPosition(scene, Find(scene, new_parent));
        it->position = WorldPosition(scene, *it) - target;
    }
    it->parent = new_parent;
    Validate(candidate);
    scene = std::move(candidate);
}
}  // namespace keke
