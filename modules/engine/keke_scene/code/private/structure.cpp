#include <algorithm>
#include <keke_scene/scene.hpp>
#include <nlohmann/json.hpp>
#include <unordered_map>
#include <unordered_set>

namespace keke
{
using Json = nlohmann::json;

void DeleteSubtree(Scene& scene, std::string_view id)
{
    if (std::ranges::find(scene.objects, id, &Object::id) == scene.objects.end())
    {
        throw std::invalid_argument("Missing object " + std::string(id));
    }
    auto doc = SceneDocument(scene);
    std::unordered_multimap<std::string_view, const Object*> children;
    for (const auto& object : scene.objects) children.emplace(object.parent, &object);
    std::vector<std::string_view> queue{id};
    std::unordered_set<std::string_view> deleted;
    std::unordered_map<std::string_view, std::vector<std::string>> removals;
    for (std::size_t i = 0; i < queue.size(); ++i)
    {
        auto current = queue[i];
        deleted.insert(current);
        if (IsPrefabObject(scene, current))
        {
            const auto slash = current.find('/');
            removals[current.substr(0, slash)].emplace_back(current.substr(slash + 1));
        }
        const auto [begin, end] = children.equal_range(current);
        for (auto it = begin; it != end; ++it) queue.push_back(it->second->id);
    }
    auto& locals = doc.at("objects").get_ref<Json::array_t&>();
    std::erase_if(
        locals,
        [&](const Json& item) { return deleted.contains(item.at("id").get_ref<const std::string&>()); });
    if (doc.contains("instances"))
    {
        std::unordered_set<std::string_view> surviving;
        for (const auto& object : scene.objects)
        {
            if (!deleted.contains(object.id) && IsPrefabObject(scene, object.id))
            {
                surviving.insert(std::string_view(object.id).substr(0, object.id.find('/')));
            }
        }
        auto& instances = doc.at("instances").get_ref<Json::array_t&>();
        std::erase_if(
            instances,
            [&](const Json& item) { return !surviving.contains(item.at("id").get_ref<const std::string&>()); });
        for (auto& instance : instances)
        {
            auto it = removals.find(instance.at("id").get_ref<const std::string&>());
            if (it == removals.end()) continue;
            auto& removed = it->second;
            if (instance.contains("overrides"))
            {
                auto& overrides = instance.at("overrides");
                for (const auto& address : removed) overrides.erase(address);
                if (overrides.empty()) instance.erase("overrides");
            }
            if (instance.contains("removed"))
            {
                for (const auto& address : instance.at("removed")) removed.push_back(address.get<std::string>());
            }
            std::ranges::sort(removed);
            instance["removed"] = removed;
        }
    }
    scene = SceneFromJson(doc, scene.context);
}

void RestorePrefabObject(Scene& scene, std::string_view id)
{
    auto doc = SceneDocument(scene);
    const auto slash = id.find('/');
    if (slash != id.npos && doc.contains("instances"))
    {
        for (auto& instance : doc.at("instances"))
        {
            if (instance.at("id") != id.substr(0, slash) || !instance.contains("removed")) continue;
            auto& removed = instance.at("removed").get_ref<Json::array_t&>();
            if (!std::erase(removed, Json(id.substr(slash + 1)))) break;
            if (removed.empty()) instance.erase("removed");
            scene = SceneFromJson(doc, scene.context);
            return;
        }
    }
    throw std::invalid_argument("Missing removed object " + std::string(id));
}
}  // namespace keke
