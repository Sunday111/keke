#include <keke_scene/schema.hpp>
#include <map>

#include "commands.hpp"

namespace keke::cli
{
namespace
{
void ApplyOperation(Scene& scene, const Json& op)
{
    const auto kind = op.at("op").get<std::string>();
    const auto id = op.at("object").get<std::string>();
    auto object = std::ranges::find(scene.objects, id, &Object::id);
    if (kind == "instantiate")
    {
        CheckKeys(op, {"op", "object", "prefab", "parent"});
        if (object != scene.objects.end()) throw std::invalid_argument("Object ID already in use " + id);
        auto document = SceneDocument(scene);
        document["instances"].push_back(
            {{"id", id}, {"prefab", op.at("prefab")}, {"parent", op.value("parent", std::string{})}});
        scene = SceneFromJson(document, scene.context);
        return;
    }
    if (kind == "create")
    {
        CheckKeys(op, {"op", "object", "name", "parent"});
        if (object != scene.objects.end() || id.contains('/'))
        {
            throw std::invalid_argument("Duplicate or reserved object ID " + id);
        }
        Object added;
        added.id = id;
        added.name = op.at("name").get<std::string>();
        added.parent = op.value("parent", std::string{});
        scene.objects.push_back(std::move(added));
        return;
    }
    if (kind == "restore")
    {
        CheckKeys(op, {"op", "object"});
        RestorePrefabObject(scene, id);
        return;
    }
    if (object == scene.objects.end()) throw std::invalid_argument("Unknown object " + id);
    if (kind == "revert" || kind == "apply_override" || kind == "unpack")
    {
        if (kind != "unpack" && op.contains("field"))
        {
            CheckKeys(op, {"op", "object", "field"});
            auto field = op.at("field").get<std::string>();
            if (kind == "revert")
            {
                RevertOverride(scene, id, field);
            }
            else
            {
                ApplyOverride(scene, id, field);
            }
            return;
        }
        CheckKeys(op, {"op", "object"});
        if (kind == "revert")
        {
            RevertOverrides(scene, id);
        }
        else if (kind == "apply_override")
        {
            ApplyOverrides(scene, id);
        }
        else
        {
            Unpack(scene, id);
        }
    }
    else if (kind == "delete")
    {
        CheckKeys(op, {"op", "object"});
        if (std::ranges::find(scene.objects, id, &Object::parent) != scene.objects.end())
        {
            throw std::invalid_argument("Move or delete children of " + id + " first");
        }
        DeleteSubtree(scene, id);
    }
    else if (kind == "reparent")
    {
        CheckKeys(op, {"op", "object", "parent", "keep_world"});
        Reparent(scene, id, op.at("parent").get<std::string>(), op.value("keep_world", true));
    }
    else if (kind == "add_component" || kind == "remove_component")
    {
        CheckKeys(op, {"op", "object", "type"});
        const auto type = op.at("type").get<std::string>();
        if (kind == "add_component")
        {
            AttachComponent(*object, type, scene.context);
        }
        else
        {
            DetachComponent(*object, type);
        }
    }
    else if (kind == "set_field")
    {
        CheckKeys(op, {"op", "object", "field", "value"});
        const auto field = op.at("field").get<std::string>();
        try
        {
            SetObjectField(*object, field, op.at("value"), scene.context);
        }
        catch (const std::exception& error)
        {
            throw std::invalid_argument(id + "." + field + " - " + error.what());
        }
    }
    else
    {
        throw std::invalid_argument("Unknown edit operation " + kind);
    }
}
}  // namespace

Json Edit(Scene& scene, const Json& request)
{
    CheckKeys(request, {"version", "scene", "operations"});
    const auto& version = request.at("version");
    if (!version.is_number_integer() || version != 1) throw std::invalid_argument("Expected edit version 1");
    if (request.contains("scene") && request.at("scene") != scene.name)
    {
        throw std::invalid_argument("Wrong scene for edit");
    }
    const auto& operations = request.at("operations");
    if (!operations.is_array() || operations.empty())
    {
        throw std::invalid_argument("Expected a nonempty array of operations");
    }
    const auto before = SceneDocument(scene);
    for (std::size_t i = 0; i < operations.size(); ++i)
    {
        try
        {
            ApplyOperation(scene, operations[i]);
        }
        catch (const std::exception& error)
        {
            throw std::invalid_argument("operations[" + std::to_string(i) + "] - " + error.what());
        }
    }
    Validate(scene);
    return Json::diff(before, SceneDocument(scene));
}

Json MigrateVisualAssets(Scene& scene, const std::vector<Asset>& assets)
{
    std::map<std::filesystem::path, const Asset*> by_path;
    for (const auto& asset : assets) by_path.emplace(asset.path, &asset);

    auto migrate = [&](Json& visual)
    {
        if (!visual.contains("asset")) return;
        const auto path = visual.at("asset").get<std::string>();
        if (path.empty()) return;
        const auto found = by_path.find(path);
        if (found == by_path.end()) throw std::invalid_argument("Import visual asset before migration: " + path);
        const auto& asset = *found->second;
        if (asset.stale) throw std::invalid_argument("Reimport stale visual asset before migration: " + path);
        visual.erase("asset");
        visual["asset_id"] = asset.id;
    };
    auto migrate_overrides = [&](Json& owner)
    {
        if (!owner.contains("overrides")) return;
        for (auto& overrides : owner.at("overrides"))
        {
            if (!overrides.contains("visual")) continue;
            auto& delta = overrides.at("visual");
            migrate(delta.at("base"));
            migrate(delta.at("value"));
        }
    };
    auto migrate_layer = [&](Json& layer)
    {
        for (auto& object : layer.at("objects"))
        {
            if (object.contains("visual")) migrate(object.at("visual"));
        }
        migrate_overrides(layer);
        if (layer.contains("instances"))
        {
            for (auto& instance : layer.at("instances")) migrate_overrides(instance);
        }
    };
    const auto before = SceneDocument(scene);
    auto document = before;
    migrate_layer(document);
    if (document.contains("prefabs"))
    {
        for (auto& definition : document.at("prefabs")) migrate_layer(definition);
    }
    scene = SceneFromJson(document, scene.context);
    return Json::diff(before, SceneDocument(scene));
}
}  // namespace keke::cli
