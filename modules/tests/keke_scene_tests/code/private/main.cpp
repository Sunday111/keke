#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <keke_scene/conflicts.hpp>
#include <keke_scene/scene.hpp>
#include <keke_scene/schema.hpp>
#include <map>
#include <nlohmann/json.hpp>
#include <stdexcept>

namespace keke::tests
{
namespace
{
using Json = nlohmann::json;

bool Near(float a, float b)
{
    return std::abs(a - b) < 0.00001f;
}

void Check(bool condition)
{
    if (!condition) throw std::runtime_error("Scene invariant failed");
}

template <class Error = std::exception, class Fn>
void Reject(Fn action)
{
    try
    {
        action();
    }
    catch (const Error&)
    {
        return;
    }
    throw std::runtime_error("Invalid scene operation was accepted");
}

SceneContext TestSchema(const std::filesystem::path& path)
{
    struct Charge
    {
        Charge() = default;
        Charge(const Charge&) = delete;
        Charge& operator=(const Charge&) = delete;
        std::uint8_t remaining = 5;
        std::uint16_t capacity = 10;
        bool reusable = true;
        std::string label = "Charge";
        std::map<std::string, float> weights;
        V2 offset{1, 2};
        Color colour{1, 1, 0, 1};
    };
    ComponentSchema<Charge> schema("charge", 2);
    schema.Field<&Charge::remaining>("left", "Remaining")
        .Field<&Charge::capacity>("max", "Capacity")
        .Field<&Charge::reusable>("reusable", "Reusable")
        .Field<&Charge::label>("label", "Name")
        .Field<&Charge::weights>("weights", "Weights")
        .Field<&Charge::offset>("offset", "Offset", {.unit = "m"})
        .Field<&Charge::colour>("colour", "Tint")
        .Check(
            [](const Charge& value)
            {
                if (value.remaining > value.capacity) throw std::invalid_argument("Charge exceeds capacity");
            })
        .Migrate(
            1,
            [](Json& fields)
            {
                fields["left"] = fields.at("current");
                fields.erase("current");
            });
    Reject([&] { schema.Field<&Charge::label>("left", "Duplicate"); });
    SceneRegistration registration;
    registration.Register(schema);
    Reject([&] { registration.Register(schema); });
    auto context = registration.Finish();
    Reject([&] { registration.Register(schema); });
    SceneRegistration second;
    second.Register(ComponentSchema<Charge>("other").Field<&Charge::remaining>("count", "Count"));
    const auto other = second.Finish();
    Check(!ObjectSchema(other).at("components").contains("charge"));
    Check(!ObjectSchema(context).at("components").contains("other"));
    Check(ObjectSchema(context).at("components").at("charge").at("fields").at("left").at("type") == "u8");
    Charge charge;
    Reject([&] { schema.Edit(charge, Json{{"left", 12}}); });
    Reject([&] { schema.Edit(charge, Json{{"left", -1}}); });
    Reject([&] { schema.Edit(charge, Json{{"left", 256}}); });
    Reject([&] { schema.Edit(charge, Json{{"left", 2.3}}); });
    Reject([&] { schema.Edit(charge, Json{{"reusable", 1}}); });
    Check(charge.remaining == 5 && charge.reusable);
    schema.Edit(charge, Json{{"max", 15}, {"left", 12}});
    Check(charge.remaining == 12 && charge.capacity == 15);
    auto scene = SceneFromJson(
        Json::parse(R"({
        "name":"Demo","objects":[{"id":"a","name":"A",
            "components":{"charge":{"type":"charge","version":1,"fields":{"current":3}}}}]
    })"),
        context);
    const GameFactory empty = [](const Scene&, std::uint64_t, GameMode)
    {
        return std::unique_ptr<Game>{};
    };
    Reject<std::runtime_error>([&] { InstantiateGame(empty, scene, 7, GameMode::Preview); });
    Reject<std::runtime_error>([&] { InstantiateGame(empty, scene, 7, GameMode::Play); });
    auto& item = scene.objects[0];
    Check(schema.Restore(charge, item) && charge.remaining == 3);
    Reject([&] { SetObjectField(item, "components.charge.left", 11, context); });
    SetObjectField(item, "components.charge.label", "Battery", context);
    SetObjectField(item, "speed", 2.5);
    SetObjectField(item, "visual", Json{{"kind", "mesh"}, {"asset", "house.obj"}});
    Reject([&] { SetObjectField(item, "visual.asset", "../house.obj"); });
    Reject([&] { SetObjectField(item, "visual.scale", Json::array({1, 0, 2})); });
    Check(item.visual && item.visual->asset == "house.obj");
    Check(ComponentFields(item).at("charge").at("label") == "Battery" && Near(item.speed, 2.5f));
    SaveScene(path, scene);
    Check(SceneDocument(LoadScene(path, context)) == SceneDocument(scene));
    DetachComponent(item, "charge");
    Check(!schema.Restore(charge, item));
    AttachComponent(item, "charge", context);
    Check(schema.Restore(charge, item) && charge.remaining == 5);
    charge.remaining = 4;
    schema.Store(item, charge);
    Check(ComponentFields(item).at("charge").at("left") == 4);
    auto raw = SceneJson(scene);
    Reject([&] { SceneFromJson(raw, other); });
    raw["objects"][0]["components"]["charge"]["version"] = 3;
    Reject([&] { SceneFromJson(raw, context); });
    return context;
}

void TestVisualIdentity(const std::filesystem::path& path)
{
    const AssetId first{"01234567-89ab-4def-89ab-0123456789ab"};
    const AssetId second{"01234567-89ab-4def-89ab-0123456789ac"};
    auto scene = SceneFromJson(Json::parse(R"({
        "name":"Signs","objects":[],
        "prefabs":{"sign":{"objects":[{"id":"icon","name":"Icon","visual":{"kind":"sprite","asset":"old.png"}}]}},
        "instances":[{"id":"left","prefab":"sign"},{"id":"right","prefab":"sign"}]
    })"));
    const auto legacy = Revision(scene);
    auto& icon = scene.objects.front();
    for (const auto* bad :
         {"",
          "00000000-0000-0000-0000-000000000000",
          "01234567-89AB-4def-89ab-0123456789ab",
          "01234567089ab-4def-89ab-0123456789ab",
          "01234567-89ab-4def-89ab-0123456789ag"})
    {
        Reject<std::invalid_argument>([&] { SetObjectField(icon, "visual.asset_id", bad); });
    }
    Reject<std::invalid_argument>([&] { SetObjectField(icon, "visual.asset_id", nullptr); });
    Reject<std::invalid_argument>(
        [&] { SetObjectField(icon, "visual", Json{{"kind", "sprite"}, {"asset", ""}, {"asset_id", first.value}}); });
    Check(Revision(scene) == legacy);
    SetObjectField(icon, "visual.asset_id", first.value);
    Check(icon.visual->asset.empty() && icon.visual->asset_id == first);
    Check(OverrideFields(scene, icon.id) == std::vector<std::string>{"visual.asset_id"});
    const auto revision = SaveScene(path, scene);
    Check(revision != legacy && revision == Revision(scene));
    auto loaded = LoadScene(path);
    Check(Revision(loaded) == revision && SaveScene(path, loaded, revision) == revision);
    auto doc = SceneDocument(loaded);
    auto& value = doc.at("instances").at(0).at("overrides").at("icon").at("visual").at("value");
    Check(!value.contains("asset") && value.at("asset_id") == first.value);
    value["asset"] = "bad.png";
    Reject<std::invalid_argument>([&] { SceneFromJson(doc); });
    value.erase("asset");
    doc["prefabs"]["sign"]["objects"][0]["visual"]["rotation"] = 2;
    auto updated = SceneFromJson(doc);
    Check(updated.objects.front().visual->asset_id == first && Near(updated.objects.front().visual->rotation, 2));
    RevertOverride(scene, "left/icon", "visual.asset_id");
    Check(Revision(scene) == legacy);
    SetObjectField(loaded.objects.front(), "visual.rotation", 1);
    ApplyOverride(loaded, "left/icon", "visual.asset_id");
    Check(loaded.objects.back().visual->asset_id == first && Near(loaded.objects.back().visual->rotation, 0));
    Check(OverrideFields(loaded, "left/icon") == std::vector<std::string>{"visual.rotation"});
    SetObjectField(loaded.objects.front(), "visual.asset", "new.png");
    Check(!loaded.objects.front().visual->asset_id);
    RevertOverride(loaded, "left/icon", "visual.asset");
    Check(loaded.objects.front().visual->asset_id == first);
    SetObjectField(loaded.objects.front(), "visual.asset_id", second.value);
    ApplyOverride(loaded, "left/icon", "visual.asset_id");
    Check(loaded.objects.back().visual->asset_id == second);
    const auto promoted = SaveScene(path, loaded);
    Check(Revision(LoadScene(path)) == promoted);
    loaded.objects.front().visual->asset = "ambiguous.png";
    Reject<std::invalid_argument>([&] { SaveScene(path, loaded); });
    Check(Revision(LoadScene(path)) == promoted);
}

void TestGraph()
{
    auto scene = SceneFromJson(Json::parse(R"({
        "name":"Rooms","objects":[
        {"id":"lens","name":"Lens","parent":"lamp","position":[1,0,0]},
        {"id":"lamp","name":"Lamp","parent":"a","position":[2,0,0]},
        {"id":"a","name":"A","position":[10,0,0]},
        {"id":"b","name":"B","position":[30,0,0],"enabled":false}]
    })"));
    Check(Near(WorldPosition(scene, scene.objects[0]).x(), 13));
    Check(Active(scene, scene.objects[0]));
    auto before = SceneJson(scene);
    Reject([&] { Reparent(scene, "a", "lens"); });
    Check(before == SceneJson(scene));
    Reparent(scene, "lamp", "b");
    Check(Near(scene.objects[1].position.x(), -18));
    Check(Near(WorldPosition(scene, scene.objects[0]).x(), 13));
    Check(!Active(scene, scene.objects[0]));
    Reparent(scene, "lamp", "a", false);
    Check(Near(WorldPosition(scene, scene.objects[0]).x(), -7));
    Reject([&] { Reparent(scene, "lamp", "missing"); });
    scene.objects.push_back(scene.objects[0]);
    Reject([&] { Validate(scene); });
}

void TestTransforms(const std::filesystem::path& path)
{
    auto scene = SceneFromJson(Json::parse(R"({
        "name":"Gallery","objects":[
        {"id":"lens","name":"Lens","parent":"lamp","position":[1,0,0]},
        {"id":"lamp","name":"Lamp","parent":"a","position":[2,0,0]},
        {"id":"a","name":"A","position":[10,0,0],"scale":[2,3,1],"rotation":[0,0,1,1]},
        {"id":"b","name":"B","position":[30,0,0],"rotation":[1,0,0,1]}]
    })"));
    auto check = [](const TransformFrame& a, const TransformFrame& b)
    {
        Check(
            (a.position - b.position).Length() < 1.e-4f && (a.x - b.x).Length() < 1.e-4f &&
            (a.y - b.y).Length() < 1.e-4f && (a.z - b.z).Length() < 1.e-4f);
    };
    auto distant = scene;
    distant.objects[2].rotation = {};
    distant.objects[2].scale = {1, 1, 1};
    distant.objects[2].position.x() = 1.e8f;
    distant.objects[1].position.x() = -1.e8f;
    check(WorldFrame(distant, distant.objects[0]), ResolveHierarchy(distant).front().frame);
    Reparent(distant, "lens", "");
    Check(Near(distant.objects[0].position.x(), 1));
    Reject([&] { Reparent(distant, "lens", "a"); });
    Check(distant.objects[0].parent.empty());
    for (const auto q : {Quaternion{.xyz = {0, 0, 1}, .w = 11}, Quaternion{.xyz = {0, 0, -1}, .w = 0}})
    {
        distant.objects[0].rotation = q;
        SaveScene(path, distant);
        Check(SceneDocument(distant) == SceneDocument(LoadScene(path)));
    }
    distant.objects[2].position = {};
    distant.objects[2].scale = {1.e6f, 1, 1};
    distant.objects[0].rotation = {.xyz = {0, 0, 2.5e-12f}, .w = 1};
    Reject([&] { Reparent(distant, "lens", "a"); });
    Check(distant.objects[0].parent.empty());
    const auto before = WorldFrame(scene, scene.objects[0]);
    Check(Near(before.position.x(), 10) && Near(before.position.y(), 6));
    check(before, ResolveHierarchy(scene).front().frame);
    Reparent(scene, "lamp", "b");
    check(before, WorldFrame(scene, scene.objects[0]));
    SaveScene(path, scene);
    auto loaded = LoadScene(path);
    check(before, ResolveHierarchy(loaded).front().frame);
    Check(SceneDocument(scene) == SceneDocument(loaded));
    Reject([&] { SetObjectField(scene.objects[1], "rotation", Json::array({0, 0, 0, 0})); });
    scene.objects[2].scale = {0, 1, 1};
    auto original = SceneDocument(scene);
    Reject([&] { Reparent(scene, "lamp", "a"); });
    Check(original == SceneDocument(scene));
    scene.objects[2].scale = {1, 2, 1};
    scene.objects[2].rotation = Quaternion::FromEuler({0, 0, .7f});
    original = SceneDocument(scene);
    Reject([&] { Reparent(scene, "lamp", "a"); });
    Check(original == SceneDocument(scene));
    Reparent(scene, "lamp", "a", false);
    Check(scene.objects[1].parent == "a");
    for (auto angles : {V3{3.14f, 0, 0}, V3{0, 3.14f, 0}, V3{0, 0, 3.14f}, V3{.3f, .4f, .5f}})
    {
        const auto basis = Basis::Rotation(Quaternion::FromEuler(angles));
        const auto pose = TransformFrame::From({1, 2, 3}, basis.Scaled({-1, 2, 3}));
        const auto local = RelativePose({}, pose);
        check(pose, TransformFrame::From(local.basis.position, Basis::Rotation(local.Rotation()).Scaled(local.scale)));
    }
}

void TestFiles(const std::filesystem::path& path)
{
    std::ofstream(path) << R"({"name":"A","objects":[]})";
    auto first = LoadScene(path);
    const auto original = Revision(first);
    const auto written = SaveScene(path, first, original);
    Check(written != original);
    auto second = LoadScene(path);
    Check(Revision(second) == written);
    second.name = "B";
    const auto later = SaveScene(path, second, written);
    first.name = "C";
    Reject<StaleRevision>([&] { SaveScene(path, first, written); });
    Check(later != written && Revision(LoadScene(path)) == later);

    auto scene = SceneFromJson(Json::parse(R"({"name":"Scene","objects":[{"id":"player","name":"Player"}]})"));
    SaveScene(path, scene);
    auto loaded = LoadScene(path);
    Check(SceneJson(scene) == SceneJson(loaded));
    const auto initial = Revision(loaded);
    SaveScene(path, loaded, initial);
    Check(Revision(LoadScene(path)) == initial);
    loaded.objects[0].speed = 3;
    SaveScene(path, loaded, initial);
    Reject<StaleRevision>([&] { SaveScene(path, scene, initial); });
    Check(Near(LoadScene(path).objects[0].speed, 3));
    const auto current = Revision(LoadScene(path));
    std::ofstream(path, std::ios::app) << " ";
    Reject<StaleRevision>([&] { SaveScene(path, scene, current); });
    loaded.objects[0].speed = std::numeric_limits<float>::infinity();
    Reject([&] { SaveScene(path, loaded); });
    Check(Near(LoadScene(path).objects[0].speed, 3));

    for (const auto* invalid :
         {R"({"name":"a","name":"b","objects":[]})",
          R"({"name":"a","objects":[],"version":2})",
          R"({"name":"a","objects":[],"unknown":true})",
          R"({"name":"a","objects":[{"id":"m","name":"M","speed":"2"}]})",
          R"({"name":"a","objects":[{"id":"m","name":"M","position":[0,0]}]})",
          R"({"name":"a","objects":[{"id":"m","name":"M","parent":"absent"}]})"})
    {
        std::ofstream(path) << invalid;
        Reject([&] { LoadScene(path); });
    }
}

void TestPrefabFields(const std::filesystem::path& path, const SceneContext& context)
{
    auto scene = SceneFromJson(
        Json::parse(R"({
        "name":"Hall","objects":[],
        "prefabs":{
          "lamp":{"objects":[{"id":"lens","name":"Lens","properties":{"intensity":2,"colour":1},
              "components":{"charge":{"type":"charge","version":2,"fields":{"left":3,"max":10}}}}]},
          "room":{"objects":[{"id":"base","name":"Base"}],
             "instances":[{"id":"lamp","prefab":"lamp","parent":"base"}]}
        },
        "instances":[{"id":"left","prefab":"room"},{"id":"right","prefab":"room"}]
    })"),
        context);
    SetObjectField(scene.objects[1], "properties.intensity", 4);
    SetObjectField(scene.objects[1], "components.charge.left", 7, context);
    auto doc = SceneDocument(scene);
    auto& lens = doc["prefabs"]["lamp"]["objects"][0];
    lens["name"] = "Glass";
    lens["properties"]["colour"] = 8;
    lens["components"]["charge"]["fields"]["max"] = 12;
    auto merged = SceneFromJson(doc, context);
    SaveScene(path, merged);
    Check(SceneDocument(LoadScene(path, context)) == SceneDocument(merged));
    for (auto index : {1u, 3u})
    {
        const auto& item = merged.objects[index];
        Check(item.name == "Glass" && Near(item.properties.at("colour"), 8));
        Check(Near(item.properties.at("intensity"), index == 1 ? 4 : 2));
        const auto fields = ComponentFields(item).at("charge");
        Check(fields.at("max") == 12 && fields.at("left") == (index == 1 ? 7 : 3));
    }

