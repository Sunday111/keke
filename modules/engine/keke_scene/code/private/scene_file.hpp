#pragma once
#include <filesystem>
#include <keke_scene/conflicts.hpp>
#include <keke_storage/directory_lock.hpp>
#include <nlohmann/json_fwd.hpp>
#include <string>
#include <string_view>
#include <vector>

namespace keke::scene_file
{
inline constexpr std::size_t max_bytes = 16 * 1024 * 1024;

struct ReviewContext
{
    PrefabReview& draft;
    const std::vector<bool>& keep_local;
    std::size_t bytes{};
};

Scene ComposeReview(const nlohmann::json& json, ReviewContext& review, const SceneContext& context);
bool KeepLocal(ReviewContext* review, PrefabConflict conflict);
void ValidateLinks(const Scene& scene);
std::string Read(const std::filesystem::path& path);
void Write(
    const DirectoryLock& writer,
    const std::filesystem::path& path,
    std::string_view bytes,
    std::string_view expected_revision);
}  // namespace keke::scene_file
