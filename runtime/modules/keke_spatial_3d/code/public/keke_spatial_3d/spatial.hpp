#pragma once

#include <keke_spatial/space.hpp>

namespace keke
{
namespace spatial
{
class BoundsHierarchy
{
    using V = edt::Vec3f;
    using Indices = std::vector<std::size_t>;
    using Shapes = std::span<const Shape<V>>;
    struct Node
    {
        Bounds<V> bounds;
        std::size_t index{};
        std::size_t right{};
    };
    std::vector<Node> nodes_;
    Indices order_, dynamic_;

    void Split(Shapes shapes, std::span<std::size_t> indices)
    {
        const auto id = nodes_.size();
        auto bounds = shapes[indices[0]].Box();
        for (auto i : indices) bounds.Include(shapes[i].Box());
        nodes_.push_back({bounds, indices[0]});
        if (indices.size() == 1) return;
        const auto size = bounds.high - bounds.low;
        std::size_t axis = size.x() > size.y() ? 0 : 1;
        if (size.z() > size[axis]) axis = 2;
        auto half = indices.size() / 2;
        std::ranges::nth_element(indices, indices.begin() + half, {}, [&](auto i) { return shapes[i].centre[axis]; });
        Split(shapes, indices.first(half));
        nodes_[id].right = nodes_.size();
        Split(shapes, indices.subspan(half));
    }

    void Traverse(std::size_t id, Bounds<V> area, Indices& result) const
    {
        auto& node = nodes_[id];
        if (!node.bounds.Intersects(area)) return;
        if (!node.right)
        {
            result.push_back(node.index);
            return;
        }
        Traverse(id + 1, area, result);
        Traverse(node.right, area, result);
    }

public:
    void Build(Shapes shapes)
    {
        order_.clear();
        dynamic_.clear();
        nodes_.clear();
        for (std::size_t i = 0; i < shapes.size(); ++i) (shapes[i].options.dynamic ? dynamic_ : order_).push_back(i);
        if (!order_.empty()) Split(shapes, order_);
    }
    void Gather(Bounds<V> area, Shapes shapes, Indices& result) const
    {
        if (!nodes_.empty()) Traverse(0, area, result);
        for (auto i : dynamic_)
            if (shapes[i].Box().Intersects(area)) result.push_back(i);
    }
};
}  // namespace spatial
using Spatial3D = spatial::Space<edt::Vec3f, spatial::BoundsHierarchy>;
}  // namespace keke
