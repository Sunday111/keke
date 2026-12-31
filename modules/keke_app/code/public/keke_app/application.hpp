#pragma once
#include <keke_game/game.hpp>
#include <keke_klvk/renderer.hpp>
#include <klvk/application.hpp>
namespace keke
{
class Application : public klvk::Application
{
public:
    int Launch(int argc, char** argv, std::string_view slug);
    void Initialize() override;
    void Tick() override;

protected:
    klvk::rhi::Requirements GetGraphicsRequirements() const override { return Renderer::Requirements(); }
    virtual std::filesystem::path ResolveScene(std::filesystem::path path) { return path; }
    std::string initial_selection_;
    virtual void Open(const std::filesystem::path& scene);
    virtual void Update(V2 framebuffer);
    void Start(const Scene&);
    void ResetInput();
    void Present(const Frame&, V2 origin, V2 extent);
    void Advance(V2 origin, V2 extent);
    std::unique_ptr<Game> game_;
    std::uint64_t seed_ = 7;
    Frame frame_;
    Frame extras_;
    std::vector<std::string> sprite_owners_, mesh_owners_;
    void InvalidateScene() { renderer_->InvalidateScene(); }
    std::filesystem::path asset_root_;
    void Extract(const Game& game);

private:
    std::filesystem::path scene_;
    std::unique_ptr<Renderer> renderer_;
    Input input_;
    bool cursor_ready_ = false;
    std::uint64_t debt_ = 0;
    std::optional<std::uint64_t> step_ns_;
};
}  // namespace keke