    auto mapped = merged;
    SetObjectField(mapped.objects[1], "components.charge.weights", Json{{"ice", 2}}, context);
    ApplyOverride(mapped, "left/lamp/lens", "components.charge.weights");
    Check(ComponentFields(mapped.objects[3]).at("charge").at("weights").at("ice") == 2);
    SetObjectField(mapped.objects[1], "components.charge.weights", Json{{"sun", 3}}, context);
    RevertOverride(mapped, "left/lamp/lens", "components.charge.weights");
    Check(ComponentFields(mapped.objects[1]).at("charge").at("weights").at("ice") == 2);

    auto partial = merged;
    SetObjectField(partial.objects[1], "components.charge.label", "Spare", context);
    Check(OverrideFields(partial, "left/lamp/lens").size() == 3);
    ApplyOverride(partial, "left/lamp/lens", "components.charge.left");
    Check(ComponentFields(partial.objects[3]).at("charge").at("left") == 7);
    Check(ComponentFields(partial.objects[3]).at("charge").at("label") == "Charge");
    Check(Near(partial.objects[3].properties.at("intensity"), 2));
    RevertOverride(partial, "left/lamp/lens", "components.charge.label");
    Check(OverrideFields(partial, "left/lamp/lens") == std::vector<std::string>{"properties.intensity"});
    Reject([&] { ApplyOverride(partial, "left/lamp/lens", "properties.missing"); });
    DetachComponent(partial.objects[1], "charge");
    RevertOverride(partial, "left/lamp/lens", "components.charge");
    Check(ComponentFields(partial.objects[1]).at("charge").at("left") == 7);
    SetObjectField(partial.objects[1], "components.charge.max", 15, context);
    SetObjectField(partial.objects[1], "components.charge.left", 14, context);
    const auto unchanged = SceneDocument(partial);
    Reject([&] { ApplyOverride(partial, "left/lamp/lens", "components.charge.left"); });
    Reject([&] { RevertOverride(partial, "left/lamp/lens", "components.charge.max"); });
    Check(SceneDocument(partial) == unchanged);

