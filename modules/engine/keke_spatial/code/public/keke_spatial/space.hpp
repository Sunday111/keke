#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <compare>
#include <keke_world/world.hpp>
#include <limits>
#include <optional>
#include <span>

namespace keke
{
struct ShapeKey
{
    std::uint64_t space{};
    std::uint64_t value{};
    auto operator<=>(const ShapeKey&) const = default;
};

struct CollisionFilter
{
    std::uint32_t layer = 1;
    std::uint32_t mask = ~0u;
    bool Allows(const CollisionFilter& other) const { return (layer & other.mask) && (other.layer & mask); }
};

struct ColliderOptions
{
    CollisionFilter filter{};
    bool trigger{};
    bool dynamic{};
};

struct QueryFilter
{
    CollisionFilter filter{};
    GameObjectHandle exclude{};
    bool include_triggers = true;
};

struct TriggerPair
{
    ShapeKey first, second;
    auto operator<=>(const TriggerPair&) const = default;
};

enum class TriggerPhase
{
    Enter,
    Stay,
    Exit
};
struct TriggerEvent
{
    TriggerPair pair;
    TriggerPhase phase;
};

template <class V>
struct SpatialHit
{
    GameObjectHandle object;
    ShapeKey key;
    float distance{};
    V point{}, normal{};
    float penetration{};
};

template <class V>
struct Movement
{
    V position{};
    bool blocked{};
    unsigned contacts{};
};

struct SpatialStats
{
    std::uint64_t rebuilds{};
    std::uint64_t queries{};
    std::uint64_t candidates{};
    std::uint64_t duplicate_visits{};
};

struct OverlapCount
{
    std::size_t written{};
    bool overflow{};
};

namespace spatial
{
inline std::uint64_t ReserveSpaceId()
{
    static std::atomic<std::uint64_t> next{1};
    auto id = next.load(std::memory_order_relaxed);
    while (id && !next.compare_exchange_weak(id, id + 1, std::memory_order_relaxed))
    {
    }
    if (!id) throw std::overflow_error("Spatial IDs exhausted");
    return id;
}

template <class V>
struct Bounds
{
    V low, high;
    bool Intersects(const Bounds& other) const
    {
        for (std::size_t i = 0; i < V::Size(); ++i)
            if (low[i] > other.high[i] || high[i] < other.low[i]) return false;
        return true;
    }

