#include <fstream>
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
    fs::remove(root / "scene.json");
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
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