    lens["properties"]["intensity"] = 3;
    try
    {
        SceneFromJson(doc, context);
        Check(false);
    }
    catch (const std::invalid_argument& error)
    {
        Check(
            std::string_view(error.what())
                .contains("left/lamp/lens.properties.intensity (base 2.0, inherited 3.0, local 4.0)"));
    }
    lens["properties"].erase("intensity");
    Reject([&] { SceneFromJson(doc, context); });
    lens["properties"]["intensity"] = 4;
    Check(!SceneDocument(SceneFromJson(doc, context))["instances"][0]["overrides"]["lamp/lens"].contains("properties"));
    lens["components"]["charge"]["fields"]["max"] = 5;
    Reject([&] { SceneFromJson(doc, context); });
    lens.erase("components");
    Reject([&] { SceneFromJson(doc, context); });

    ApplyOverrides(merged, "left/lamp/lens");
    auto nested = SceneDocument(merged);
    nested["prefabs"]["lamp"]["objects"][0]["properties"]["colour"] = 9;
    auto updated = SceneFromJson(nested, context);
    SetObjectField(updated.objects[1], "properties.intensity", 6);
    ApplyOverrides(updated, "left/lamp/lens");
    auto promoted = SceneDocument(updated);
    promoted["prefabs"]["lamp"]["objects"][0]["properties"]["colour"] = 10;
    const auto result = SceneFromJson(promoted, context);
    Check(Near(result.objects[3].properties.at("colour"), 10) && Near(result.objects[3].properties.at("intensity"), 6));
}

