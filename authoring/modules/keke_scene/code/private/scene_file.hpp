#pragma once
#include <filesystem>
#include <keke_game/game.hpp>
#include <string>
#include <string_view>

namespace keke::scene_file
{
inline constexpr std::size_t max_bytes = 16 * 1024 * 1024;

void ValidateLinks(const Scene& scene);
std::string Read(const std::filesystem::path& path);
std::string Revision(std::string_view source);
void Write(const std::filesystem::path& path, std::string_view bytes, std::string_view expected_revision);
}  // namespace keke::scene_file
