#pragma once

#include <keke_game/game.hpp>
#include <keke_storage/directory_lock.hpp>
#include <nlohmann/json_fwd.hpp>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace keke
{
struct StaleRevision final : std::runtime_error
{
    using std::runtime_error::runtime_error;
};

std::optional<std::filesystem::path> FindSourceScene(std::string_view slug, const std::filesystem::path& filename);
Scene LoadScene(const std::filesystem::path& path, const SceneContext& context = {});
std::string SaveScene(const std::filesystem::path& path, const Scene& scene, std::string_view expected_revision = {});
std::string SaveScene(
    const DirectoryLock& writer,
    const std::filesystem::path& path,
    const Scene& scene,
    std::string_view expected_revision);
void Validate(const Scene& scene);
std::string Revision(const Scene& scene);

nlohmann::json SceneJson(const Scene& scene);
Scene SceneFromJson(const nlohmann::json& json, const SceneContext& context = {});
struct ResolvedObject
{
    TransformFrame frame;
    bool active{};
};
std::vector<ResolvedObject> ResolveHierarchy(const Scene& scene);
TransformFrame WorldFrame(const Scene& scene, const Object& object);
V3 WorldPosition(const Scene& scene, const Object& object);
bool Active(const Scene& scene, const Object& object);
void Reparent(Scene& scene, std::string_view object_id, std::string_view new_parent, bool keep_world = true);
nlohmann::json SceneDocument(const Scene& scene);
nlohmann::json ReadJsonFile(const std::filesystem::path& path);
void DeleteSubtree(Scene& scene, std::string_view id);
std::vector<std::string> RemovedPrefabObjects(const Scene& scene, std::string_view id);
void RestorePrefabObject(Scene& scene, std::string_view id);
bool IsPrefabObject(const Scene& scene, std::string_view id);
std::vector<std::string> OverrideFields(const Scene& scene, std::string_view id);
void RevertOverride(Scene& scene, std::string_view id, std::string_view field);
void ApplyOverride(Scene& scene, std::string_view id, std::string_view field);
void RevertOverrides(Scene& scene, std::string_view id);
void ApplyOverrides(Scene& scene, std::string_view id);
void Unpack(Scene& scene, std::string_view id);
}  // namespace keke