void TestVariantFields(const std::filesystem::path& path)
{
    std::ofstream(path) << R"({
        "name":"Workshop","objects":[],
        "prefabs":{
          "lamp":{"objects":[{"id":"lens","name":"Lens","speed":4},{"id":"tip","parent":"lens","name":"Tip","speed":4}]},
          "light":{"objects":[{"id":"bulb","name":"Bulb"}]},
          "room":{"objects":[{"id":"base","name":"Base"}],
            "instances":[{"id":"lamp","parent":"base","prefab":"lamp",
              "overrides":{"tip":{"speed":{"base":2,"value":4}}}}]},
          "variant":{"base":"room","objects":[],
            "instances":[{"id":"lamp","parent":"base","prefab":"light"}],
            "overrides":{"lamp/tip":{"speed":{"base":2,"value":4}}}}
        },
        "instances":[{"id":"one","prefab":"variant"},{"id":"two","prefab":"room"}]
    })";
    auto scene = LoadScene(path);
    const auto before = Revision(scene);
    auto& lens = *std::ranges::find(scene.objects, "one/lamp/lens", &Object::id);
    lens.speed = 5;
    RevertOverride(scene, "one/lamp/lens", "speed");
    Check(Revision(scene) == before);
    lens.speed = 6;
    ApplyOverride(scene, "one/lamp/lens", "speed");
    auto doc = SceneDocument(scene);
    auto& definitions = doc.at("prefabs");
    Check(definitions.at("variant").at("overrides").at("lamp/lens").at("speed").at("value") == 6);
    Check(!definitions.at("variant").at("overrides").contains("lamp/tip"));
    Check(!definitions.at("room").at("instances").at(0).contains("overrides"));
    definitions.at("lamp").at("objects").erase(1);
    auto updated = SceneFromJson(doc);
    Check(Near(std::ranges::find(updated.objects, "two/lamp/lens", &Object::id)->speed, 4));
}

