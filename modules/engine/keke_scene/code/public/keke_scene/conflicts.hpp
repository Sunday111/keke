#pragma once

#include <filesystem>
#include <keke_scene/scene.hpp>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace keke
{
struct PrefabConflict
{
    std::string field;
    std::string base;
    std::string inherited;
    std::string local;
};

struct PrefabReview
{
    // Empty when unanswered choices prevent constructing a valid preview.
    std::optional<Scene> scene;
    std::vector<PrefabConflict> conflicts;
    std::string revision;
};

// Choices follow composition order. Missing choices inherit and extra choices
// are ignored while previewing. Check the resulting fields and count before
// saving with the original revision, since base choices can change later conflicts.
[[nodiscard]] PrefabReview ReviewPrefabs(
    const std::filesystem::path& path,
    const std::vector<bool>& keep_local = {},
    std::string_view expected_revision = {},
    const SceneContext& context = {});
}  // namespace keke
