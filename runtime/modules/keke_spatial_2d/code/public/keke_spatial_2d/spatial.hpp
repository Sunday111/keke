#pragma once

#include <keke_spatial/space.hpp>
#include <unordered_map>

namespace keke
{
namespace spatial
{
class Grid
{
    using V = edt::Vec2f;
    using Indices = std::vector<std::size_t>;
    std::unordered_map<std::uint64_t, Indices> cells_;
    Indices large_;
    template <class F>
    static bool Visit(Bounds<V> b, F&& f)
    {
        if (b.low.Min() < -1e9f || b.high.Max() > 1e9f) return false;
        const int left = static_cast<int>(std::floor(b.low.x()));
        const int right = static_cast<int>(std::floor(b.high.x()));
        const int bottom = static_cast<int>(std::floor(b.low.y()));
        const int top = static_cast<int>(std::floor(b.high.y()));
        if ((std::int64_t(right) - left + 1) * (std::int64_t(top) - bottom + 1) > 4096) return false;
        for (int x = left; x <= right; ++x)
            for (int y = bottom; y <= top; ++y) f((std::uint64_t(std::uint32_t(x)) << 32) | std::uint32_t(y));
        return true;
    }

public:
    void Build(std::span<const Shape<V>> shapes)
    {
        cells_.clear();
        large_.clear();
        for (std::size_t i = 0; i < shapes.size(); ++i)
            if (shapes[i].options.dynamic || !Visit(shapes[i].Box(), [&](auto key) { cells_[key].push_back(i); }))
                large_.push_back(i);
    }
    void Gather(Bounds<V> b, std::span<const Shape<V>> shapes, Indices& result) const
    {
        if (!Visit(
                b,
                [&](auto key)
                {
                    if (auto it = cells_.find(key); it != cells_.end())
                        result.insert(result.end(), it->second.begin(), it->second.end());
                }))
        {
            for (std::size_t i = 0; i < shapes.size(); ++i)
                if (shapes[i].Box().Intersects(b)) result.push_back(i);
            return;
        }
        for (auto i : large_)
            if (shapes[i].Box().Intersects(b)) result.push_back(i);
    }
};
}  // namespace spatial
using Spatial2D = spatial::Space<edt::Vec2f, spatial::Grid>;

inline bool SweptContact(edt::Vec2f from, edt::Vec2f to, float radius)
{
    spatial::Validate(from);
    spatial::Validate(to);
    spatial::ValidateRadius(radius);
    const auto delta = to - from;
    const auto length = delta.SquaredLength();
    const auto t = length > 0 ? std::clamp(-from.Dot(delta) / length, 0.f, 1.f) : 0.f;
    return (from + delta * t).SquaredLength() <= radius * radius;
}
}  // namespace keke