void TestPrefabs(const std::filesystem::path& path)
{
    auto json = Json::parse(R"({
        "name":"Hall","objects":[],
        "prefabs":{
          "lamp":{"objects":[{"id":"lens","name":"Lens","speed":2}]},
          "room":{"objects":[{"id":"base","name":"Base"}],
             "instances":[{"id":"lamp","prefab":"lamp","parent":"base"}]}
        },
        "instances":[
          {"id":"left","prefab":"room","overrides":{"lamp/lens":{"speed":{"base":2,"value":4}}}},
          {"id":"right","prefab":"room"}
        ]
    })");
    auto scene = SceneFromJson(json);
    Check(scene.objects.size() == 4);
    Check(scene.objects[1].id == "left/lamp/lens" && scene.objects[1].parent == "left/base");
    Check(Near(scene.objects[1].speed, 4) && Near(scene.objects[3].speed, 2));
    scene.objects[1].speed = 5;
    SaveScene(path, scene);
    auto loaded = LoadScene(path);
    Check(SceneJson(loaded) == SceneJson(scene));
    Check(
        Json::parse(std::ifstream(path))
            .at("instances")
            .at(0)
            .at("overrides")
            .at("lamp/lens")
            .at("speed")
            .at("value") == 5);
    Check(IsPrefabObject(loaded, "left/lamp/lens"));
    Reject([&] { Reparent(loaded, "left/lamp/lens", "right/base"); });
    RevertOverrides(loaded, "left/lamp/lens");
    Check(Near(loaded.objects[1].speed, 2));
    ApplyOverrides(scene, "left/lamp/lens");
    Check(Near(scene.objects[1].speed, 5) && Near(scene.objects[3].speed, 5));
    scene.objects[1].speed = 6;
    scene.objects[3].speed = 7;
    const auto before = SceneDocument(scene);
    Reject([&] { ApplyOverrides(scene, "left/lamp/lens"); });
    Check(SceneDocument(scene) == before);
    Unpack(scene, "left/lamp/lens");
    Check(!IsPrefabObject(scene, "left/lamp/lens") && IsPrefabObject(scene, "right/lamp/lens"));
    SaveScene(path, scene);
    Check(SceneDocument(LoadScene(path)) == SceneDocument(scene));
    auto variant = json;
    variant["prefabs"]["blue"] = Json::parse(R"({
        "base":"room","objects":[{"id":"flag","name":"Flag","parent":"base"}],
        "removed":["lamp/lens"],"overrides":{"base":{"name":{"base":"Base","value":"Blue"}}}
    })");
    variant["instances"][1]["prefab"] = "blue";
    auto edited = SceneFromJson(variant);
    Check(edited.objects[2].id == "right/flag" && edited.objects[3].name == "Blue");
    edited.objects[3].speed = 9;
    ApplyOverrides(edited, "right/base");
    Check(Near(edited.objects[3].speed, 9));
    Check(SceneDocument(edited).at("prefabs").at("blue").at("overrides").at("base").at("speed").at("value") == 9);
    variant["prefabs"]["blue"]["removed"] = {"missing"};
    Reject([&] { SceneFromJson(variant); });
    json["prefabs"]["lamp"]["objects"][0]["speed"] = 3;
    Reject([&] { SceneFromJson(json); });
    json["prefabs"]["lamp"]["objects"][0]["speed"] = 0.77;
    json["instances"][0]["overrides"]["lamp/lens"]["speed"]["base"] = 0.77;
    Check(Near(SceneFromJson(json).objects[1].speed, 4));
    json["instances"][0].erase("overrides");
    json["prefabs"]["room"]["instances"][0]["prefab"] = "room";
    Reject([&] { SceneFromJson(json); });
}

