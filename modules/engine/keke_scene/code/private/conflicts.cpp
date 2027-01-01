#include <keke_scene/conflicts.hpp>
#include <keke_storage/json.hpp>
#include <nlohmann/json.hpp>
#include <stdexcept>
#include <utility>

#include "scene_file.hpp"

namespace keke
{
bool scene_file::KeepLocal(ReviewContext* review, PrefabConflict conflict)
{
    if (!review)
    {
        throw std::invalid_argument(
            "Prefab conflict at " + conflict.field + " (base " + conflict.base + ", inherited " + conflict.inherited +
            ", local " + conflict.local + ")");
    }
    auto& conflicts = review->draft.conflicts;
    const auto index = conflicts.size();
    review->bytes += sizeof(PrefabConflict) + conflict.field.size() + conflict.base.size() + conflict.inherited.size() +
                     conflict.local.size();
    if (index >= 100000 || review->bytes > 128 * 1024 * 1024)
    {
        throw std::length_error("Prefab conflicts exceed scene budget");
    }
    conflicts.push_back(std::move(conflict));
    return index < review->keep_local.size() && review->keep_local[index];
}

PrefabReview ReviewPrefabs(
    const std::filesystem::path& path,
    const std::vector<bool>& keep_local,
    std::string_view expected_revision,
    const SceneContext& context)
{
    const auto bytes = scene_file::Read(path);
    PrefabReview draft;
    draft.revision = Fingerprint(bytes);
    if (!expected_revision.empty() && draft.revision != expected_revision)
    {
        throw StaleRevision("Scene changed on disk. Review prefab conflicts again.");
    }
    scene_file::ReviewContext review{.draft = draft, .keep_local = keep_local};
    try
    {
        draft.scene = scene_file::ComposeReview(ParseDocument(path, bytes), review, context);
    }
    catch (const std::invalid_argument&)
    {
        // An unanswered parent choice can point to a removed object. Keep the
        // questions available without exposing an invalid scene to callers.
        if (keep_local.size() >= draft.conflicts.size()) throw;
    }
    return draft;
}
}  // namespace keke
