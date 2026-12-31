#pragma once

#include <keke_assets/catalogue.hpp>
#include <keke_scene/scene.hpp>
#include <span>
#include <unordered_map>

namespace keke
{
// Nested scenes use the project writer lock and only see files below their own directory.
[[nodiscard]] std::filesystem::path ContentRoot(const std::filesystem::path& directory);
[[nodiscard]] std::vector<Asset> ScopedAssets(const std::filesystem::path& directory);

// Build once per catalogue scan. Editing transforms or moving the camera needs no catalogue I/O.
class VisualAssetIndex
{
public:
    VisualAssetIndex() = default;
    explicit VisualAssetIndex(std::vector<Asset> entries);
    [[nodiscard]] const Asset* Find(const AssetId& id) const;
    [[nodiscard]] const Asset* Find(const std::filesystem::path& relative) const;
    [[nodiscard]] std::span<const Asset> Entries() const { return entries_; }
    [[nodiscard]] std::vector<std::filesystem::path> Resolve(const Scene& scene) const;
    [[nodiscard]] std::vector<std::filesystem::path> CheckFiles(
        const Scene& scene,
        const std::filesystem::path& directory) const;

private:
    std::vector<Asset> entries_;
    std::unordered_map<std::string, std::size_t> by_id_;
    std::unordered_map<std::filesystem::path, std::size_t> by_path_;
};

// Resolve once at launch. A scene without external files needs no path table.
[[nodiscard]] std::vector<std::filesystem::path> ResolveVisualAssets(
    const Scene& scene,
    const std::filesystem::path& root);

// Commit a scene and its visual preconditions in one directory transaction.
std::string SaveProjectScene(
    const std::filesystem::path& file,
    const Scene& scene,
    std::string_view expected_scene,
    std::string_view expected_assets = {});
}  // namespace keke
