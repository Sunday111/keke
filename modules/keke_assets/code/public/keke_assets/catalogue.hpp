#pragma once

#include <filesystem>
#include <keke_storage/directory_lock.hpp>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace keke
{
struct AssetConflict final : std::invalid_argument
{
    using std::invalid_argument::invalid_argument;
};

struct Asset
{
    std::string id;
    std::string kind;
    std::filesystem::path path;
    bool stale = false;
    std::vector<std::string> dependencies;
    std::string generation;
};

class Catalogue
{
public:
    explicit Catalogue(const std::filesystem::path& content_root, std::filesystem::path cache_root = {});
    [[nodiscard]] std::vector<Asset> List() const;
    [[nodiscard]] std::vector<Asset> List(const DirectoryLock& writer, std::string_view expected_revision) const;
    [[nodiscard]] std::string Revision() const;
    [[nodiscard]] std::vector<std::string> Dependencies(std::string_view id, bool reverse = false) const;
    [[nodiscard]] std::vector<std::string> Validate() const;
    Asset Import(const std::filesystem::path& relative_path, std::string_view expected_revision = {});
    Asset Move(std::string_view id, const std::filesystem::path& destination, std::string_view expected_revision = {});
    [[nodiscard]] std::filesystem::path Artifact(const Asset& asset) const;

private:
    std::filesystem::path root_;
    std::filesystem::path cache_;
};
}  // namespace keke