    void Include(const Bounds& other)
    {
        for (std::size_t i = 0; i < V::Size(); ++i)
        {
            low[i] = std::min(low[i], other.low[i]);
            high[i] = std::max(high[i], other.high[i]);
        }
    }
};

template <class V>
V Uniform(float value)
{
    V v;
    for (std::size_t i = 0; i < V::Size(); ++i) v[i] = value;
    return v;
}

template <class V>
void Validate(V v)
{
    if (!std::isfinite(v.SquaredLength())) throw std::invalid_argument("Invalid spatial vector");
}

inline void ValidateRadius(float radius)
{
    if (!std::isfinite(radius * radius) || radius < 0) throw std::invalid_argument("Invalid radius");
}

template <class V>
struct Shape
{
    GameObjectHandle object;
    ShapeKey key;
    V centre;
    V extent;
    bool sphere;
    ColliderOptions options;
    Bounds<V> Box() const { return {centre - extent, centre + extent}; }
};

template <class V>
V Outside(V delta, V extent)
{
    for (std::size_t i = 0; i < V::Size(); ++i) delta[i] -= std::clamp(delta[i], -extent[i], extent[i]);
    return delta;
}

template <class V>
bool Intersect(const Shape<V>& a, const Shape<V>& b)
{
    if (!a.sphere && !b.sphere) return a.Box().Intersects(b.Box());
    auto& ball = a.sphere ? a : b;
    auto& other = a.sphere ? b : a;
    float radius = ball.extent.x() + (other.sphere ? other.extent.x() : 0.f);
    auto delta = ball.centre - other.centre;
    if (!other.sphere) delta = Outside(delta, other.extent);
    return delta.SquaredLength() <= radius * radius;
}

template <class V>
std::optional<SpatialHit<V>> Contact(const Shape<V>& shape, V start, float radius)
{
    V offset = start - shape.centre;
    V delta = shape.sphere ? offset : Outside(offset, shape.extent);
    float threshold = radius + (shape.sphere ? shape.extent.x() : 0.f);
    const float length = delta.Length();
    if (length > threshold) return {};
    V normal = V::AxisX();
    float depth = threshold - length;
    if (length > 0)
        normal = delta / length;
    else if (!shape.sphere)
    {
        float distance = std::numeric_limits<float>::max();
        for (std::size_t i = 0; i < V::Size(); ++i)
        {
            float edge = shape.extent[i] - std::abs(offset[i]);
            if (edge < distance)
            {
                normal = {};
                normal[i] = offset[i] < 0 ? -1.f : 1.f;
                distance = edge;
            }
        }
        depth = radius + distance;
    }
    return SpatialHit<V>{shape.object, shape.key, 0, start + normal * (depth - radius), normal, depth};
}

template <class V>
std::optional<SpatialHit<V>> SweepAgainst(const Shape<V>& shape, V start, float radius, V direction, float maximum)
{
    if (auto initial = Contact(shape, start, radius)) return initial;
    if (maximum == 0) return {};
    const auto relative = start - shape.centre;
    if (!shape.sphere && radius == 0)
    {
        float near = 0, far = maximum;
        V normal{};
        for (std::size_t i = 0; i < V::Size(); ++i)
        {
            if (direction[i] == 0)
            {
                if (std::abs(relative[i]) > shape.extent[i]) return {};
                continue;
            }
            float a = (-shape.extent[i] - relative[i]) / direction[i];
            float b = (shape.extent[i] - relative[i]) / direction[i];
            if (a > b) std::swap(a, b);
            if (a > near)
            {
                near = a;
                normal = {};
                normal[i] = direction[i] > 0 ? -1.f : 1.f;
            }
            far = std::min(far, b);
            if (near > far) return {};
        }
        return SpatialHit<V>{shape.object, shape.key, near, start + direction * near, normal};
    }

    // Between slab crossings, squared distance to the nearest box feature is quadratic.
    std::array<double, 2 * V::Size() + 2> times{0, maximum};
    std::size_t count = 2;
    if (!shape.sphere)
    {
        for (std::size_t i = 0; i < V::Size(); ++i)
        {
            if (direction[i] == 0) continue;
            for (float plane : {-shape.extent[i], shape.extent[i]})
            {
                const double t = (double(plane) - relative[i]) / direction[i];
                if (t > 0 && t < maximum) times[count++] = t;
            }
        }
        std::sort(times.begin(), times.begin() + count);
    }
    const double threshold = double(radius) + (shape.sphere ? shape.extent.x() : 0);
    for (std::size_t k = 1; k < count; ++k)
    {
        const double low = times[k - 1], high = times[k], mid = (low + high) * .5;
        double a = 0, b = 0, c = -threshold * threshold;
        for (std::size_t i = 0; i < V::Size(); ++i)
        {
            const double dir = direction[i];
            const double m = relative[i] + dir * mid;
            if (!shape.sphere && std::abs(m) <= shape.extent[i]) continue;
            const double p = relative[i] - (shape.sphere ? 0. : std::copysign(double(shape.extent[i]), m));
            a += dir * dir;
            b += p * dir;
            c += p * p;
        }
        const double disc = b * b - a * c;
        if (a == 0 || disc < 0) continue;
        const double t = (-b - std::sqrt(disc)) / a;
        if (t < low || t > high) continue;
        const float distance = static_cast<float>(t);
        const auto centre = start + direction * distance;
        auto normal = centre - shape.centre;
        if (!shape.sphere) normal = Outside(normal, shape.extent);
        normal = normal.SquaredLength() > 0 ? normal.Normalized() : -direction;
        return SpatialHit<V>{shape.object, shape.key, distance, centre - normal * radius, normal};
    }
    return {};
}

template <class V, class Index>
class Space
{
public:
    using Hit = SpatialHit<V>;
    Space() = default;
    explicit Space(const World& world) : world_(&world) {}
    Space(World&&) = delete;
    Space(const Space&) = delete;
    Space& operator=(const Space&) = delete;

