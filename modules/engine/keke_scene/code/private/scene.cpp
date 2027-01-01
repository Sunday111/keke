#include <algorithm>
#include <cmath>
#include <format>
#include <keke_scene/conflicts.hpp>
#include <keke_scene/scene.hpp>
#include <keke_scene/schema.hpp>
#include <keke_storage/json.hpp>
#include <nlohmann/json.hpp>
#include <span>
#include <unordered_set>

#include "scene_file.hpp"

namespace keke
{
using Json = nlohmann::json;

struct SceneBindings
{
    std::map<std::string, schema_detail::Binding, std::less<>> types;
};

struct SceneSource
{
    std::string revision;
    std::string initial;
    Json prefabs;
    Json instances;
    std::unordered_set<std::string> roots;
    std::unordered_set<std::string> reserved;
    std::map<std::string, std::vector<std::string>> removed;
    std::map<std::string, Json> inherited;
    std::map<std::string, std::unordered_set<std::string>> variant_objects;
};

namespace
{
void CheckKeys(const Json& record, std::initializer_list<std::string_view> allowed)
{
    if (!record.is_object()) throw std::invalid_argument("Expected an object");
    for (const auto& [key, value] : record.items())
    {
        if (std::ranges::find(allowed, key) == allowed.end()) throw std::invalid_argument("Unknown field " + key);
    }
}

const ComponentSchema<Object>& ObjectDescriptor()
{
    static const auto schema = []
    {
        ComponentSchema<Object> result("Object");
        result.Field<&Object::id>("id", "Object ID", {.required = true, .editable = false})
            .Field<&Object::name>("name", "Name", {.required = true})
            .Field<&Object::parent>("parent", "Parent", {.editable = false})
            .Field<&Object::position>("position", "Position", {.unit = "m"})
            .Field<&Object::rotation>("rotation", "Rotation")
            .Field<&Object::scale>("scale", "Scale")
            .Field<&Object::speed>("speed", "Speed", {.unit = "m/s"})
            .Field<&Object::enabled>("enabled", "Enabled")
            .Field<&Object::properties>("properties", "Properties", {.editable = false})
            .Check(
                [](const Object& item)
                {
                    if (item.id.empty() || item.name.empty())
                    {
                        throw std::invalid_argument("A scene object requires id and name");
                    }
                });
        return result;
    }();
    return schema;
}

const auto& Lookup(const SceneContext& context, std::string_view type)
{
    if (context)
    {
        auto it = context->types.find(type);
        if (it != context->types.end()) return it->second;
    }
    throw std::invalid_argument("Unknown component " + std::string(type));
}

Json Update(
    const SceneContext& context,
    const std::string& type,
    const Json& record,
    const Json& changes = Json::object())
{
    return Lookup(context, type).update(record, changes);
}

Visual DecodeVisual(const Json& value)
{
    CheckKeys(value, {"kind", "asset", "asset_id", "scale", "rotation", "tint"});
    Visual visual;
    const auto kind = value.at("kind").get<std::string>();
    if (kind == "sprite")
    {
        visual.kind = VisualKind::Sprite;
    }
    else if (kind == "mesh")
    {
        visual.kind = VisualKind::Mesh;
    }
    else
    {
        throw std::invalid_argument("Expected sprite or mesh");
    }
    if (value.contains("asset_id"))
    {
        if (value.contains("asset")) throw std::invalid_argument("A visual cannot specify both asset and asset_id");
        if (!value.at("asset_id").is_string()) throw std::invalid_argument("Expected a visual asset_id string");
        visual.asset_id = AssetId{value.at("asset_id").get<std::string>()};
    }
    else
    {
        visual.asset = value.value("asset", std::string{});
    }
    if (value.contains("scale")) visual.scale = schema_detail::Read<V3>(value.at("scale"));
    if (value.contains("rotation")) visual.rotation = schema_detail::Read<float>(value.at("rotation"));
    if (value.contains("tint")) visual.tint = schema_detail::Read<Color>(value.at("tint"));
    ValidateVisual(visual);
    return visual;
}

Json EncodeVisual(const Visual& visual)
{
    Json result = {
        {"kind", visual.kind == VisualKind::Sprite ? "sprite" : "mesh"},
        {"scale", schema_detail::Encode(visual.scale)},
        {"rotation", visual.rotation},
        {"tint", schema_detail::Encode(visual.tint)}};
    if (visual.asset_id)
    {
        result["asset_id"] = visual.asset_id->value;
    }
    else
    {
        result["asset"] = visual.asset.generic_string();
    }
    return result;
}

Object Decode(const Json& record, const SceneContext& context)
{
    Object item;
    if (!record.contains("components") && !record.contains("visual"))
    {
        ObjectDescriptor().LoadFields(item, record);
        return item;
    }
    auto fields = record;
    fields.erase("components");
    fields.erase("visual");
    ObjectDescriptor().LoadFields(item, fields);
    if (record.contains("visual") && !record.at("visual").is_null()) item.visual = DecodeVisual(record.at("visual"));
    if (record.contains("components"))
    {
        const auto& components = record.at("components");
        if (!components.is_object()) throw std::invalid_argument("Expected component map on " + item.id);
        for (const auto& [type, data] : components.items())
        {
            item.components.emplace(type, SerializedComponent{Update(context, type, data).dump()});
        }
    }
    return item;
}

Json Encode(const Object& item)
{
    auto fields = ObjectDescriptor().Fields(item);
    fields["visual"] = item.visual ? EncodeVisual(*item.visual) : Json(nullptr);
    fields["components"] = Json::object();
    for (const auto& [key, data] : item.components) fields["components"][key] = Json::parse(data.data);
    return fields;
}

std::vector<Object> Locals(const Json& document, const SceneContext& context)
{
    const auto& records = document.at("objects");
    if (!records.is_array() || records.size() > 100000)
    {
        throw std::invalid_argument("Expected objects array of up to 100000 entries");
    }
    std::vector<Object> objects;
    objects.reserve(records.size());
    for (const auto& record : records) objects.push_back(Decode(record, context));
    return objects;
}

std::string ConflictSegment(std::string_view name)
{
    std::string result;
    result.reserve(name.size());
    for (char ch : name)
    {
        if (ch == '.' || ch == '\\') result += '\\';
        result += ch;
    }
    return result;
}

void MergeOverride(
    Json& inherited,
    const Json& base,
    const Json& local,
    const std::string& path,
    scene_file::ReviewContext* review,
    std::size_t depth = 0)
{
    if (local == base || inherited == local) return;
    if (inherited == base)
    {
        inherited = local;
        return;
    }
    auto keep = [review](const std::string& field, const Json* original, const Json* source, const Json* edit)
    {
        auto show = [](const Json* value)
        {
            return value ? value->dump() : "<absent>";
        };
        return scene_file::KeepLocal(
            review,
            {.field = field, .base = show(original), .inherited = show(source), .local = show(edit)});
    };
    if (!base.is_object() || !inherited.is_object() || !local.is_object())
    {
        if (keep(path, &base, &inherited, &local)) inherited = local;
        return;
    }

    // A path and an imported ID are mutually exclusive encodings of one reference.
    const bool visual = depth == 0 && path.ends_with(".visual");
    auto reference = [visual](const std::string& key)
    {
        return visual && (key == "asset" || key == "asset_id");
    };
    for (const auto& [key, original] : base.items())
    {
        if (reference(key))
        {
            const std::string edit_key = local.contains("asset_id") ? "asset_id" : "asset";
            const std::string source_key = inherited.contains("asset_id") ? "asset_id" : "asset";
            const auto& edit = local.at(edit_key);
            const auto& source = inherited.at(source_key);
            if ((key == edit_key && original == edit) || (source_key == edit_key && source == edit)) continue;
            if ((key == source_key && original == source) ||
                keep(std::format("{}.{}", path, edit_key), &original, &source, &edit))
            {
                inherited.erase(source_key);
                inherited[edit_key] = edit;
            }
            continue;
        }
        const auto edited = local.find(key);
        if (edited != local.end() && *edited == original) continue;
        auto source = inherited.find(key);
        if (source == inherited.end())
        {
            if (edited != local.end() && keep(path + "." + ConflictSegment(key), &original, nullptr, &*edited))
            {
                inherited[key] = *edited;
            }
        }
        else if (edited == local.end())
        {
            if (*source == original || keep(path + "." + ConflictSegment(key), &original, &*source, nullptr))
            {
                inherited.erase(source);
            }
        }
        else
        {
            const bool envelope = depth == 1 && key == "fields" && base.contains("type") && base.at("type").is_string();
            MergeOverride(
                *source,
                original,
                *edited,
                envelope ? path : path + "." + ConflictSegment(key),
                review,
                depth + 1);
        }
    }
    for (const auto& [key, value] : local.items())
    {
        if (base.contains(key) || reference(key)) continue;
        auto source = inherited.find(key);
        if (source == inherited.end())
        {
            inherited[key] = value;
        }
        else if (*source != value && keep(path + "." + ConflictSegment(key), nullptr, &*source, &value))
        {
            *source = value;
        }
    }
}

void ApplyOverrides(
    const SceneContext& context,
    Json& record,
    Json& edits,
    scene_file::ReviewContext* review,
    const std::string& prefix)
{
    CheckKeys(
        edits,
        {"parent", "name", "position", "rotation", "scale", "enabled", "speed", "properties", "components", "visual"});
    for (auto it = edits.begin(); it != edits.end();)
    {
        const auto& field = it.key();
        auto& delta = *it;
        CheckKeys(delta, {"base", "value"});
        auto& inherited = record.at(field);
        auto normalise = [&](const Json& input)
        {
            auto candidate = record;
            candidate[field] = input;
            return Encode(Decode(candidate, context)).at(field);
        };
        const auto local = normalise(delta.at("value"));
        const auto base = normalise(delta.at("base"));
        if (local == base || inherited == local)
        {
            it = edits.erase(it);
            continue;
        }
        if (inherited == base)
        {
            inherited = local;
        }
        else
        {
            delta["base"] = inherited;
            MergeOverride(
                inherited,
                base,
                local,
                std::format("{}{}.{}", prefix, ConflictSegment(record.at("id").get_ref<const std::string&>()), field),
                review);
            delta["value"] = inherited;
            if (inherited == delta["base"])
            {
                it = edits.erase(it);
                continue;
            }
        }
        ++it;
    }
}

void PruneOverrides(Json& owner, Json& overrides)
{
    for (auto it = overrides.begin(); it != overrides.end();)
    {
        if (it->empty())
        {
            it = overrides.erase(it);
        }
        else
        {
            ++it;
        }
    }
    if (overrides.empty()) owner.erase("overrides");
}

class Composer
{
    using ReservedIds = std::unordered_set<std::string>;
    struct Expansion
    {
        Scene scene;
        ReservedIds reserved;
    };

public:
    explicit Composer(SceneSource& data, scene_file::ReviewContext* review, SceneContext context)
        : source_(data),
          review_(review),
          context_(std::move(context))
    {
    }

