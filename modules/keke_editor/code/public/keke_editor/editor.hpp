#pragma once

#include <functional>
#include <keke_game/game.hpp>
#include <string_view>

namespace kiki
{
class Context;
}

namespace keke
{
enum class Action
{
    None,
    Play,
    Pause,
    Step,
    Stop,
    RunPlayer,
    Close
};

class Editor
{
public:
    explicit Editor(std::filesystem::path scene_path);
    ~Editor();
    Editor(const Editor&) = delete;
    Editor& operator=(const Editor&) = delete;

    void AppendDraftVisuals(Frame& frame) const;
    void PrepareView(Frame& frame);
    bool CameraChanged() const;
    [[nodiscard]] const Scene& Draft() const { return draft_; }
    std::uint64_t dropped_ticks{};
    bool external_player = false;
    V2 origin{}, extent{};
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
    void Select(std::string_view id);

private:
    Scene draft_;
    struct State;
    std::unique_ptr<State> state_;
};
}  // namespace keke
