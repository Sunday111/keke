#pragma once
#include <filesystem>
#include <keke_game/game.hpp>
#include <keke_storage/directory_lock.hpp>
#include <string>
#include <string_view>

namespace keke::scene_file
{
inline constexpr std::size_t max_bytes = 16 * 1024 * 1024;

void ValidateLinks(const Scene& scene);
std::string Read(const std::filesystem::path& path);
void Write(
    const DirectoryLock& writer,
    const std::filesystem::path& path,
    std::string_view bytes,
    std::string_view expected_revision);
}  // namespace keke::scene_file