    void Expand(Scene& scene, Json& instances, ReservedIds& reserved, bool outer)
    {
        if (!instances.is_array()) throw std::invalid_argument("Expected an array of instances");
        std::unordered_set<std::string> ids;
        for (auto& instance : instances)
        {
            CheckKeys(instance, {"id", "prefab", "parent", "overrides", "removed"});
            auto id = instance.at("id").get<std::string>();
            if (id.empty() || id.contains('/') || !ids.insert(id).second)
            {
                throw std::invalid_argument("Invalid or duplicate instance id " + id);
            }
            const auto& prefab = Resolve(instance.at("prefab").get<std::string>());
            auto parent = instance.value("parent", std::string{});
            Json empty = Json::object();
            auto& overrides = instance.contains("overrides") ? instance.at("overrides") : empty;
            if (!overrides.is_object()) throw std::invalid_argument("Expected an overrides object on " + id);
            std::size_t used = 0;
            const auto removed = instance.value("removed", std::vector<std::string>{});
            std::unordered_set<std::string> hidden(removed.begin(), removed.end());
            if (hidden.size() != removed.size()) throw std::invalid_argument("Duplicate removal in " + id);
            for (const auto& key : prefab.reserved) Reserve(reserved, std::format("{}/{}", id, key));
            for (const auto& inherited : prefab.scene.objects)
            {
                if (hidden.erase(inherited.id))
                {
                    if (inherited.parent.empty()) throw std::invalid_argument("Cannot hide instance root " + id);
                    auto full = id + "/" + inherited.id;
                    if (outer) source_.removed[id].push_back(full);
                    Reserve(reserved, std::move(full));
                    continue;
                }
                AccountFor(inherited, 2 * id.size() + parent.size() + 2);
                auto object = inherited;
                object.id = id + "/" + object.id;
                object.parent = object.parent.empty() ? parent : id + "/" + object.parent;
                if (outer)
                {
                    source_.inherited.emplace(object.id, Encode(object));
                    if (inherited.parent.empty()) source_.roots.insert(object.id);
                }
                if (overrides.contains(inherited.id))
                {
                    Json record = Encode(object);
                    record["parent"] = inherited.parent;
                    ApplyOverrides(
                        context_,
                        record,
                        overrides.at(inherited.id),
                        review_,
                        outer ? "" : "prefabs." + ConflictSegment(scene.name) + ".");
                    object = Decode(record, context_);
                    if (inherited.parent.empty() != object.parent.empty())
                    {
                        throw std::invalid_argument("Cannot change instance root " + object.id);
                    }
                    object.parent = object.parent.empty() ? parent : id + "/" + object.parent;
                    ++used;
                }
                scene.objects.push_back(std::move(object));
            }
            if (!hidden.empty()) throw std::invalid_argument("Missing removed object " + id + "/" + *hidden.begin());
            if (used != overrides.size()) throw std::invalid_argument("Unresolved override on instance " + id);
            PruneOverrides(instance, overrides);
        }
    }