    [[nodiscard]] SpatialStats Stats() const { return stats_; }

    ShapeKey AddCircle(GameObjectHandle object, V centre, float radius, ColliderOptions options = {})
        requires(V::Size() == 2)
    {
        return AddBall(object, centre, radius, options);
    }
    ShapeKey AddSphere(GameObjectHandle object, V centre, float radius, ColliderOptions options = {})
        requires(V::Size() == 3)
    {
        return AddBall(object, centre, radius, options);
    }

    ShapeKey AddBox(GameObjectHandle object, V centre, V half_extents, ColliderOptions options = {})
    {
        Validate(half_extents);
        if (half_extents.Min() <= 0) throw std::invalid_argument("Invalid box half extents");
        return Add(object, centre, half_extents, false, options);
    }

    void Update(ShapeKey key, V centre)
    {
        Validate(centre);
        auto& shape = shapes_[Lookup(key)];
        shape.centre = centre;
        if (!shape.options.dynamic) dirty_ = true;
    }

    void Remove(ShapeKey key)
    {
        shapes_.erase(shapes_.begin() + Lookup(key));
        dirty_ = true;
    }

    std::optional<Hit> Raycast(V start, V direction, float maximum, QueryFilter filter = {})
    {
        Validate(start);
        Validate(direction);
        ValidateRadius(maximum);
        if (direction.SquaredLength() == 0) throw std::invalid_argument("Empty ray direction");
        return Cast(start, 0, direction.Normalized(), maximum, filter, false);
    }

    std::optional<Hit> Sweep(V start, float radius, V displacement, QueryFilter filter = {})
    {
        Validate(start);
        Validate(displacement);
        ValidateRadius(radius);
        const float length = displacement.Length();
        return Cast(start, radius, length ? displacement / length : V{}, length, filter, false);
    }

    OverlapCount Overlap(V centre, float radius, std::span<Hit> results, QueryFilter filter = {})
    {
        Validate(centre);
        ValidateRadius(radius);
        OverlapCount count;
        auto extent = Uniform<V>(radius);
        Gather({centre - extent, centre + extent});
        for (auto i : candidates_)
        {
            const auto& shape = shapes_[i];
            if (!Matches(shape, filter)) continue;
            if (auto hit = Contact(shape, centre, radius))
            {
                if (count.written == results.size())
                {
                    count.overflow = true;
                    break;
                }
                results[count.written++] = *hit;
            }
        }
        return count;
    }

    Movement<V> MoveAndSlide(V start, float radius, V displacement, QueryFilter filter = {})
    {
        Validate(start);
        Validate(displacement);
        ValidateRadius(radius);
        filter.include_triggers = false;
        const float skin = std::max(1e-6f, radius * 1e-4f);
        Movement<V> result{start};
        for (; result.contacts < 4; ++result.contacts)
        {
            float length = displacement.Length();
            auto direction = length ? displacement / length : V{};
            auto hit = Cast(result.position, radius, direction, length, filter, true);
            if (!hit)
            {
                result.position += displacement;
                return result;
            }
            if (hit->penetration > 0)
            {
                result.position += hit->normal * (hit->penetration + skin);
                continue;
            }
            result.position += direction * std::max(0.f, hit->distance - skin);
            displacement -= direction * hit->distance;
            displacement -= hit->normal * std::min(0.f, displacement.Dot(hit->normal));
        }
        result.blocked = true;
        return result;
    }

