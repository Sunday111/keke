#pragma once
#include <algorithm>
#include <cmath>
#include <keke_klvk/projection.hpp>
#include <kiki/ui.hpp>
#include <optional>
namespace keke
{
class SceneCamera
{
public:
    void CancelDrag() { panning_ = orbiting_ = false; }
    float Zoom() const { return zoom_; }
    void Update(
        kiki::Context& ui,
        kiki::Rect viewport,
        const kiki::ImageRegion& image,
        const Frame& frame,
        std::optional<V3> selected)
    {
        const bool remapped = mapping_.position != viewport.position || mapping_.size != viewport.size;
        mapping_ = viewport;
        const auto mouse = ui.MousePosition() - viewport.position;
        const bool flat = frame.boxes.empty();
        auto owns = [&](V2 point)
        {
            return viewport.Contains(point) && ui.ImageContains(image, point);
        };
        auto drag = [&](kiki::ButtonId button, bool& active) -> std::optional<V2>
        {
            const auto release = ui.MouseReleasePosition(button);
            const bool down = ui.MouseDown(button);
            const auto previous = ui.MousePosition() - ui.MouseDelta();
            if (ui.MouseClicked(button))
            {
                const auto tail = active && !remapped && down && release ? *release - previous : V2{};
                const auto start = ui.MousePressPosition(button);
                const bool accepted = viewport.Contains(start) && ui.ImagePressed(image, button);
                active = accepted && down;
                if (accepted) return tail + (down ? ui.MousePosition() : release.value_or(start)) - start;
                if (tail != V2{}) return tail;
                return {};
            }
            if (!active) return {};
            active = down;
            if (remapped || (!down && !release)) return {};
            return (down ? ui.MousePosition() : *release) - previous;
        };
        const auto pan = drag(kiki::ButtonId::Middle, panning_);
        const auto orbit = drag(kiki::ButtonId::Right, orbiting_);
        const bool inside = owns(ui.MousePosition());
        if (!inside && !pan && !orbit) return;
        const float wheel = inside ? ui.Scroll().y() : 0;
        const bool focus = ui.KeyPressed(kiki::Key::F) && selected.has_value();
        if (ui.KeyPressed(kiki::Key::Home))
        {
            *this = {};
            return;
        }
        if (pan.value_or(V2{}) == V2{} && orbit.value_or(V2{}) == V2{} && !focus && std::abs(wheel) < .001f) return;
        if (flat)
        {
            const V2 stretch = V2{1280, 720} / viewport.size;
            const V2 cursor = mouse * stretch;
            const float next = std::clamp(zoom_ * std::pow(1.15f, wheel), .125f, 12.f);
            offset_ = cursor - (cursor - offset_) * (next / zoom_);
            zoom_ = next;
            if (pan || orbit) offset_ += (pan ? *pan : *orbit) * stretch;
            if (focus) offset_ = V2{640, 360} - V2{640.f + 80.f * selected->x(), 360.f - 80.f * selected->y()} * zoom_;
            return;
        }
        const auto pose = Pose(frame);
        V3 dir = *pose.eye - pose.target;
        const float range = std::clamp(dir.Length(), .05f, 500.f);
        float pitch = std::asin(std::clamp(dir.z() / range, -1.f, 1.f));
        float yaw = std::atan2(dir.y(), dir.x());
        if (orbit)
        {
            yaw -= orbit->x() * .008f;
            pitch = std::clamp(pitch + orbit->y() * .008f, -1.54f, 1.54f);
        }
        target_ = focus ? *selected : pose.target;
        if (pan)
        {
            V3 right{-std::sin(yaw), std::cos(yaw), 0.f};
            V3 up = dir.Cross(right) / range;
            target_ += (up * pan->y() - right * pan->x()) * (range / viewport.size.y());
        }
        const float next = std::clamp(range * std::pow(.86f, wheel), .05f, 500.f);
        eye_ = target_ + V3{std::cos(pitch) * std::cos(yaw), std::cos(pitch) * std::sin(yaw), std::sin(pitch)} * next;
    }
    [[nodiscard]] ViewTransform Pose(const Frame& frame) const
    {
        if (frame.boxes.empty()) return {.offset = offset_, .zoom = zoom_};
        return {.eye = eye_.value_or(frame.eye), .target = eye_ ? target_ : frame.target};
    }

private:
    kiki::Rect mapping_{};
    bool orbiting_ = false, panning_ = false;
    V2 offset_{};
    float zoom_ = 1;
    V3 target_{};
    std::optional<V3> eye_;
};
}  // namespace keke