void TestInstanceStructure(const std::string& path)
{
    auto json = Json::parse(R"({
      "name":"Room","objects":[{"id":"local","name":"Extra","parent":"left/lamp/glass"}],
      "prefabs":{
        "lamp":{"objects":[{"id":"glass","name":"Glass"},{"id":"tip","name":"Tip","parent":"glass"}]},
        "fixture":{"objects":[{"id":"root","name":"Root"},{"id":"arm","name":"Arm","parent":"root","position":[2,0,0]},
          {"id":"stand","name":"Stand","parent":"root"}],
          "instances":[{"id":"lamp","prefab":"lamp","parent":"root"}]}},
      "instances":[{"id":"left","prefab":"fixture"},{"id":"right","prefab":"fixture"}]
    })");
    auto scene = SceneFromJson(json);
    const auto lens = "left/lamp/glass";
    Reparent(scene, lens, "left/arm");
    Check(Near(WorldPosition(scene, scene.objects.front()).x(), 0));
    auto document = SceneDocument(scene);
    Check(
        document.at("instances")[0]["overrides"]["lamp/glass"]["parent"] ==
        Json::parse(R"({"base":"root","value":"arm"})"));
    Check(!document.at("instances")[1].contains("overrides"));
    Reject([&] { ApplyOverrides(scene, lens); });
    Reject([&] { Reparent(scene, "left/arm", lens); });
    Check(SceneDocument(scene) == document);
    DeleteSubtree(scene, "left/stand");
    document = SceneDocument(scene);
    document["prefabs"]["fixture"]["instances"][0]["parent"] = "stand";
    std::ofstream(path) << document;
    Reject([&] { LoadScene(path); });
    auto review = ReviewPrefabs(path);
    Check(!review.scene && review.conflicts.size() == 1 && review.conflicts.front().field == "left/lamp/glass.parent");
    Reject([&] { (void)ReviewPrefabs(path, {false}); });
    scene = ReviewPrefabs(path, {true}).scene.value();
    auto before = SceneDocument(scene);
    Reject([&] { RevertOverride(scene, lens, "parent"); });
    Reject([&] { RevertOverrides(scene, lens); });
    Check(SceneDocument(scene) == before);
    SaveScene(path, scene, review.revision);
    scene = LoadScene(path);
    RestorePrefabObject(scene, "left/stand");
    RevertOverride(scene, lens, "parent");
    DeleteSubtree(scene, "left/stand");
    Check(!IsPrefabObject(scene, lens) && IsPrefabObject(scene, "right/lamp/glass"));
    Check(std::ranges::find(scene.objects, "local", &Object::id) == scene.objects.end());
    Check(RemovedPrefabObjects(scene, "left/root").size() == 3);
    Reject([&] { RestorePrefabObject(scene, lens); });
    RestorePrefabObject(scene, "left/stand");
    RestorePrefabObject(scene, lens);
    RestorePrefabObject(scene, "left/lamp/tip");
    Check(RemovedPrefabObjects(scene, "left/root").empty());
    DeleteSubtree(scene, "left/root");
    Check(SceneDocument(scene).at("instances").size() == 1 && IsPrefabObject(scene, "right/root"));
    for (const auto& removed : {Json{"arm", "arm"}, Json{"root"}, Json{"absent"}})
    {
        json["instances"][0]["removed"] = removed;
        Reject([&] { SceneFromJson(json); });
    }
    json["instances"][0]["removed"] = {"arm"};
    json["objects"].push_back({{"id", "left/arm"}, {"name", "Impostor"}});
    Reject([&] { SceneFromJson(json); });
}

