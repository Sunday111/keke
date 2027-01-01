#pragma once

#include <filesystem>
#include <nlohmann/json_fwd.hpp>
#include <string_view>

namespace keke
{
// All authored documents, sidecars and journals use the same duplicate-key and depth limits.
[[nodiscard]] nlohmann::json ParseDocument(const std::filesystem::path& path, std::string_view bytes);
}  // namespace keke
