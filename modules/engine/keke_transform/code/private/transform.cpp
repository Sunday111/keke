#include <algorithm>
#include <cmath>
#include <keke_transform/transform.hpp>
#include <limits>
#include <stdexcept>

namespace keke
{
using edt::Vec3f;
std::optional<Basis> Basis::TryInverse() const
{
    const auto row_x = y.Cross(z);
    const auto row_y = z.Cross(x);
    const auto row_z = x.Cross(y);
    const float determinant = x.Dot(row_x);
    if (!std::isfinite(determinant) || std::abs(determinant) <= 1e-7f * x.Length() * y.Length() * z.Length()) return {};
    return Basis{
        .x = Vec3f{row_x.x(), row_y.x(), row_z.x()} / determinant,
        .y = Vec3f{row_x.y(), row_y.y(), row_z.y()} / determinant,
        .z = Vec3f{row_x.z(), row_y.z(), row_z.z()} / determinant};
}
Basis Basis::Inverse() const
{
    if (const auto inverse = TryInverse()) return *inverse;
    throw std::invalid_argument("Cannot invert a singular parent transform");
}

LocalPose RelativePose(const TransformFrame& parent, const TransformFrame& child)
{
    const auto inverse = parent.Axes().Inverse();
    TransformFrame local{
        .position = inverse.Vector(child.position - parent.position),
        .x = inverse.Vector(child.x),
        .y = inverse.Vector(child.y),
        .z = inverse.Vector(child.z)};
    Vec3f scale{local.x.Length(), local.y.Length(), local.z.Length()};
    if (!(scale.Min() > 0) || !std::isfinite(scale.Max()) || !std::isfinite(local.position.SquaredLength()))
    {
        throw std::invalid_argument("Cannot decompose degenerate local pose");
    }
    if (local.x.Dot(local.y.Cross(local.z)) < 0) scale.x() = -scale.x();
    local.x /= scale.x();
    local.y /= scale.y();
    local.z /= scale.z();
    if (std::max({std::abs(local.x.Dot(local.y)), std::abs(local.y.Dot(local.z)), std::abs(local.x.Dot(local.z))}) >
        1e-5f)
    {
        throw std::invalid_argument("KeepWorld would require shear");
    }
    const auto stored = Basis::Rotation(LocalPose{.basis = local, .scale = scale}.Rotation());
    const auto restored = parent.Compose(TransformFrame::From(local.position, stored.Scaled(scale)));
    auto matches = [](Vec3f expected, Vec3f actual)
    {
        for (std::size_t i = 0; i < 3; ++i)
        {
            if (!std::isfinite(actual[i]) ||
                std::abs(actual[i] - expected[i]) > 1.e-5f * std::max(1.f, std::abs(expected[i])))
            {
                return false;
            }
        }
        return true;
    };
    if (!matches(child.position, restored.position) || !matches(child.x, restored.x) || !matches(child.y, restored.y) ||
        !matches(child.z, restored.z))
    {
        throw std::invalid_argument("KeepWorld would lose transform precision");
    }
    return {.basis = local, .scale = scale};
}

Basis Basis::Planar(float radians)
{
    if (!std::isfinite(radians)) throw std::invalid_argument("Invalid angle");
    const float c = std::cos(radians), s = std::sin(radians);
    return {.x = {c, s, 0}, .y = {-s, c, 0}, .z = {0, 0, 1}};
}

Basis Basis::Rotation(Quaternion rotation)
{
    float norm = rotation.xyz.SquaredLength() + rotation.w * rotation.w;
    if (!(norm > 0) || !std::isfinite(norm)) throw std::invalid_argument("Invalid quaternion");
    auto rotate = [&](Vec3f v)
    {
        return v + rotation.xyz.Cross(rotation.xyz.Cross(v) + rotation.w * v) * (2.f / norm);
    };
    return {.x = rotate(Vec3f::AxisX()), .y = rotate(Vec3f::AxisY()), .z = rotate(Vec3f::AxisZ())};
}

Quaternion Quaternion::Normalized() const
{
    const float length = std::sqrt(xyz.SquaredLength() + w * w);
    if (!std::isfinite(length) || length < 1e-12f) throw std::invalid_argument("Invalid quaternion");
    float sign = 1.f;
    for (float part : {w, xyz.x(), xyz.y(), xyz.z()})
    {
        if (part < 0 || part > 0)
        {
            sign = std::copysign(1.f, part);
            break;
        }
    }
    const float factor = std::abs(length - 1.f) < 4 * std::numeric_limits<float>::epsilon() ? sign : sign / length;
    return {.xyz = xyz * factor, .w = w * factor};
}

Quaternion Quaternion::FromEuler(Vec3f radians)
{
    const auto a = radians * .5f;
    const float cx = std::cos(a.x()), cy = std::cos(a.y()), cz = std::cos(a.z());
    const float sx = std::sin(a.x()), sy = std::sin(a.y()), sz = std::sin(a.z());
    return Quaternion{
        .xyz = {sx * cy * cz - cx * sy * sz, cx * sy * cz + sx * cy * sz, cx * cy * sz - sx * sy * cz},
        .w = cx * cy * cz + sx * sy * sz}
        .Normalized();
}

Vec3f Quaternion::Euler() const
{
    const auto axes = Basis::Rotation(*this);
    const float horizontal = std::hypot(axes.x.x(), axes.x.y());
    if (horizontal < 1.e-6f) return {0, std::atan2(-axes.x.z(), horizontal), std::atan2(-axes.y.x(), axes.y.y())};
    return {
        std::atan2(axes.y.z(), axes.z.z()),
        std::atan2(-axes.x.z(), horizontal),
        std::atan2(axes.x.y(), axes.x.x())};
}

Quaternion LocalPose::Rotation() const
{
    const auto& [position, x, y, z] = basis;
    const float trace = x.x() + y.y() + z.z();
    if (trace > 0) return Quaternion{.xyz = {y.z() - z.y(), z.x() - x.z(), x.y() - y.x()}, .w = 1 + trace}.Normalized();
    if (x.x() >= y.y() && x.x() >= z.z())
    {
        return Quaternion{.xyz = {1 + x.x() - y.y() - z.z(), x.y() + y.x(), x.z() + z.x()}, .w = y.z() - z.y()}
            .Normalized();
    }
    if (y.y() >= z.z())
    {
        return Quaternion{.xyz = {x.y() + y.x(), 1 + y.y() - x.x() - z.z(), y.z() + z.y()}, .w = z.x() - x.z()}
            .Normalized();
    }
    return Quaternion{.xyz = {x.z() + z.x(), y.z() + z.y(), 1 + z.z() - x.x() - y.y()}, .w = x.y() - y.x()}
        .Normalized();
}
}  // namespace keke
