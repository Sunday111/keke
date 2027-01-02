#pragma once

#include <keke_klvk/renderer.hpp>
#include <kiki/ui.hpp>
#include <klvk/application.hpp>
#include <klvk/ui/registered_ui_texture.hpp>

#include "scene_camera.hpp"

namespace keke
{
class Viewport
{
public:
    using Size = edt::Vec2<std::uint32_t>;
    static constexpr std::string_view Name = "Viewport";
    SceneCamera camera;
    kiki::ImageRegion image;
    kiki::Rect canvas;
    bool game = false;
    void Attach(klvk::Application& app);
    void Layout(kiki::Context& ui, bool playing);
    void Render(Renderer& renderer, const Frame* frame, bool playing, std::uint64_t tick);
    void Overlay(const kiki::DrawList& draws);
    [[nodiscard]] bool Visible() const { return image.clip.size.Min() > 0; }
    [[nodiscard]] Size Resolution() const { return size_; }

private:
    struct Surface
    {
        klvk::rhi::Texture target;
        std::unique_ptr<klvk::RegisteredUiTexture> registration;
    };
    std::optional<klvk::rhi::Graphics> gpu_;
    Surface surface_;
    Size size_{};
    std::optional<Size> fixed_;
    std::string error_;
    void Resize(Size size);
    void Capture(std::uint64_t tick, bool playing);
};
}  // namespace keke