    std::span<const TriggerEvent> UpdateTriggers()
    {
        current_.clear();
        for (std::size_t i = 0; i < shapes_.size(); ++i)
        {
            auto& a = shapes_[i];
            if (!a.options.trigger || !Active(a)) continue;
            Gather(a.Box());
            for (auto j : candidates_)
            {
                auto& b = shapes_[j];
                if ((b.options.trigger && j <= i) || !Active(b) || (a.object.world && a.object == b.object)) continue;
                if (a.options.filter.Allows(b.options.filter) && Intersect(a, b))
                    current_.push_back({std::min(a.key, b.key), std::max(a.key, b.key)});
            }
        }
        std::ranges::sort(current_);
        events_.clear();
        auto old = previous_.begin();
        for (auto pair : current_)
        {
            while (old != previous_.end() && *old < pair) events_.push_back({*old++, TriggerPhase::Exit});
            if (old != previous_.end() && *old == pair)
            {
                events_.push_back({pair, TriggerPhase::Stay});
                ++old;
            }
            else
                events_.push_back({pair, TriggerPhase::Enter});
        }
        while (old != previous_.end()) events_.push_back({*old++, TriggerPhase::Exit});
        previous_.swap(current_);
        return events_;
    }

private:
    ShapeKey AddBall(GameObjectHandle object, V centre, float radius, ColliderOptions options)
    {
        ValidateRadius(radius);
        return Add(object, centre, Uniform<V>(radius), true, options);
    }
    ShapeKey Add(GameObjectHandle object, V centre, V extent, bool sphere, ColliderOptions options)
    {
        Validate(centre);
        if (world_ && object.world && !world_->Find(object)) throw std::invalid_argument("Invalid collider owner");
        if (last_ == std::numeric_limits<std::uint64_t>::max()) throw std::overflow_error("Shape IDs exhausted");
        dirty_ = true;
        shapes_.push_back({object, {id_, ++last_}, centre, extent, sphere, options});
        return shapes_.back().key;
    }
    std::size_t Lookup(ShapeKey key) const
    {
        if (key.space != id_) throw std::invalid_argument("Shape belongs to a different space");
        auto it = std::ranges::lower_bound(shapes_, key, {}, &Shape<V>::key);
        if (it == shapes_.end() || it->key != key) throw std::invalid_argument("Unknown shape");
        return static_cast<std::size_t>(it - shapes_.begin());
    }

    bool Active(const Shape<V>& shape) const
    {
        if (!world_ || !shape.object.world) return true;
        auto* object = world_->Find(shape.object);
        return object && object->IsActive();
    }
    bool Matches(const Shape<V>& shape, const QueryFilter& filter) const
    {
        return (filter.include_triggers || !shape.options.trigger) && filter.filter.Allows(shape.options.filter) &&
               (!filter.exclude.world || filter.exclude != shape.object) && Active(shape);
    }

    void Gather(Bounds<V> area)
    {
        if (dirty_)
        {
            index_.Build(shapes_);
            ++stats_.rebuilds;
            dirty_ = false;
        }
        candidates_.clear();
        index_.Gather(area, shapes_, candidates_);
        const auto visits = candidates_.size();
        std::ranges::sort(candidates_);
        candidates_.erase(std::unique(candidates_.begin(), candidates_.end()), candidates_.end());
        ++stats_.queries;
        stats_.candidates += candidates_.size();
        stats_.duplicate_visits += visits - candidates_.size();
    }

    std::optional<Hit> Cast(V start, float radius, V direction, float length, const QueryFilter& filter, bool slide)
    {
        auto end = start + direction * length;
        Validate(end);
        auto extent = Uniform<V>(radius);
        Bounds<V> area{start - extent, start + extent};
        area.Include({end - extent, end + extent});
        Gather(area);
        std::optional<Hit> best;
        for (auto i : candidates_)
        {
            const auto& shape = shapes_[i];
            if (!Matches(shape, filter)) continue;
            auto hit = SweepAgainst(shape, start, radius, direction, length);
            if (!hit) continue;
            if (slide && hit->penetration == 0 && direction.Dot(hit->normal) >= 0) continue;
            if (!best || hit->distance < best->distance || (slide && hit->penetration > best->penetration)) best = hit;
        }
        return best;
    }

    SpatialStats stats_;
    const World* world_{};
    Index index_{};
    bool dirty_ = true;
    std::uint64_t id_ = ReserveSpaceId();
    std::uint64_t last_{};
    std::vector<Shape<V>> shapes_;
    std::vector<std::size_t> candidates_;
    std::vector<TriggerPair> previous_, current_;
    std::vector<TriggerEvent> events_;
};
}  // namespace spatial
}  // namespace keke
