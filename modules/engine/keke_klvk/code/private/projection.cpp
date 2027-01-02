#include <algorithm>
#include <cmath>
#include <keke_klvk/projection.hpp>
#include <numbers>

namespace keke
{
namespace
{
constexpr float kNear = 0.05f;
constexpr float kFar = 1000.f;
constexpr float kTanHalfFov = std::numbers::inv_sqrt3_v<float>;

bool Intersect(const Box& box, V3 eye, V3 ray, float minimum, float& maximum)
{
    const auto inverse = box.Model().TryInverse();
    if (!inverse) return false;
    const V3 p = inverse->Vector(eye - box.center);
    const V3 d = inverse->Vector(ray);
    float t = minimum;
    float end = maximum;
    for (std::size_t axis = 0; axis != 3; ++axis)
    {
        constexpr float half = 0.5f;
        if (std::abs(d[axis]) < 1.e-7f)
        {
            if (std::abs(p[axis]) > half) return false;
            continue;
        }
        const float a = (-half - p[axis]) / d[axis];
        const float b = (half - p[axis]) / d[axis];
        t = std::max(t, std::min(a, b));
        end = std::min(end, std::max(a, b));
        if (t > end) return false;
    }
    if (t >= maximum) return false;
    maximum = t;
    return true;
}
}  // namespace

kiki::Rect FitCanvas(V2 size)
{
    if (size.Min() <= 0) return {};
    const V2 extent{std::min(size.x(), size.y() * 16.f / 9.f), std::min(size.y(), size.x() * 9.f / 16.f)};
    return {.position = (size - extent) * .5f, .size = extent};
}
kiki::Rect MapCanvas(V2 target, kiki::Rect image)
{
    if (target.Min() <= 0 || image.size.Min() <= 0) return {};
    const auto fit = FitCanvas(target);
    const auto inset = fit.position * image.size / target;
    return {.position = image.position + inset, .size = image.size - inset * 2.f};
}
std::optional<V2> CanvasPoint(kiki::Rect canvas, V2 point)
{
    if (!canvas.Contains(point)) return {};
    return (point - canvas.position) * V2{1280, 720} / canvas.size;
}

Projection::Projection(const Frame& frame, V2 origin, V2 extent, const ViewTransform& view)
    : origin_(origin),
      extent_(extent),
      view_(view),
      eye_(view.eye.value_or(frame.eye))
{
    const V3 delta = (view.eye ? view.target : frame.target) - eye_;
    forward_ = delta.SquaredLength() > 1.e-12f ? delta.Normalized() : V3{0, 1, 0};
    const V3 horizontal = forward_.Cross(V3{0, 0, 1});
    right_ = horizontal.SquaredLength() > 1.e-12f ? horizontal.Normalized() : V3{1, 0, 0};
    up_ = right_.Cross(forward_);
    const float aspect = extent.x() > 0 && extent.y() > 0 ? extent.x() / extent.y() : 1.f;
    const auto plane = [this](V3 axis)
    {
        return edt::Vec4f{axis, -axis.Dot(eye_)};
    };
    rows_[0] = plane(right_) / (kTanHalfFov * aspect);
    rows_[1] = plane(up_) / kTanHalfFov;
    rows_[3] = plane(forward_);
    rows_[2] = rows_[3] * (kFar / (kFar - kNear));
    rows_[2].w() -= kNear * kFar / (kFar - kNear);
}

std::optional<V2> Projection::Project(V3 point) const
{
    if (extent_.x() <= 0 || extent_.y() <= 0) return {};
    const edt::Vec4f p{point, 1.f};
    const float w = rows_[3].Dot(p);
    if (w < kNear || w >= kFar) return {};
    const V2 ndc{rows_[0].Dot(p) / w, -rows_[1].Dot(p) / w};
    return origin_ + (ndc + 1.f) * 0.5f * extent_;
}

V2 Projection::ProjectSprite(V2 point) const
{
    return origin_ + view_.Project(point) / V2{1280.f, 720.f} * extent_;
}

V2 Projection::UnprojectSprite(V2 pixel) const
{
    return ((pixel - origin_) * V2{1280.f, 720.f} / extent_ - view_.offset) / view_.zoom;
}

V3 Projection::Ray(V2 pixel) const
{
    if (extent_.x() <= 0 || extent_.y() <= 0) return forward_;
    const V2 offset = (2.f * (pixel - origin_) - extent_) * (kTanHalfFov / extent_.y());
    return (forward_ + right_ * offset.x() - up_ * offset.y()).Normalized();
}

std::optional<std::size_t> Projection::Pick(std::span<const Box> boxes, V2 pixel) const
{
    const V2 local = pixel - origin_;
    if (local.x() < 0 || local.y() < 0 || local.x() >= extent_.x() || local.y() >= extent_.y()) return {};
    const V3 ray = Ray(pixel);
    const float cosine = ray.Dot(forward_);
    float distance = kFar / cosine;
    std::optional<std::size_t> selected;
    for (std::size_t i = 0; i != boxes.size(); ++i)
    {
        if (Intersect(boxes[i], eye_, ray, kNear / cosine, distance)) selected = i;
    }
    return selected;
}
}  // namespace keke
