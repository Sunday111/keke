#include <cstdlib>
#include <fstream>
#include <keke_scene/conflicts.hpp>
#include <keke_scene/schema.hpp>
#include <nlohmann/json.hpp>
#include <stdexcept>

namespace keke::tests
{
namespace
{
using Json = nlohmann::json;

void Check(bool ok)
{
    if (!ok) throw std::runtime_error("Prefab conflict review failed");
}

template <class Error = std::invalid_argument>
void Reject(auto action)
{
    try
    {
        action();
    }
    catch (const Error&)
    {
        return;
    }
    throw std::runtime_error("Invalid prefab review was accepted");
}

struct Fixture
{
    std::string directory = "/tmp/keke-review-XXXXXX";
    Fixture()
    {
        if (!mkdtemp(directory.data())) throw std::runtime_error("Cannot create review fixture");
    }
    ~Fixture()
    {
        std::error_code ec;
        std::filesystem::remove_all(directory, ec);
    }
};
}  // namespace

void TestPrefabConflicts(const SceneContext& context)
{
    Fixture fixture;
    const auto path = std::filesystem::path(fixture.directory) / "scene.json";
    auto document = Json::parse(R"({
        "name":"Workshop","objects":[],
        "prefabs":{"light":{"objects":[{"id":"lamp","name":"Lamp",
            "properties":{"colour":5,"intensity":3,"new":8,"remove":7},
            "visual":{"kind":"sprite","asset":"source.png"},
            "components":{"charge":{"type":"charge","version":2,"fields":{"left":4,"max":15}}}}]}},
        "instances":[{"id":"left","prefab":"light","overrides":{"lamp":{
            "components":{
                "base":{"charge":{"type":"charge","version":1,"fields":{"current":2}}},
                "value":{"charge":{"type":"charge","version":2,"fields":{"left":6}}}},
            "properties":{
                "base":{"colour":1,"intensity":2,"gone":5,"remove":2},
                "value":{"colour":1,"intensity":4,"gone":6,"new":9,"local":1}},
            "visual":{
                "base":{"kind":"sprite","asset":"old.png"},
                "value":{"kind":"sprite","asset_id":"01234567-89ab-4def-89ab-0123456789ab"}}
        }}},{"id":"right","prefab":"light"}]
    })");
    const auto bytes = document.dump() + "  \n";
    std::ofstream(path) << bytes;
    Reject([&] { LoadScene(path, context); });
    const auto inherit = ReviewPrefabs(path, {}, {}, context);
    Check(inherit.revision == Fingerprint(bytes) && Revision(inherit.scene.value()) != inherit.revision);
    Check(inherit.conflicts.size() == 6);
    const auto& fields = inherit.conflicts;
    Check(
        fields[0].field == "left/lamp.components.charge.left" && fields[0].base == "2" && fields[0].inherited == "4" &&
        fields[0].local == "6");
    Check(fields[1].inherited == "<absent>" && fields[2].field == "left/lamp.properties.intensity");
    Check(fields[4].base == "<absent>" && fields[3].local == "<absent>");
    Check(fields[5].field == "left/lamp.visual.asset_id");
    const auto plain = SceneJson(inherit.scene.value()).at("objects").at(0);
    Check(plain.at("properties") == Json::parse(R"({"colour":5,"intensity":3,"new":8,"remove":7,"local":1})"));
    Check(plain.at("visual").at("asset") == "source.png");
    Check(ReviewPrefabs(path, std::vector<bool>(7, false), inherit.revision, context).conflicts.size() == 6);
    const auto mixed = ReviewPrefabs(path, {true, true, false, true, true, true}, {}, context);
    const auto objects = SceneJson(mixed.scene.value()).at("objects");
    const auto& lamp = objects.at(0);
    Check(lamp.at("properties") == Json::parse(R"({"colour":5,"intensity":3,"gone":6,"new":9,"local":1})"));
    Check(lamp.at("visual").contains("asset_id") && !lamp.at("visual").contains("asset"));
    const auto& charge = lamp.at("components").at("charge").at("fields");
    Check(charge.at("left") == 6 && charge.at("max") == 15);
    Check(objects.at(1) == SceneJson(inherit.scene.value()).at("objects").at(1));
    Reject([&] { LoadScene(path, context); });
    std::ofstream(path, std::ios::app) << " ";
    Reject<StaleRevision>([&] { (void)ReviewPrefabs(path, {true}, mixed.revision, context); });
    Reject<StaleRevision>([&] { SaveScene(path, mixed.scene.value(), mixed.revision); });
    const auto local = ReviewPrefabs(path, {false, false, true}, {}, context);
    Check(local.revision == Fingerprint(bytes + " "));
    const auto saved = SaveScene(path, local.scene.value(), local.revision);
    Check(SceneDocument(LoadScene(path, context)) == SceneDocument(local.scene.value()));
    Check(ReviewPrefabs(path, {}, {}, context).conflicts.empty() && Revision(LoadScene(path, context)) == saved);

