#pragma once

#include <keke_game/game.hpp>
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
    void Draw(const Frame& frame, V2 origin, V2 extent);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}  // namespace keke
