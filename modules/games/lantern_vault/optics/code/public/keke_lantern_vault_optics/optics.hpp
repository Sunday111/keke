#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <edt/math/matrix.hpp>
#include <span>

namespace keke::vault
{
using edt::Vec2f;

struct Mirror
{
    Vec2f centre;
    unsigned orientation{};

    [[nodiscard]] Vec2f Normal() const
    {
        constexpr float diagonal = 0.70710678f;
        constexpr std::array<Vec2f, 4> normals{
            Vec2f{1, 0},
            Vec2f{diagonal, diagonal},
            Vec2f{0, 1},
            Vec2f{-diagonal, diagonal}};
        return normals[orientation % normals.size()];
    }
};

struct Circuit
{
    Vec2f source;
    Vec2f direction;
    Vec2f receiver;
    bool azure{};
    bool enabled{true};
};

constexpr float pillar_radius = .66f;
constexpr std::array<Vec2f, 2> pillars{Vec2f{5, 2.9f}, Vec2f{8, -2.9f}};

struct LightPath
{
    std::array<Vec2f, 10> points{};
    std::size_t count{};
    std::array<std::size_t, 10> mirror_indices{};
    bool powered{};
    bool exhausted{};
};

inline LightPath
Trace(const Circuit& circuit, std::span<const Mirror> mirrors, Vec2f room_min, Vec2f room_max, bool obstructed)
{
    constexpr float epsilon = .0001f;
    constexpr float mirror_radius = .67f;
    constexpr float receiver_radius = .35f;
    auto origin = circuit.source;
    auto direction = circuit.direction.Normalized();
    LightPath path;
    path.points[path.count++] = origin;
    while (path.count < path.points.size())
    {
        float distance = (room_max - room_min).Length();
        for (std::size_t axis = 0; axis < 2; ++axis)
        {
            if (std::abs(direction[axis]) < epsilon) continue;
            const float boundary = direction[axis] > 0 ? room_max[axis] : room_min[axis];
            distance = std::min(distance, (boundary - origin[axis]) / direction[axis]);
        }

        if (obstructed)
        {
            for (auto pillar : pillars)
            {
                const auto offset = room_min + Vec2f{0, 5} + pillar - origin;
                const auto t = offset.Dot(direction);
                if (t < epsilon) continue;
                const auto chord = pillar_radius * pillar_radius - (offset - direction * t).SquaredLength();
                if (chord >= 0) distance = std::min(distance, std::max(0.f, t - std::sqrt(chord)));
            }
        }
        const Mirror* hit = nullptr;
        for (const auto& mirror : mirrors)
        {
            const auto normal = mirror.Normal();
            const float dot = direction.Dot(normal);
            if (std::abs(dot) < epsilon) continue;
            const float t = (mirror.centre - origin).Dot(normal) / dot;
            if (t < epsilon || t >= distance) continue;
            if ((origin + direction * t - mirror.centre).SquaredLength() > mirror_radius * mirror_radius) continue;
            distance = t;
            hit = &mirror;
        }

        const float target = (circuit.receiver - origin).Dot(direction);
        if (target > 0 && target <= distance &&
            (origin + direction * target - circuit.receiver).SquaredLength() < receiver_radius * receiver_radius)
        {
            path.points[path.count++] = circuit.receiver;
            path.powered = true;
            return path;
        }
        const auto point = origin + direction * distance;
        path.points[path.count++] = point;
        if (!hit) return path;
        path.mirror_indices[path.count - 1] = static_cast<std::size_t>(hit - mirrors.data());
        const auto n = hit->Normal();
        direction = (direction - n * (2.f * direction.Dot(n))).Normalized();
        origin = point + direction * epsilon;
    }
    path.exhausted = true;
    return path;
}
}  // namespace keke::vault

#include <keke_game/game.hpp>
namespace keke::vault
{
inline constexpr float depth = 12;
const Object& RequireRoot(const Scene& scene, std::string_view id);
V2 XY(V3 p);
unsigned Orientation(const Object& mirror);
std::vector<Circuit> Circuits(const Scene& scene, const Object& room, unsigned index);
}  // namespace keke::vault