void TestReservedIds()
{
    auto doc = Json::parse(R"({
        "name":"Workshop","objects":[],
        "prefabs":{
            "L":{"objects":[{"id":"root","name":"Root"},
                {"id":"arm","name":"Arm","parent":"root"},{"id":"tip","name":"Tip","parent":"arm"}]},
            "P":{"objects":[{"id":"r","name":"Room"},{"id":"lamp/arm","name":"Impostor","parent":"r"}],
                "instances":[{"id":"lamp","prefab":"L","parent":"r","removed":["arm"]}]}
        },
        "instances":[{"id":"i","prefab":"P"}]
    })");
    Reject<std::invalid_argument>([&] { SceneFromJson(doc); });

    auto& room = doc["prefabs"]["P"];
    room["objects"].erase(1);
    room["instances"][0]["removed"] = {"arm", "tip"};
    auto valid = SceneFromJson(doc);
    Check(RemovedPrefabObjects(valid, "i/r").empty());
    Check(SceneDocument(valid).at("prefabs") == doc.at("prefabs"));
    doc["objects"].push_back({{"id", "i/lamp/arm"}, {"name", "Outer impostor"}});
    Reject<std::invalid_argument>([&] { SceneFromJson(doc); });
    doc["objects"].clear();

    auto& variant = doc["prefabs"]["V"];
    variant = Json::parse(R"({"base":"P","objects":[{"id":"lamp/tip","name":"Tip","parent":"r"}]})");
    Reject<std::invalid_argument>([&] { SceneFromJson(doc); });
    variant = Json::parse(R"({"base":"L","removed":["arm"],"objects":[{"id":"arm","name":"Arm","parent":"root"}]})");
    Reject<std::invalid_argument>([&] { SceneFromJson(doc); });

    variant["objects"].clear();
    variant["removed"] = {"arm", "tip"};
    doc["instances"].push_back({{"id", "j"}, {"prefab", "V"}});
    doc["objects"].push_back({{"id", "other/arm"}, {"name", "Independent"}});
    Check(SceneFromJson(doc).objects.size() == 4);
    doc["objects"][0]["id"] = "j/arm";
    Reject<std::invalid_argument>([&] { SceneFromJson(doc); });
}

