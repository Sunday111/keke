#pragma once

#include <keke_game/game.hpp>
#include <optional>
#include <span>

namespace keke
{
class Projection
{
public:
    Projection(const Frame& frame, V2 origin, V2 extent);
    [[nodiscard]] std::optional<V2> Project(V3 point) const;
    [[nodiscard]] V2 ProjectSprite(V2 point) const;
    [[nodiscard]] V3 Ray(V2 pixel) const;
    [[nodiscard]] std::optional<std::size_t> Pick(std::span<const Box> boxes, V2 pixel) const;
    [[nodiscard]] const std::array<edt::Vec4f, 4>& ClipRows() const { return rows_; }

private:
    V2 origin_;
    V2 extent_;
    V3 eye_;
    V3 forward_;
    V3 right_;
    V3 up_;
    std::array<edt::Vec4f, 4> rows_;
};
}  // namespace keke
