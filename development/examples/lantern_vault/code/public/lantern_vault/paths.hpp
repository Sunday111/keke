#pragma once

#include <keke_game/game.hpp>

namespace lantern_vault
{
struct TracePoint
{
    std::string target;
    keke::V2 position;
};

struct Trace
{
    std::string chamber;
    std::string colour;
    std::string state;
    std::vector<TracePoint> points;
};

std::vector<Trace> TraceLights(const keke::Scene& scene);
}  // namespace lantern_vault
