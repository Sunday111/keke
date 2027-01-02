#pragma once

#include <keke_game/game.hpp>
#include <kiki/draw.hpp>
#include <optional>
#include <span>

namespace keke
{
struct ViewTransform
{
    std::optional<V3> eye{};
    V3 target{};
    V2 offset{};
    float zoom = 1;
    [[nodiscard]] V2 Project(V2 point) const { return point * zoom + offset; }
};

[[nodiscard]] kiki::Rect FitCanvas(V2 size);
[[nodiscard]] kiki::Rect MapCanvas(V2 target, kiki::Rect image);
[[nodiscard]] std::optional<V2> CanvasPoint(kiki::Rect canvas, V2 point);

class Projection
{
public:
    Projection(const Frame& frame, V2 origin, V2 extent, const ViewTransform& view = {});
    [[nodiscard]] V3 Eye() const { return eye_; }
    [[nodiscard]] V3 Forward() const { return forward_; }
    [[nodiscard]] std::optional<V2> Project(V3 point) const;
    [[nodiscard]] V2 ProjectSprite(V2 point) const;
    [[nodiscard]] V2 UnprojectSprite(V2 pixel) const;
    [[nodiscard]] V3 Ray(V2 pixel) const;
    [[nodiscard]] std::optional<std::size_t> Pick(std::span<const Box> boxes, V2 pixel) const;
    [[nodiscard]] const std::array<edt::Vec4f, 4>& ClipRows() const { return rows_; }

private:
    V2 origin_;
    V2 extent_;
    ViewTransform view_;
    V3 eye_;
    V3 forward_;
    V3 right_;
    V3 up_;
    std::array<edt::Vec4f, 4> rows_;
};
}  // namespace keke