    const Expansion& Resolve(const std::string& name)
    {
        if (auto it = resolved_.find(name); it != resolved_.end()) return it->second;
        if (name.empty() || !source_.prefabs.contains(name)) throw std::invalid_argument("Missing prefab " + name);
        if (!visiting_.insert(name).second || visiting_.size() > 32)
        {
            throw std::invalid_argument("Cyclic or deeply nested prefab " + name);
        }

        auto& def = source_.prefabs.at(name);
        CheckKeys(def, {"objects", "instances", "base", "overrides", "removed"});
        Expansion result{
            .scene = Scene{.name = name, .objects = Locals(def, context_), .context = context_},
            .reserved = {}};
        auto& prefab = result.scene;
        if (def.contains("base"))
        {
            const auto& base = Resolve(def.at("base").get<std::string>());
            Json empty = Json::object();
            auto& overrides = def.contains("overrides") ? def.at("overrides") : empty;
            if (!overrides.is_object()) throw std::invalid_argument("Invalid variant overrides for " + name);
            const auto removed = def.value("removed", std::vector<std::string>{});
            std::unordered_set<std::string> tombstones(removed.begin(), removed.end());
            if (tombstones.size() != removed.size()) throw std::invalid_argument("Duplicate removal in " + name);
            std::size_t used = 0;
            for (const auto& key : base.reserved) Reserve(result.reserved, key);
            for (const auto& item : base.scene.objects)
            {
                if (tombstones.erase(item.id))
                {
                    Reserve(result.reserved, item.id);
                    continue;
                }
                if (item.id.contains('/') && def.contains("instances")) source_.variant_objects[name].insert(item.id);
                AccountFor(item, 0);
                if (overrides.contains(item.id))
                {
                    auto record = Encode(item);
                    ApplyOverrides(
                        context_,
                        record,
                        overrides.at(item.id),
                        review_,
                        "prefabs." + ConflictSegment(name) + ".");
                    prefab.objects.push_back(Decode(record, context_));
                    ++used;
                }
                else
                {
                    prefab.objects.push_back(item);
                }
            }
            if (used != overrides.size() || !tombstones.empty())
            {
                throw std::invalid_argument("Unresolved inherited object in " + name);
            }
            PruneOverrides(def, overrides);
        }
        else if (def.contains("overrides") || def.contains("removed"))
        {
            throw std::invalid_argument("Expected a base prefab for " + name);
        }
        if (def.contains("instances")) Expand(prefab, def.at("instances"), result.reserved, false);
        for (const auto& object : prefab.objects)
        {
            if (result.reserved.contains(object.id))
            {
                throw std::invalid_argument("Reserved removed object " + object.id + " in " + name);
            }
        }
        Validate(prefab);
        if (std::ranges::count_if(prefab.objects, [](const Object& object) { return object.parent.empty(); }) != 1)
        {
            throw std::invalid_argument("Prefab " + name + " must have exactly one root");
        }
        visiting_.erase(name);
        return resolved_.emplace(name, std::move(result)).first->second;
    }

private:
    void Reserve(ReservedIds& reserved, std::string id)
    {
        expanded_bytes_ += sizeof(std::string) + id.size();
        CheckBudget();
        const auto [it, inserted] = reserved.insert(std::move(id));
        if (!inserted) throw std::invalid_argument("Duplicate removed object " + *it);
    }

