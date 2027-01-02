#pragma once
#include <keke_app/host.hpp>
#include <keke_game/fixed_input.hpp>
#include <keke_klvk/renderer.hpp>
#include <keke_scene/visuals.hpp>
#include <kiki/ui.hpp>
#include <klvk/application.hpp>
#include <klvk/events/event_manager.hpp>
#include <optional>
namespace keke
{
class Application : public klvk::Application
{
public:
    explicit Application(GameHost host);
    int Launch(int argc, char** argv, std::string_view slug);
    void Initialize() override;
    void Tick() override;

protected:
    [[nodiscard]] klvk::rhi::Requirements GetGraphicsRequirements() const override { return Renderer::Requirements(); }
    [[nodiscard]] virtual std::filesystem::path DefaultScene(std::string_view slug) const;
    virtual std::filesystem::path ResolveScene(std::filesystem::path path) { return path; }
    std::optional<std::string> initial_selection_;
    std::filesystem::path manifest_path_;
    virtual void Open(const std::filesystem::path& scene);

    void Start(const Scene&, const GameFactory& factory);
    void ResetGame(const Scene& scene, std::unique_ptr<Game> game);
    void ResetInput();
    void ReleaseInput();
    void ResetPointerBaseline() { last_cursor_.reset(); }
    void TrackReleases(const kiki::Context& ui);
    [[nodiscard]] std::uint64_t DroppedTicks() const { return ticks_.DroppedTicks(); }
    std::unique_ptr<Renderer> renderer_;
    const Input&
    SampleInput(kiki::Rect canvas, const kiki::ImageRegion* region = nullptr, const kiki::Context* source = nullptr);
    void Advance(std::chrono::nanoseconds elapsed, auto&& step)
    {
        ticks_.Advance(
            elapsed,
            [this, &step](const Input& sample)
            {
                step(sample);
                if (last_cursor_) ticks_.Pending().cursor = *last_cursor_;
            });
    }

    void Step(const Input& input);
    std::uint64_t tick_ = 0;
    bool need_frame_ = true;
    GameHost host_;
    std::unique_ptr<Game> game_;
    std::uint64_t seed_ = 7;
    Frame frame_;
    Frame extras_;
    VisualOwners owners_;
    void InvalidateScene() { renderer_->InvalidateScene(); }
    std::filesystem::path asset_root_;
    void Extract(const Game& game);
    static void
    PrepareVisuals(Frame& extras, VisualOwners& owners, const Scene& scene, const std::filesystem::path& root);
    static void AddVisuals(Frame& frame, Frame& extras, const VisualOwners& owners, auto& game)
    {
        frame.scene_root = extras.scene_root;
        for (size_t i = 0; i < owners.meshes.size(); ++i)
        {
            if (auto position = game.PositionOf(owners.meshes[i])) extras.boxes[i].center = *position;
        }
        for (size_t i = 0; i < owners.sprites.size(); ++i)
        {
            if (auto position = game.PositionOf(owners.sprites[i]))
            {
                extras.sprites[i].center = SpritePosition(*position);
            }
        }
        frame.boxes.append_range(extras.boxes);
        frame.sprites.append_range(extras.sprites);
    }

private:
    std::filesystem::path scene_;
    FixedInput ticks_;
    enum class InputSource : std::uint8_t
    {
        Player,
        MainViewport,
        SecondaryViewport
    };
    InputSource input_source_ = InputSource::Player;
    klvk::events::EventSubscription focus_;
    kiki::Rect mapping_{};
    std::optional<V2> last_cursor_;
};
}  // namespace keke
