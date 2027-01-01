#pragma once

#include <algorithm>
#include <keke_assets/catalogue.hpp>
#include <keke_scene/scene.hpp>
#include <nlohmann/json.hpp>

namespace keke::cli
{
using Json = nlohmann::json;

struct AssertionFailed
{
    Json detail;
};

inline void CheckKeys(const Json& value, std::initializer_list<std::string_view> keys)
{
    if (!value.is_object()) throw std::invalid_argument("Expected an object");
    for (const auto& [key, field] : value.items())
        if (std::ranges::find(keys, key) == keys.end()) throw std::invalid_argument("Unknown field '" + key + "'");
}

inline constexpr std::uint64_t max_ticks = 10'000'000;

Json Simulate(const GameFactory& factory, const Scene& scene, const Json& scenario);
Json Edit(Scene& scene, const Json& request);
Json MigrateVisualAssets(Scene& scene, const std::vector<Asset>& assets);
}  // namespace keke::cli
