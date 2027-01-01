#include <algorithm>
#include <keke_scene_assets/resolver.hpp>
#include <utility>

namespace keke
{
namespace fs = std::filesystem;

fs::path ContentRoot(const fs::path& directory)
{
    fs::path current;
    for (const auto& part : fs::absolute(directory))
    {
        current /= part;
        if (fs::is_symlink(fs::symlink_status(current)))
        {
            throw std::invalid_argument("Asset root symlink: " + current.string());
        }
    }
    auto root = fs::canonical(directory);
    for (auto parent = root; parent != parent.root_path(); parent = parent.parent_path())
    {
        if (fs::is_regular_file(fs::symlink_status(parent / "scene.json"))) root = parent;
        if (parent.parent_path().filename() == "content" || fs::exists(parent / ".git") ||
            fs::exists(parent / "yae_project.json"))
        {
            break;
        }
    }
    return root;
}

VisualAssetIndex::VisualAssetIndex(std::vector<Asset> entries) : entries_(std::move(entries))
{
    by_id_.reserve(entries_.size());
    by_path_.reserve(entries_.size());
    for (std::size_t i = 0; i < entries_.size(); ++i)
    {
        const auto& asset = entries_[i];
        if (!by_id_.emplace(asset.id, i).second || !by_path_.emplace(asset.path, i).second)
        {
            throw std::invalid_argument("Ambiguous visual asset: " + asset.path.string());
        }
    }
}

const Asset* VisualAssetIndex::Find(const AssetId& id) const
{
    auto it = by_id_.find(id.value);
    return it == by_id_.end() ? nullptr : &entries_[it->second];
}

const Asset* VisualAssetIndex::Find(const fs::path& relative) const
{
    auto it = by_path_.find(relative);
    return it == by_path_.end() ? nullptr : &entries_[it->second];
}

std::vector<fs::path> VisualAssetIndex::Resolve(const Scene& scene) const
{
    std::vector<fs::path> paths(scene.objects.size());
    for (std::size_t i = 0; i < scene.objects.size(); ++i)
    {
        const auto& object = scene.objects[i];
        if (!object.visual) continue;
        const auto& visual = *object.visual;
        ValidateVisual(visual);
        const auto* asset = visual.asset_id ? Find(*visual.asset_id) : Find(visual.asset);
        if (!asset)
        {
            if (visual.asset_id)
            {
                throw std::invalid_argument(object.id + ": missing visual asset ID " + visual.asset_id->value);
            }
            paths[i] = visual.asset;
            continue;
        }
        const auto kind = visual.kind == VisualKind::Sprite ? "texture" : "mesh";
        if (asset->kind != kind)
        {
            throw std::invalid_argument(object.id + ": expected " + kind + " for " + asset->path.string());
        }
        if (asset->stale) throw std::invalid_argument(object.id + ": reimport required for " + asset->path.string());
        paths[i] = asset->path;
    }
    return paths;
}

namespace
{
bool UsesFiles(const Scene& scene)
{
    return std::ranges::any_of(
        scene.objects,
        [](const Object& object)
        { return object.visual && (object.visual->asset_id || !object.visual->asset.empty()); });
}

std::vector<Asset> RestrictToScene(std::vector<Asset> entries, const fs::path& root, const fs::path& directory)
{
    const auto folder = fs::canonical(directory);
    if (root == folder) return entries;
    for (auto& asset : entries) asset.path = (root / asset.path).lexically_relative(folder);
    std::erase_if(entries, [](const Asset& asset) { return asset.path.empty() || *asset.path.begin() == ".."; });
    return entries;
}
}  // namespace

std::vector<Asset> ScopedAssets(const fs::path& directory)
{
    const auto root = ContentRoot(directory);
    return RestrictToScene(Catalogue(root).List(), root, directory);
}

std::vector<fs::path> VisualAssetIndex::CheckFiles(const Scene& scene, const fs::path& base) const
{
    auto paths = Resolve(scene);
    for (std::size_t i = 0; i < paths.size(); ++i)
    {
        if (paths[i].empty()) continue;
        auto path = base;
        for (const auto& part : paths[i])
        {
            path /= part;
            if (fs::is_symlink(fs::symlink_status(path)))
            {
                throw std::invalid_argument(scene.objects[i].id + ": visual symlink " + path.string());
            }
        }
        if (!fs::is_regular_file(path))
        {
            throw std::invalid_argument(
                "Missing or external visual asset on " + scene.objects[i].id + ": " + paths[i].string());
        }
    }
    return paths;
}

std::vector<fs::path> ResolveVisualAssets(const Scene& scene, const fs::path& root)
{
    if (!UsesFiles(scene)) return {};
    return VisualAssetIndex(ScopedAssets(root)).CheckFiles(scene, root);
}

std::string SaveProjectScene(
    const fs::path& file,
    const Scene& scene,
    std::string_view expected_scene,
    std::string_view expected_assets)
{
    if (expected_assets.empty() && !UsesFiles(scene)) return SaveScene(file, scene, expected_scene);
    const auto directory = file.has_parent_path() ? file.parent_path() : fs::path(".");
    const auto root = ContentRoot(directory);
    Catalogue catalogue(root);
    DirectoryLock writer(root, DirectoryLock::Access::Write);
    const VisualAssetIndex index(RestrictToScene(catalogue.List(writer, expected_assets), root, directory));
    (void)index.CheckFiles(scene, directory);
    // For a nested scene, take the file lock second while retaining the outer project lock.
    if (root != fs::canonical(directory)) return SaveScene(file, scene, expected_scene);
    return SaveScene(writer, file, scene, expected_scene);
}
}  // namespace keke
