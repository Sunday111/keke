#pragma once

#include <cstdint>
#include <functional>
#include <keke_editor/command.hpp>
#include <keke_klvk/projection.hpp>
#include <string_view>

namespace kiki
{
class Context;
}

namespace keke
{
enum class Action : std::uint8_t
{
    None,
    Play,
    Pause,
    Step,
    Stop,
    RunPlayer,
    ReloadCode,
#ifdef KEKE_HOT_RELOAD
    RestartOnce,
    CancelReplay,
#endif
    Close
};

class Viewports;
class Renderer;
class Editor
{
public:
    explicit Editor(const std::filesystem::path& scene_path, SceneContext context = {});
    ~Editor();
    Editor(const Editor&) = delete;
    Editor& operator=(const Editor&) = delete;

    void AppendDraftVisuals(Frame& frame) const;
    [[nodiscard]] ViewTransform Camera(const Frame&) const;
    [[nodiscard]] const Scene& Draft() const { return draft_; }
    std::uint64_t dropped_ticks{};
    bool external_player = false;
#ifdef KEKE_HOT_RELOAD
    enum class ReloadState : std::uint8_t
    {
        Idle,
        Pending,
        Building,
        Replaying
    };
    bool replay{}, offer_restart{};
    std::string replay_progress;
    std::string_view replay_reason;
    ReloadState reload_state = ReloadState::Idle;
#endif
    [[nodiscard]] kiki::Rect Canvas() const;
    Viewports& Views();
    void RenderViews(kiki::Context& ui, Renderer& renderer, const Frame* frame, bool playing, uint64_t tick);
    Action
    Draw(kiki::Context&, V2 framebuffer, bool playing, bool paused, const Status&, const Frame* preview = nullptr);
    [[nodiscard]] bool Save();
    [[nodiscard]] bool HasPrefabConflicts() const;
    [[nodiscard]] bool IsDirty() const;
    [[nodiscard]] std::uint64_t Version() const;
    [[nodiscard]] std::uint64_t AssetVersion() const;
    [[nodiscard]] const std::filesystem::path& ScenePath() const;
    [[nodiscard]] bool RequestClose(kiki::Context&);

    using Panel = std::function<void(kiki::Context&, const Scene&, std::string_view selected_id)>;
    void RegisterPanel(std::string title, Panel draw);
    void RegisterCommand(EditorCommand command);
    void Select(std::string_view id);

private:
    Scene draft_;
    struct State;
    std::unique_ptr<State> state_;
};
}  // namespace keke