struct Fixture
{
    std::string directory = "/tmp/keke-scene-XXXXXX";
    Fixture()
    {
        if (!mkdtemp(directory.data())) throw std::runtime_error("Cannot create fixture");
    }
    ~Fixture()
    {
        std::error_code ec;
        std::filesystem::remove_all(directory, ec);
    }
};
}  // namespace

void TestPrefabConflicts(const SceneContext& context);

}  // namespace keke::tests

int main()
{
    keke::tests::Fixture fixture;
    auto context = keke::tests::TestSchema(fixture.directory + "/schema.json");
    keke::tests::TestPrefabConflicts(context);
    keke::tests::TestReservedIds();
    keke::tests::TestInstanceStructure(fixture.directory + "/structure.json");
    keke::tests::TestVisualIdentity(fixture.directory + "/visual.json");
    keke::tests::TestGraph();
    keke::tests::TestTransforms(fixture.directory + "/poses.json");
    keke::tests::TestFiles(fixture.directory + "/scene.json");
    keke::tests::TestPrefabFields(fixture.directory + "/fields.json", context);
    keke::tests::TestVariantFields(fixture.directory + "/variant.json");
    keke::tests::TestPrefabs(fixture.directory + "/nested.json");
    std::cout << "Scene tests passed\n";
}
