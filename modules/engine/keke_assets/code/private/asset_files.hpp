#pragma once
#include <initializer_list>
#include <keke_assets/catalogue.hpp>
#include <nlohmann/json_fwd.hpp>

namespace keke::asset_files
{
namespace fs = std::filesystem;
inline constexpr std::string_view suffix = ".meta.json";
inline constexpr std::size_t max_asset_size = 32 * 1024 * 1024;
enum class FileSet
{
    Assets,
    Documents
};

class CatalogueLock
{
public:
    explicit CatalogueLock(const fs::path& root, DirectoryLock::Access mode = DirectoryLock::Access::Read);

private:
    DirectoryLock directory_;
};

void RecoverIfNeeded(const fs::path& root, const DirectoryLock& writer);
std::string_view Kind(const fs::path& path);
std::string NewId();
void CheckId(std::string_view id);
fs::path Checked(const fs::path& root, const fs::path& path);
fs::path Sidecar(const fs::path& path);
bool Present(const fs::path& path);
std::string Read(const fs::path& path, std::size_t limit = max_asset_size);
nlohmann::json ReadJson(const fs::path& path);
void Publish(const fs::path& path, std::initializer_list<std::string_view> parts, bool replace);
std::vector<fs::path> Files(const fs::path& root, FileSet set = FileSet::Assets);
Asset Describe(const fs::path& relative, const nlohmann::json& meta);
void MovePair(
    const fs::path& root,
    const Asset& asset,
    const fs::path& destination,
    std::string_view source,
    std::string_view metadata);
}  // namespace keke::asset_files
