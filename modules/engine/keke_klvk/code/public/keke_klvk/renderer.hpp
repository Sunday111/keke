#pragma once

#include <keke_klvk/projection.hpp>
#include <klvk/rhi/graphics.hpp>
#include <klvk_rhi/policy.hpp>
#include <memory>

namespace klvk
{
class Application;
}

namespace keke
{
class Renderer
{
public:
    [[nodiscard]] static klvk::rhi::Requirements Requirements();
    explicit Renderer(klvk::Application& app, std::filesystem::path content = {});
    ~Renderer();
    void InvalidateScene() noexcept;
    static constexpr edt::Vec4f Background{.028f, .045f, .072f, 1.f};
    void Draw(const Frame& frame, V2 origin, V2 extent);
    void Display(const Frame&, kiki::Rect canvas, const ViewTransform& view = {});
    void DrawTarget(const Frame&, const klvk::rhi::Texture&, const ViewTransform& view = {});

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}  // namespace keke
