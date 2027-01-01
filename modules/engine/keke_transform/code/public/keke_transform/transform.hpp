#pragma once
#include <edt/math/matrix.hpp>
#include <optional>

namespace keke
{
struct Quaternion
{
    edt::Vec3f xyz{};
    float w{1};
    [[nodiscard]] Quaternion Normalized() const;
    [[nodiscard]] static Quaternion FromEuler(edt::Vec3f radians);
    [[nodiscard]] edt::Vec3f Euler() const;
};

struct Basis
{
    edt::Vec3f x{1, 0, 0}, y{0, 1, 0}, z{0, 0, 1};
    [[nodiscard]] edt::Vec3f Vector(edt::Vec3f v) const { return x * v.x() + y * v.y() + z * v.z(); }
    [[nodiscard]] std::optional<Basis> TryInverse() const;
    [[nodiscard]] Basis Inverse() const;
    [[nodiscard]] Basis Compose(const Basis& local) const
    {
        return {.x = Vector(local.x), .y = Vector(local.y), .z = Vector(local.z)};
    }
    [[nodiscard]] Basis Scaled(edt::Vec3f scale) const
    {
        return {.x = x * scale.x(), .y = y * scale.y(), .z = z * scale.z()};
    }
    [[nodiscard]] static Basis Rotation(Quaternion rotation);
    [[nodiscard]] static Basis Planar(float radians);
};

struct TransformFrame
{
    edt::Vec3f position{};
    edt::Vec3f x{1, 0, 0}, y{0, 1, 0}, z{0, 0, 1};
    [[nodiscard]] Basis Axes() const { return {.x = x, .y = y, .z = z}; }
    [[nodiscard]] edt::Vec3f Vector(edt::Vec3f v) const { return Axes().Vector(v); }
    [[nodiscard]] TransformFrame Compose(const TransformFrame& local) const
    {
        return {
            .position = position + Vector(local.position),
            .x = Vector(local.x),
            .y = Vector(local.y),
            .z = Vector(local.z)};
    }
    [[nodiscard]] static TransformFrame From(edt::Vec3f position, Basis basis)
    {
        return {.position = position, .x = basis.x, .y = basis.y, .z = basis.z};
    }
};

struct LocalPose
{
    TransformFrame basis;
    edt::Vec3f scale;
    [[nodiscard]] Quaternion Rotation() const;
};

[[nodiscard]] LocalPose RelativePose(const TransformFrame& parent, const TransformFrame& child);
}  // namespace keke
