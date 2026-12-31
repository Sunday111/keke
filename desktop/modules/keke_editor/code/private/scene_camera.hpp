#pragma once
#include <algorithm>
#include <cmath>
#include <keke_game/game.hpp>
#include <kiki/ui.hpp>
#include <optional>
namespace keke
{
class SceneCamera
{
public:
    V2 Project(V2 pixel) const { return pixel * zoom_ + offset_; }
    float Zoom() const { return zoom_; }
    void Update(kiki::Context& ui, kiki::Rect viewport, const Frame& frame, std::optional<V3> selected)
    {
        const auto mouse = ui.MousePosition() - viewport.position;
        const bool flat = frame.boxes.empty();
        const float wheel = ui.Scroll().y();
        const bool pan = ui.MouseDown(kiki::ButtonId::Middle);
        const bool orbit = ui.MouseDown(kiki::ButtonId::Right);
        const bool focus = ui.KeyPressed(kiki::Key::F) && selected.has_value();
        if (ui.KeyPressed(kiki::Key::Home))
        {
            *this = {};
            dirty_ = true;
            return;
        }
        if (!pan && !orbit && !focus && std::abs(wheel) < .001f) return;
        dirty_ = true;
        const auto delta = ui.MouseDelta();
        if (flat)
        {
            const V2 stretch = V2{1280, 720} / viewport.size;
            const V2 cursor = mouse * stretch;
            const float next = std::clamp(zoom_ * std::pow(1.15f, wheel), .125f, 12.f);
            offset_ = cursor - (cursor - offset_) * (next / zoom_);
            zoom_ = next;
            if (pan || orbit) offset_ += delta * stretch;
            if (focus) offset_ = V2{640, 360} - V2{640.f + 80.f * selected->x(), 360.f - 80.f * selected->y()} * zoom_;
            return;
        }
        V3 dir = frame.eye - frame.target;
        const float range = std::clamp(dir.Length(), .05f, 500.f);
        float pitch = std::asin(std::clamp(dir.z() / range, -1.f, 1.f));
        float yaw = std::atan2(dir.y(), dir.x());
        if (orbit)
        {
            yaw -= delta.x() * .008f;
            pitch = std::clamp(pitch + delta.y() * .008f, -1.54f, 1.54f);
        }
        target_ = focus ? *selected : frame.target;
        if (pan)
        {
            V3 right{-std::sin(yaw), std::cos(yaw), 0.f};
            V3 up = dir.Cross(right) / range;
            target_ += (up * delta.y() - right * delta.x()) * (range / viewport.size.y());
        }
        const float next = std::clamp(range * std::pow(.86f, wheel), .05f, 500.f);
        eye_ = target_ + V3{std::cos(pitch) * std::cos(yaw), std::cos(pitch) * std::sin(yaw), std::sin(pitch)} * next;
    }
    bool Dirty() const { return dirty_; }
    void Apply(Frame& frame)
    {
        dirty_ = false;
        if (frame.boxes.empty())
        {
            for (auto& sprite : frame.sprites)
            {
                sprite.center = Project(sprite.center);
                sprite.size *= zoom_;
            }
            for (auto& label : frame.labels) label.position = Project(label.position);
        }
        else if (eye_)
        {
            frame.eye = *eye_;
            frame.target = target_;
        }
    }

private:
    bool dirty_ = false;
    V2 offset_{};
    float zoom_ = 1;
    V3 target_{};
    std::optional<V3> eye_;
};
}  // namespace keke