    document["prefabs"]["light"]["objects"][0]["components"]["charge"]["fields"]["max"] = 5;
    std::ofstream(path) << document.dump();
    Reject([&] { (void)ReviewPrefabs(path, {true}, {}, context); });
    Reject([&] { LoadScene(path, context); });

    std::ofstream(path) << R"({
        "name":"Room","objects":[],
        "prefabs":{
            "lamp":{"objects":[{"id":"lens","name":"Lens","speed":3}]},
            "variant":{"base":"lamp","objects":[],"overrides":{"lens":{"speed":{"base":2,"value":4}}}}
        },
        "instances":[
            {"id":"one","prefab":"variant","overrides":{"lens":{"speed":{"base":4,"value":5}}}},
            {"id":"two","prefab":"variant","overrides":{"lens":{"speed":{"base":3,"value":6}}}}
        ]
    })";
    const auto original = ReviewPrefabs(path, {}, {}, context);
    const auto revised = ReviewPrefabs(path, {true}, {}, context);
    Check(original.conflicts.size() == 2 && revised.conflicts.size() == 2);
    Check(
        original.conflicts[0].field == "prefabs.variant.lens.speed" &&
        revised.conflicts[0].field == original.conflicts[0].field);
    Check(original.conflicts[1].field == "one/lens.speed" && revised.conflicts[1].field == "two/lens.speed");
    const auto chosen = ReviewPrefabs(path, {true, true}, {}, context);
    Check(chosen.conflicts[1].field == revised.conflicts[1].field);
    const auto resolved = SaveScene(path, chosen.scene.value(), chosen.revision);
    const auto clean = ReviewPrefabs(path, {}, {}, context);
    Check(clean.conflicts.empty() && clean.revision == resolved && Revision(clean.scene.value()) == resolved);
    const auto items = SceneJson(clean.scene.value()).at("objects");
    Check(items.at(0).at("speed") == 5 && items.at(1).at("speed") == 6);

    std::ofstream(path) << R"({
        "name":"Escapes","objects":[],
        "prefabs":{
            "base":{"objects":[
                {"id":"x","name":"X","properties":{"a.speed":3,"b\\c":3}},
                {"id":"x.properties.a","name":"Child","parent":"x","speed":3}]},
            "v.1\\a":{"base":"base","objects":[],"overrides":{"x.properties.a":{"speed":{"base":2,"value":4}}}}
        },
        "instances":[{"id":"i","prefab":"base","overrides":{
            "x":{"properties":{"base":{"a.speed":2,"b\\c":2},"value":{"a.speed":4,"b\\c":4}}},
            "x.properties.a":{"speed":{"base":2,"value":4}}
        }}]
    })";
    const auto escaped = ReviewPrefabs(path, {}, {}, context);
    Check(escaped.conflicts.size() == 4);
    Check(escaped.conflicts[0].field == R"(prefabs.v\.1\\a.x\.properties\.a.speed)");
    Check(escaped.conflicts[1].field == R"(i/x.properties.a\.speed)");
    Check(escaped.conflicts[2].field == R"(i/x.properties.b\\c)");
    Check(escaped.conflicts[3].field == R"(i/x\.properties\.a.speed)");
}

}  // namespace keke::tests
