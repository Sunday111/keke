#include <barrier>
#include <fstream>
#include <future>
#include <iostream>
#include <keke_assets/catalogue.hpp>
#include <nlohmann/json.hpp>
#include <random>
#include <stdexcept>

namespace
{
namespace fs = std::filesystem;

void Check(bool valid, std::string_view message)
{
    if (!valid) throw std::runtime_error(std::string(message));
}

void Reject(auto operation)
{
    try
    {
        operation();
    }
    catch (const std::invalid_argument&)
    {
        return;
    }
    throw std::runtime_error("Expected invalid operation to be rejected");
}

struct Fixture
{
    fs::path root = fs::temp_directory_path() / ("keke-assets-" + std::to_string(std::random_device{}()));
    Fixture() { Check(fs::create_directory(root), "test directory"); }
    ~Fixture()
    {
        std::error_code ignored;
        fs::remove_all(root, ignored);
    }
};

void SetDependency(const fs::path& meta, const std::string& id)
{
    auto value = nlohmann::json::parse(std::ifstream(meta));
    value["dependencies"] = {id};
    std::ofstream(meta) << value;
}

std::string Bytes(const fs::path& path)
{
    std::ifstream file(path, std::ios::binary);
    Check(file.is_open(), "read fixture");
    return {std::istreambuf_iterator<char>(file), {}};
}

std::string TooDeep()
{
    return std::string(70, '[') + "0" + std::string(70, ']');
}

void CheckNestedDocuments()
{
    Fixture test;
    const auto& root = test.root;
    const auto room = root / "room";
    fs::create_directory(room);
    const auto scene = room / "scene.json";
    keke::Catalogue catalogue(root);
    const auto create = [&](const fs::path& path)
    {
        std::ofstream(root / path) << "P6\n1 1\n255\nRGB";
        return catalogue.Import(path);
    };
    const auto local = create("room/a.ppm");
    const auto separate = create("a.ppm");
    std::ofstream(scene) << R"({"objects":[{"visual":{"asset":"a.ppm"}}]})";
    Reject([&] { catalogue.Move(local.id, "room/moved.ppm"); });
    catalogue.Move(separate.id, "moved.ppm");
    std::ofstream(scene)
        << R"({"instances":[{"overrides":{"object":{"visual":{"base":{"asset":"a.ppm"},"value":null}}}}]})";
    Reject([&] { catalogue.Move(local.id, "room/moved.ppm"); });
    fs::remove(scene);
    const auto required = room / "required-assets.json";
    std::ofstream(required) << R"(["a.ppm"])";
    Check(catalogue.Validate().empty(), "nested game manifest uses local path");
    Reject([&] { catalogue.Move(local.id, "room/moved.ppm"); });
    fs::remove(required);

    const auto middle = create("room/b.ppm");
    SetDependency(room / "b.ppm.meta.json", local.id);
    catalogue.Import(middle.path);
    const auto top = create("room/c.ppm");
    SetDependency(room / "c.ppm.meta.json", middle.id);
    catalogue.Import(top.path);
    const nlohmann::json visual = {{"asset_id", top.id}};
    std::ofstream(scene) << nlohmann::json{{"objects", {{{"visual", visual}}}}};
    Reject([&] { catalogue.Move(top.id, "outside.ppm"); });
    Reject([&] { catalogue.Move(middle.id, "outside.ppm"); });
    Reject([&] { catalogue.Move(local.id, "room2/a.ppm"); });
    std::ofstream(scene) << nlohmann::json{{"overrides", {{"node", {{"visual", {{"value", visual}}}}}}}};
    Reject([&] { catalogue.Move(local.id, "outside.ppm"); });
    catalogue.Move(local.id, "room/inside/a.ppm");
    Check(catalogue.Validate().empty(), "ID reference survives a move in the same subtree");
}

void CheckJsonLimits()
{
    Fixture test;
    const auto& root = test.root;
    std::ofstream(root / "a.ppm") << "P6\n1 1\n255\nRGB";
    keke::Catalogue catalogue(root);
    const auto asset = catalogue.Import("a.ppm");
    const auto move = [&]
    {
        catalogue.Move(asset.id, "b.ppm");
    };
    const auto scene = root / "scene.json";
    std::ofstream(scene) << R"({"objects":[{"visual":{"asset":"a.ppm"}}],"objects":[]})";
    Reject(move);
    std::ofstream(scene) << TooDeep();
    Reject(move);
    fs::remove(scene);
    fs::create_directories(root / ".keke");
    std::ofstream(root / ".keke" / "cache.json") << TooDeep();

    const auto meta = root / "a.ppm.meta.json";
    const auto original = Bytes(meta);
    std::ofstream(meta) << R"({"settings":{},)" << original.substr(1);
    Reject(move);
    std::ofstream(meta) << R"({"extra":)" << TooDeep() << "," << original.substr(1);
    Reject(move);
    std::ofstream(meta) << original;
    move();
    Check(catalogue.Validate().empty(), "unrelated cache data ignored");
}

void CheckRecovery()
{
    Fixture test;
    const auto& root = test.root;
    keke::Catalogue existing(root);
    Check(fs::is_empty(root), "opening a catalogue creates no state");
    const auto from = root / "ink.ppm";
    const auto meta = root / "ink.ppm.meta.json";
    const auto to = root / "art/ink.ppm";
    const auto moved_meta = root / "art/ink.ppm.meta.json";
    const auto pending = root / ".keke-move.pending";
    const auto committed = root / ".keke-move.committed";
    fs::create_directory(to.parent_path());
    std::ofstream(from) << "P6\n1 1\n255\nRGB";
    const auto ink = existing.Import("ink.ppm");
    const auto revision = existing.Revision();
    const auto source = Bytes(from);
    const auto metadata = Bytes(meta);
    const nlohmann::json record =
        {{"version", 1}, {"from", "ink.ppm"}, {"to", "art/ink.ppm"}, {"id", ink.id}, {"source_size", source.size()}};
    const auto backup = record.dump() + "\n" + source + metadata;
    const auto restart = [&]
    {
        return keke::Catalogue(root);
    };

    std::ofstream(pending) << TooDeep() << "\n" << source << metadata;
    Reject(restart);
    std::ofstream(pending) << R"({"version":1,)" << backup.substr(1);
    Reject(restart);
    std::ofstream(pending) << record.dump() << "\n" << source << R"({"settings":{},)" << metadata.substr(1);
    Reject(restart);
    Check(fs::exists(pending) && Bytes(from) == source && Bytes(meta) == metadata, "invalid journal retained");

    for (int renames = 0; renames <= 2; ++renames)
    {
        std::ofstream(pending) << backup;
        if (renames >= 1) fs::rename(from, to);
        if (renames == 2) fs::rename(meta, moved_meta);
        Check(restart().Revision() == revision && !fs::exists(pending), "pending transaction restored");
        Check(
            Bytes(from) == source && Bytes(meta) == metadata && !fs::exists(to) && !fs::exists(moved_meta),
            "rollback restores the exact source and sidecar");
    }

    std::ofstream(pending) << backup;
    fs::rename(from, to);
    std::ofstream(from) << "other";
    Reject(restart);
    Check(Bytes(from) == "other" && Bytes(to) == source && Bytes(pending) == backup, "collision preserved");
    fs::remove(from);
    std::ofstream(meta) << "other";
    Reject(restart);
    Check(Bytes(to) == source && Bytes(meta) == "other" && Bytes(pending) == backup, "edited sidecar preserved");
    std::ofstream(meta) << metadata;
    Check(existing.Revision() == revision, "existing reader recovers after another writer exits");

    std::ofstream(pending) << backup;
    fs::rename(from, to);
    fs::rename(meta, moved_meta);
    fs::rename(pending, committed);
    std::ofstream(to) << "other";
    Reject(restart);
    Check(
        Bytes(to) == "other" && Bytes(moved_meta) == metadata && Bytes(committed) == backup,
        "edited source preserved");
    std::ofstream(to) << source;
    Check(restart().List().at(0).path == "art/ink.ppm" && !fs::exists(committed), "committed move retained");
    Check(existing.Validate().empty() && !fs::exists(from) && !fs::exists(meta), "committed pair remains valid");

    fs::create_symlink(to, pending);
    Reject(restart);
    fs::remove(pending);
    std::ofstream(pending) << "broken";
    Reject(restart);
    Check(Bytes(pending) == "broken" && Bytes(to) == source, "corrupt journal preserved");
    fs::remove(pending);
    fs::create_symlink(root / "absent", meta);
    Reject([&] { existing.Move(ink.id, "ink.ppm"); });
    fs::remove(meta);
    fs::create_directory_symlink(root / "art", root / "link");
    Reject([&] { existing.Move(ink.id, "link/next.ppm"); });
    Check(!fs::exists(root / "art/next.ppm"), "symlink destination untouched");
}

void CheckConcurrentMoves()
{
    Fixture test;
    const auto& root = test.root;
    std::ofstream(root / "ink.ppm") << "P6\n1 1\n255\nRGB";
    keke::Catalogue catalogue(root);
    const auto ink = catalogue.Import("ink.ppm");
    const auto revision = catalogue.Revision();
    std::barrier start(2);
    const auto move = [&](const char* destination)
    {
        start.arrive_and_wait();
        try
        {
            catalogue.Move(ink.id, destination, revision);
            return true;
        }
        catch (const keke::AssetConflict&)
        {
            return false;
        }
    };
    auto first = std::async(std::launch::async, move, "first.ppm");
    auto second = std::async(std::launch::async, move, "second.ppm");
    Check(first.get() != second.get(), "only one writer commits a given revision");
    Check(catalogue.List().size() == 1 && catalogue.Validate().empty(), "concurrent move preserves one valid pair");
}

void Run()
{
    Fixture test;
    const auto& root = test.root;
    keke::Catalogue assets(root);
    constexpr auto triangle = "v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n";
    std::ofstream(root / "tile.obj") << triangle;
    std::ofstream(root / "ink.ppm") << "P6\n1 1\n255\nRGB";
    Check(assets.List().empty() && assets.Validate().size() == 2, "read-only scanning");
    auto before = assets.Revision();
    auto ink = assets.Import("ink.ppm", before);
    Reject([&] { assets.Import("tile.obj", before); });
    auto tile = assets.Import("tile.obj");
    Check(tile.id != ink.id && assets.Validate().empty(), "imported sources");
    auto artifact = assets.Artifact(tile);
    fs::remove(artifact);
    auto rebuilt = assets.Import("tile.obj");
    Check(rebuilt.generation == tile.generation && fs::exists(artifact), "cache regeneration");
    SetDependency(root / "tile.obj.meta.json", ink.id);
    tile = assets.Import("tile.obj");
    Check(
        assets.Dependencies(tile.id) == std::vector{ink.id} &&
            assets.Dependencies(ink.id, true) == std::vector{tile.id},
        "dependency lookups");
    std::ofstream(root / "ink.ppm") << "P6\n1 1\n255\nBAD";
    Check(assets.Validate().size() == 2, "stale propagation");
    Reject([&] { assets.Import("tile.obj"); });
    assets.Import("ink.ppm");
    Check(assets.Import("tile.obj").generation != tile.generation, "dependent generation");
    std::ofstream(root / "scene.json") << R"({"objects":[{"visual":{"asset":"tile.obj"}}]})";
    Reject([&] { assets.Move(tile.id, "renamed.obj"); });
    std::ofstream(root / "scene.json")
        << R"({"instances":[{"overrides":{"a":{"visual":{"base":null,"value":{"asset":"tile.obj"}}}}}]})";
    Reject([&] { assets.Move(tile.id, "renamed.obj"); });
    std::ofstream(root / "required-assets.json") << R"(["tile.obj"])";
    const nlohmann::json object = {{"name", "tile.obj"}, {"id", "tile.obj"}, {"visual", {{"asset_id", tile.id}}}};
    std::ofstream(root / "scene.json") << nlohmann::json{{"objects", {object}}};
    std::ofstream(root / ".keke" / "scene.json") << R"({"objects":[{"visual":{"asset":"tile.obj"}}]})";
    Reject([&] { assets.Move(tile.id, "renamed.obj"); });
    fs::remove(root / "required-assets.json");
    std::ofstream(root / "bad.png") << "\x89PNG\r\n\x1a\n" << std::string(80, 'x');
    std::ofstream(root / "bad.jpg") << "\xff\xd8\xff\xd9";
    Reject([&] { assets.Import("bad.png"); });
    Reject([&] { assets.Import("bad.jpg"); });
    Check(!fs::exists(root / "bad.png.meta.json"), "No publication on failure");
    fs::remove(root / "bad.png");
    fs::remove(root / "bad.jpg");
    auto moved = assets.Move(tile.id, "meshes/new.obj", assets.Revision());
    Check(
        moved.id == tile.id && fs::exists(root / moved.path) && !fs::exists(root / "tile.obj") &&
            assets.Validate().empty(),
        "asset move");
    Reject([&] { assets.Move(tile.id, "../outside.obj"); });
    Reject([&] { assets.Move(tile.id, "dir//double.obj"); });
    Reject([&] { assets.Move(tile.id, R"(dir\backslash.obj)"); });
    Reject([&] { assets.Move(tile.id, "C:/drive.obj"); });
    fs::copy_file(root / moved.path, root / "copy.obj");
    Reject([&] { assets.Move(tile.id, "copy.obj"); });
    fs::copy_file(root / "meshes/new.obj.meta.json", root / "copy.obj.meta.json");
    Reject([&] { (void)assets.List(); });
    fs::remove(root / "copy.obj.meta.json");
    fs::remove(root / "copy.obj");
    std::ofstream(root / moved.path) << "v invalid";
    Reject([&] { assets.Import(moved.path); });
    Check(fs::exists(assets.Artifact(moved)) && !assets.Validate().empty(), "corruption must retain previous artifact");
    SetDependency(root / "ink.ppm.meta.json", tile.id);
    Reject([&] { (void)assets.List(); });
}
}  // namespace

int main()
{
    try
    {
        Run();
        CheckNestedDocuments();
        CheckJsonLimits();
        CheckRecovery();
        CheckConcurrentMoves();
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