    void AccountFor(const Object& object, std::size_t path_bytes)
    {
        expanded_bytes_ += sizeof(Object) + object.name.size() + object.id.size() + object.parent.size() + path_bytes;
        if (object.visual)
        {
            if (object.visual->asset_id) expanded_bytes_ += object.visual->asset_id->value.size();
            const auto& asset = object.visual->asset.native();
            const auto separators = std::ranges::count(asset, std::filesystem::path::preferred_separator);
            expanded_bytes_ += 2 * asset.size() + static_cast<std::size_t>(separators) * sizeof(std::filesystem::path);
        }
        for (const auto& [key, component] : object.components) expanded_bytes_ += key.size() + component.data.size();
        for (const auto& [key, value] : object.properties)
        {
            expanded_bytes_ += sizeof(decltype(object.properties)::value_type) + key.size();
        }
        CheckBudget();
    }

    void CheckBudget()
    {
        if (++expanded_ > 100000 || expanded_bytes_ > 128 * 1024 * 1024)
        {
            throw std::invalid_argument("Prefab expansion exceeds scene budget");
        }
    }

    SceneSource& source_;
    scene_file::ReviewContext* review_;
    SceneContext context_;
    std::size_t expanded_{};
    std::size_t expanded_bytes_{};
    std::unordered_set<std::string> visiting_;
    std::map<std::string, Expansion> resolved_;
};

Json Document(const Scene& scene)
{
    if (!scene.source || scene.source->prefabs.empty()) return SceneJson(scene);
    Validate(scene);
    const auto& source = *scene.source;
    auto instances = source.instances;
    std::map<std::string, Json*> instances_by_id;
    for (auto& instance : instances)
    {
        instance.erase("overrides");
        instances_by_id.emplace(instance.at("id").get<std::string>(), &instance);
    }
    auto records = Json::array();
    for (const auto& item : scene.objects)
    {
        auto it = source.inherited.find(item.id);
        auto current = Encode(item);
        if (it == source.inherited.end())
        {
            records.push_back(std::move(current));
            continue;
        }
        const auto split = item.id.find('/');
        auto& instance = *instances_by_id.at(item.id.substr(0, split));
        for (const auto& [key, value] : current.items())
        {
            const auto& inherited = it->second.at(key);
            if (value == inherited) continue;
            auto& delta = instance["overrides"][item.id.substr(split + 1)][key];
            if (key == "parent")
            {
                delta = {
                    {"base", inherited.get<std::string>().substr(split + 1)},
                    {"value", item.parent.substr(split + 1)}};
            }
            else
            {
                delta = {{"base", inherited}, {"value", value}};
            }
        }
    }
    return {
        {"version", 1},
        {"name", scene.name},
        {"objects", std::move(records)},
        {"prefabs", source.prefabs},
        {"instances", std::move(instances)}};
}

}  // namespace

Json SceneJson(const Scene& scene)
{
    Validate(scene);
    Json objects = Json::array();
    for (const auto& item : scene.objects) objects.push_back(Encode(item));
    return {{"version", 1}, {"name", scene.name}, {"objects", std::move(objects)}};
}

namespace
{
Scene Compose(
    const Json& json,
    std::string revision,
    const SceneContext& context,
    scene_file::ReviewContext* review = nullptr)
{
    CheckKeys(json, {"version", "name", "objects", "prefabs", "instances"});
    if (json.contains("version") && (!json.at("version").is_number_integer() || json.at("version") != 1))
    {
        throw std::invalid_argument("Unsupported scene version");
    }
    Scene scene{.name = json.at("name").get<std::string>(), .objects = Locals(json, context), .context = context};
    auto source = std::make_shared<SceneSource>();
    if (json.contains("prefabs") || json.contains("instances"))
    {
        source->prefabs = json.value("prefabs", Json::object());
        source->instances = json.value("instances", Json::array());
        if (!source->prefabs.is_object()) throw std::invalid_argument("Expected a prefabs object");
        Composer composer(*source, review, context);
        for (const auto& [name, definition] : source->prefabs.items()) composer.Resolve(name);
        composer.Expand(scene, source->instances, source->reserved, true);
    }
    scene.source = source;
    if (!revision.empty() && (!review || review->draft.conflicts.empty()))
    {
        source->initial = Fingerprint(SceneJson(scene).dump());
        source->revision = std::move(revision);
    }
    else
    {
        Validate(scene);
    }

    return scene;
}

}  // namespace
Scene scene_file::ComposeReview(const Json& json, scene_file::ReviewContext& review, const SceneContext& context)
{
    return Compose(json, review.draft.revision, context, &review);
}

Scene SceneFromJson(const Json& json, const SceneContext& context)
{
    return Compose(json, {}, context);
}

std::optional<std::filesystem::path> FindSourceScene(std::string_view slug, const std::filesystem::path& filename)
{
    namespace fs = std::filesystem;
    const auto relative = fs::path("content") / slug / filename;
    constexpr std::string_view prefix = "keke_", suffix = "_example";
    if (slug.starts_with(prefix) && slug.ends_with(suffix) && slug.size() > prefix.size() + suffix.size())
    {
        auto name = slug.substr(prefix.size(), slug.size() - prefix.size() - suffix.size());
        auto source = fs::path("modules/games") / name / "gameplay" / relative;
        if (fs::exists(source)) return fs::absolute(source);
    }
    auto project = fs::path("modules") / (std::string(slug) + "_gameplay") / relative;
    if (fs::exists(project)) return fs::absolute(project);
    if (fs::exists(relative)) return fs::absolute(relative);
    return std::nullopt;
}

Scene LoadScene(const std::filesystem::path& path, const SceneContext& context)
{
    const auto bytes = scene_file::Read(path);
    try
    {
        return Compose(ParseDocument(path, bytes), Fingerprint(bytes), context);
    }
    catch (const std::exception& ex)
    {
        throw std::invalid_argument(path.string() + ": " + ex.what());
    }
}

std::string SaveScene(const std::filesystem::path& path, const Scene& scene, std::string_view expected_revision)
{
    const auto parent = path.has_parent_path() ? path.parent_path() : std::filesystem::path(".");
    DirectoryLock writer(parent, DirectoryLock::Access::Write);
    return SaveScene(writer, path, scene, expected_revision);
}

std::string SaveScene(
    const DirectoryLock& writer,
    const std::filesystem::path& path,
    const Scene& scene,
    std::string_view expected_revision)
{
    auto contents = Document(scene).dump(2) + "\n";
    auto revision = Fingerprint(contents);
    scene_file::Write(writer, path, contents, expected_revision);
    return revision;
}

std::string Revision(const Scene& scene)
{
    if (scene.source && scene.source->initial == Fingerprint(SceneJson(scene).dump())) return scene.source->revision;
    return Fingerprint(Document(scene).dump(2) + "\n");
}

Json SceneDocument(const Scene& scene)
{
    return Document(scene);
}

Json ReadJsonFile(const std::filesystem::path& path)
{
    return ParseDocument(path, scene_file::Read(path));
}

bool IsPrefabObject(const Scene& scene, std::string_view id)
{
    return scene.source && scene.source->inherited.contains(std::string(id));
}

std::vector<std::string> RemovedPrefabObjects(const Scene& scene, std::string_view id)
{
    if (!IsPrefabObject(scene, id)) return {};
    const auto it = scene.source->removed.find(std::string(id.substr(0, id.find('/'))));
    if (it == scene.source->removed.end()) return {};
    return it->second;
}

void scene_file::ValidateLinks(const Scene& scene)
{
    for (const auto& object : scene.objects)
    {
        if (object.visual) ValidateVisual(*object.visual);
        for (const auto& [type, data] : object.components)
        {
            const auto record = ParseDocument(type, data.data);
            if (Update(scene.context, type, record) != record)
            {
                throw std::invalid_argument("Noncanonical component " + type + " on " + object.id);
            }
        }
    }
    if (!scene.source) return;
    if (scene.source->inherited.empty()) return;
    std::size_t count = 0;
    for (const auto& item : scene.objects)
    {
        if (scene.source->reserved.contains(item.id)) throw std::invalid_argument("Reserved removed object " + item.id);
        auto it = scene.source->inherited.find(item.id);
        if (it == scene.source->inherited.end()) continue;
        if (it->second.at("parent") != item.parent)
        {
            const auto prefix = std::string_view(item.id).substr(0, item.id.find('/') + 1);
            if (scene.source->roots.contains(item.id) || !item.parent.starts_with(prefix) ||
                !IsPrefabObject(scene, item.parent))
            {
                throw std::invalid_argument("Expected a parent inside the same prefab instance for " + item.id);
            }
        }
        ++count;
    }
    if (count != scene.source->inherited.size())
    {
        throw std::invalid_argument("Use DeleteSubtree to remove prefab objects");
    }
}

namespace
{
auto Instance(Json& instances, std::string_view id)
{
    auto it = std::ranges::find_if(instances, [id](const auto& instance) { return instance.at("id") == id; });
    if (it == instances.end()) throw std::invalid_argument("Missing instance " + std::string(id));
    return it;
}

void Promote(
    Json& prefabs,
    const SceneSource& source,
    const std::string& name,
    const std::string& relative,
    const Json& edits)
{
    auto& prefab = prefabs.at(name);
    auto& objects = prefab.at("objects");
    auto target = std::ranges::find_if(objects, [relative](const Json& item) { return item.at("id") == relative; });
    if (target != objects.end())
    {
        for (const auto& [key, delta] : edits.items()) (*target)[key] = delta.at("value");
        return;
    }
    const auto layer = source.variant_objects.find(name);
    auto split = relative.find('/');
    auto& overrides = [&]() -> Json&
    {
        if (split == std::string::npos || (layer != source.variant_objects.end() && layer->second.contains(relative)) ||
            !prefab.contains("instances"))
        {
            return prefab["overrides"][relative];
        }
        auto nested = Instance(prefab.at("instances"), relative.substr(0, split));
        return (*nested)["overrides"][relative.substr(split + 1)];
    }();
    for (const auto& [key, delta] : edits.items())
    {
        if (!overrides.contains(key))
        {
            overrides[key] = delta;
        }
        else
        {
            overrides[key]["value"] = delta.at("value");
        }
    }
}

struct OverrideField
{
    std::string name;
    std::vector<std::string> keys;
};

void CollectFields(std::vector<OverrideField>& fields, const Json& base, const Json& local, OverrideField path)
{
    if (base == local) return;
    if (!base.is_object() || !local.is_object() || (path.keys.size() == 4 && path.keys.front() == "components"))
    {
        fields.push_back(std::move(path));
        return;
    }
    auto child = [&](const std::string& key)
    {
        auto next = path;
        next.keys.push_back(key);
        // Component records wrap their public fields in a versioned envelope.
        if (!(path.keys.size() == 2 && path.keys.front() == "components" && key == "fields"))
        {
            next.name += (path.name.empty() ? "" : ".") + key;
        }
        return next;
    };
    for (const auto& [key, value] : base.items())
    {
        if (local.contains(key))
        {
            CollectFields(fields, value, local.at(key), child(key));
        }
        else if (path.name != "visual" || (key != "asset" && key != "asset_id"))
        {
            fields.push_back(child(key));
        }
    }
    for (const auto& [key, value] : local.items())
    {
        if (!base.contains(key)) fields.push_back(child(key));
    }
}

std::vector<OverrideField> Differences(const Scene& scene, std::string_view id)
{
    if (!IsPrefabObject(scene, id)) throw std::invalid_argument("Expected a prefab object");
    auto it = std::ranges::find(scene.objects, id, &Object::id);
    if (it == scene.objects.end()) throw std::invalid_argument("Missing object " + std::string(id));
    std::vector<OverrideField> fields;
    CollectFields(fields, scene.source->inherited.at(it->id), Encode(*it), {});
    return fields;
}

void CopyField(Json& target, const Json& source, std::span<const std::string> keys)
{
    if (keys.empty())
    {
        target = source;
    }
    else if (keys.size() > 1)
    {
        CopyField(target.at(keys.front()), source.at(keys.front()), keys.subspan(1));
    }
    else if (source.contains(keys.front()))
    {
        target[keys.front()] = source.at(keys.front());
    }
    else
    {
        target.erase(keys.front());
    }
}

void SetVisualAsset(Json& visual, std::string_view key, const Json& value)
{
    visual.erase(key == "asset_id" ? "asset" : "asset_id");
    visual[key] = value;
}

void CopyOverrideValue(Json& target, const Json& source, const OverrideField& field)
{
    if (field.name == "visual.asset" || field.name == "visual.asset_id")
    {
        const auto* key = source.contains("asset_id") ? "asset_id" : "asset";
        SetVisualAsset(target, key, source.at(key));
        return;
    }
    CopyField(target, source, std::span(field.keys).subspan(1));
}

void PromoteOverrides(Scene& scene, std::string_view id, const OverrideField* field)
{
    if (!IsPrefabObject(scene, id)) throw std::invalid_argument("Expected a prefab object");
    auto doc = Document(scene);
    const auto split = id.find('/');
    auto& instance = *Instance(doc.at("instances"), id.substr(0, split));
    const auto relative = std::string(id.substr(split + 1));
    if (!instance.contains("overrides") || !instance.at("overrides").contains(relative)) return;
    auto& overrides = instance.at("overrides");
    const auto name = instance.at("prefab").get<std::string>();
    auto& edits = overrides.at(relative);
    if (edits.contains("parent") && (!field || field->name == "parent"))
    {
        throw std::invalid_argument("Parent overrides belong to the instance");
    }
    if (!field)
    {
        Promote(doc.at("prefabs"), *scene.source, name, relative, edits);
        overrides.erase(relative);
    }
    else
    {
        const auto& key = field->keys.front();
        const auto& delta = edits.at(key);
        Json chosen = {{"base", delta.at("base")}, {"value", delta.at("base")}};
        CopyOverrideValue(chosen["value"], delta.at("value"), *field);
        Promote(doc.at("prefabs"), *scene.source, name, relative, {{key, chosen}});
    }
    scene = SceneFromJson(doc, scene.context);
}

OverrideField FindField(const Scene& scene, std::string_view id, std::string_view field)
{
    auto fields = Differences(scene, id);
    auto it = std::ranges::find(fields, field, &OverrideField::name);
    if (it == fields.end()) throw std::invalid_argument("Missing override " + std::string(field));
    return std::move(*it);
}
}  // namespace

std::vector<std::string> OverrideFields(const Scene& scene, std::string_view id)
{
    std::vector<std::string> names;
    for (auto& field : Differences(scene, id)) names.push_back(std::move(field.name));
    return names;
}

void ApplyOverride(Scene& scene, std::string_view id, std::string_view field)
{
    const auto selected = FindField(scene, id, field);
    PromoteOverrides(scene, id, &selected);
}

void RevertOverride(Scene& scene, std::string_view id, std::string_view field)
{
    const auto selected = FindField(scene, id, field);
    auto it = std::ranges::find(scene.objects, id, &Object::id);
    auto candidate = Encode(*it);
    const auto& key = selected.keys.front();
    CopyOverrideValue(candidate.at(key), scene.source->inherited.at(it->id).at(key), selected);
    auto replacement = Decode(candidate, scene.context);
    if (key == "parent")
    {
        auto next = scene;
        next.objects[static_cast<std::size_t>(it - scene.objects.begin())] = replacement;
        Validate(next);
    }
    *it = std::move(replacement);
}

void ApplyOverrides(Scene& scene, std::string_view id)
{
    PromoteOverrides(scene, id, nullptr);
}

void RevertOverrides(Scene& scene, std::string_view id)
{
    if (!IsPrefabObject(scene, id)) throw std::invalid_argument("Expected a prefab object");
    auto it = std::ranges::find(scene.objects, id, &Object::id);
    if (it == scene.objects.end()) throw std::invalid_argument("Missing object " + std::string(id));
    auto candidate = scene;
    candidate.objects[static_cast<std::size_t>(it - scene.objects.begin())] =
        Decode(scene.source->inherited.at(it->id), scene.context);
    Validate(candidate);
    scene = std::move(candidate);
}

void Unpack(Scene& scene, std::string_view id)
{
    if (!IsPrefabObject(scene, id)) throw std::invalid_argument("Expected a prefab object");
    auto doc = Document(scene);
    const auto instance = id.substr(0, id.find('/'));
    auto& instances = doc.at("instances");
    instances.erase(Instance(instances, instance));
    const auto prefix = std::string(instance) + "/";
    for (const auto& item : scene.objects)
    {
        if (IsPrefabObject(scene, item.id) && item.id.starts_with(prefix)) doc.at("objects").push_back(Encode(item));
    }
    scene = SceneFromJson(doc, scene.context);
}

SceneRegistration::SceneRegistration() : pending_(std::make_unique<SceneBindings>()) {}
SceneRegistration::~SceneRegistration() = default;

SceneContext SceneRegistration::Finish()
{
    if (!pending_) throw std::logic_error("Scene registration closed");
    std::shared_ptr<SceneBindings> bindings(std::move(pending_));
    published_ = bindings;
    return bindings;
}

void SceneRegistration::RemoveSince(std::size_t count) noexcept
{
    auto published = published_.lock();
    auto* bindings = pending_ ? pending_.get() : published.get();
    while (keys_.size() > count)
    {
        if (bindings) bindings->types.erase(keys_.back());
        keys_.pop_back();
    }
}

void SceneRegistration::Add(schema_detail::Binding binding)
{
    if (!pending_) throw std::logic_error("Scene registration closed");
    auto key = binding.description.at("name").get<std::string>();
    auto [it, inserted] = pending_->types.emplace(key, std::move(binding));
    if (!inserted) throw std::invalid_argument("Duplicate component " + key);
    try
    {
        keys_.push_back(std::move(key));
    }
    catch (...)
    {
        pending_->types.erase(it);
        throw;
    }
}

void AttachComponent(Object& object, std::string_view type, const SceneContext& context)
{
    const auto& binding = Lookup(context, type);
    if (!object.components.emplace(std::string(type), SerializedComponent{binding.defaults.dump()}).second)
    {
        throw std::invalid_argument("Already attached " + std::string(type));
    }
}

void DetachComponent(Object& object, std::string_view type)
{
    if (!object.components.erase(std::string(type))) throw std::invalid_argument("No component " + std::string(type));
}

Json ObjectSchema(const SceneContext& context)
{
    auto result = ObjectDescriptor().Describe();
    auto& fields = result.at("fields");
    for (const auto* key : {"position", "rotation", "scale"}) fields.at(key)["space"] = "local";
    fields["visual"] = {{"type", "visual"}, {"editable", true}, {"kinds", {"sprite", "mesh"}}, {"default", nullptr}};
    fields["visual"]["references"] = {{"asset_id", "imported asset UUID"}, {"asset", "scene-relative file path"}};
    fields["visual"]["exclusive"] = {"asset_id", "asset"};
    fields.at("parent")["type"] = "object_id";
    fields.at("parent")["operation"] = "reparent";
    fields.at("properties")["path"] = "properties.NAME";
    result["components"] = Json::object();
    if (context)
    {
        for (const auto& [key, binding] : context->types) result["components"][key] = binding.description;
    }
    return result;
}

Json ComponentFields(const Object& object)
{
    auto fields = Json::object();
    for (const auto& [type, component] : object.components) fields[type] = Json::parse(component.data).at("fields");
    return fields;
}

void SetObjectField(Object& object, std::string_view key, const Json& value, const SceneContext& context)
{
    if (key == "visual")
    {
        if (value.is_null())
        {
            object.visual.reset();
        }
        else
        {
            object.visual = DecodeVisual(value);
        }
    }
    else if (key.starts_with("visual."))
    {
        if (!object.visual) throw std::invalid_argument("Expected a visual component");
        auto visual = EncodeVisual(*object.visual);
        const auto field = std::string(key.substr(7));
        if (field == "asset_id" || field == "asset")
        {
            SetVisualAsset(visual, field, value);
        }
        else
        {
            visual.at(field) = value;
        }
        object.visual = DecodeVisual(visual);
    }
    else if (key.starts_with("properties."))
    {
        auto it = object.properties.find(std::string(key.substr(11)));
        if (it == object.properties.end()) throw std::invalid_argument("Unknown property " + std::string(key));
        it->second = schema_detail::Read<float>(value);
    }
    else if (key.starts_with("components."))
    {
        key.remove_prefix(11);
        auto dot = key.find('.');
        auto type = std::string(key.substr(0, dot));
        auto it = object.components.find(type);
        if (dot == std::string_view::npos || it == object.components.end())
        {
            throw std::invalid_argument("Expected an attached component field");
        }
        auto& data = it->second.data;
        data = Update(context, type, Json::parse(data), Json{{std::string(key.substr(dot + 1)), value}}).dump();
    }
    else
    {
        ObjectDescriptor().Edit(object, Json{{std::string(key), value}});
    }
}
}  // namespace keke
