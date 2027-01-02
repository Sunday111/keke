#include <unistd.h>

#include <algorithm>
#include <iostream>
#include <keke_app/application.hpp>
#include <keke_editor/editor.hpp>
#include <keke_editor/extension.hpp>
#include <keke_scene/scene.hpp>
#include <keke_scene/visuals.hpp>
#include <klvk/kiki/style.hpp>
#include <klvk/platform/os/os.hpp>
#include <klvk/window.hpp>
#include <map>
#include <nlohmann/json.hpp>

#ifdef KEKE_HOT_RELOAD
#include <future>

#include "hot_reload.hpp"
#endif
#include "editor_application.hpp"
#include "editor_restart.hpp"
#include "player_process.hpp"
#include "rendering_panel.hpp"
#include "viewport.hpp"
namespace keke
{
namespace
{
namespace fs = std::filesystem;
class EditorHost final : public EditorApplication
{
public:
    EditorHost(
        const EditorExtensions& extensions,
        Engine& engine,
        std::string_view target,
        std::string_view slug,
        std::string_view manifest,
        Restart& restart)
        : EditorApplication(engine.Host()),
          restart_(restart),
          extensions_(extensions),
          engine_(engine),
          target_(target),
          slug_(slug),
          manifest_(manifest)
    {
    }

#ifdef KEKE_HOT_RELOAD
    ~EditorHost() override
    {
        replay_.reset();
        if (check_.valid()) check_.wait();
        if (build_.valid()) build_.wait();
        game_.reset();
    }
#endif

private:
#ifdef KEKE_HOT_RELOAD
    std::optional<GameplayWatcher> watcher_;
    std::future<std::unique_ptr<GameplayCode>> build_;
    bool retry_{};
    std::string reload_message_;
    std::chrono::steady_clock::time_point notice_until_;

    void DisableWatcher(const std::exception& ex)
    {
        watcher_.reset();
        std::cerr << "Automatic reload disabled. " << ex.what() << '\n';
        reload_message_ = "Automatic reload disabled. Use Reload C++.";
        notice_until_ = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    }

    using Clock = std::chrono::steady_clock;
    std::future<void> check_;
    std::optional<std::uint64_t> requested_run_;
    bool requested_replay_{};

    std::string_view ReplayReason() const
    {
        if (!game_) return {};
        if (!watcher_) return "Replay needs the gameplay source watcher";
        if (auto reason = engine_.ReplayUnavailable(); !reason.empty()) return reason;
        return history_.Unavailable();
    }

    void Notice(std::string message)
    {
        std::cerr << message << '\n';
        reload_message_ = std::move(message);
        if (reload_message_.ends_with('\n')) reload_message_.pop_back();
        if (reload_message_.contains('\n')) reload_message_ = "Reload failed. See terminal for build diagnostics.";
        notice_until_ = Clock::now() + std::chrono::seconds(5);
    }

    bool Eligible()
    {
        if (!requested_replay_) return true;
        const auto reason = ReplayReason();
        if (reason.empty()) return true;
        editor_->offer_restart = true;
        Notice("Replay unavailable. " + std::string(reason));
        return false;
    }

    void StartBuild(bool restart_once)
    {
        retry_ = false;
        if (watcher_) watcher_->Started();
        requested_run_ = run_id_;
        requested_replay_ = game_ && editor_->replay && !restart_once;
        if (!Eligible()) return;
        build_ = std::async(
            std::launch::async,
            [slug = slug_, target = target_] { return std::make_unique<GameplayCode>(slug, target); });
        notice_until_ = {};
    }

    void FinishBuild()
    {
        std::shared_ptr<GameplayCode> next = build_.get();
        if (!Eligible()) return;
        auto factory = [&]
        {
            return std::unique_ptr<GameModule>(next->module());
        };
        if (requested_replay_)
        {
            Freeze(engine_, next, factory);
            return;
        }
        const auto& draft = editor_->Draft();
        Validate(draft);
        Frame test;
        auto candidate =
            engine_.PrepareReplacement(next, factory, test, draft, seed_, game_ ? GameMode::Play : GameMode::Preview);
        if (game_)
        {
            BeginPlay(draft, std::move(candidate));
        }
        else
        {
            editor_->AppendDraftVisuals(test);
            host_.activate(*candidate);
            preview_ = std::move(candidate);
            preview_version_ = editor_->Version();
            frame_ = std::move(test);
        }
        error_.clear();
        Notice(std::string("C++ reloaded (") + (game_ ? (paused_ ? "Paused" : "Play") : "Preview") + ")");
    }

    void CatchUp()
    {
        if (check_.valid()) return;
        const auto deadline = Clock::now() + std::chrono::milliseconds(3);
        do
        {
            if (AdvanceReplay(1))
            {
                check_ = std::async(std::launch::async, [slug = slug_] { RunGameplayBuild(slug, true); });
                return;
            }
        } while (Clock::now() < deadline);
    }

    void UpdateReload(Action action)
    {
        using namespace std::chrono_literals;
        auto& editor = *editor_;
        // Observe readiness before draining source events, including edits during the last batch.
        const bool ready = build_.valid() && build_.wait_for(0s) == std::future_status::ready;
        const bool checked = check_.valid() && check_.wait_for(0s) == std::future_status::ready;
        const auto now = Clock::now();
        try
        {
            if (watcher_) watcher_->Poll(now);
        }
        catch (const std::exception& ex)
        {
            DisableWatcher(ex);
            replay_.reset();
            requested_run_.reset();
        }
        const bool pending = watcher_ && watcher_->Pending();
        const bool blocked = editor.external_player || editor.HasPrefabConflicts();
        const bool stale = requested_run_ != run_id_;
        if (stale) retry_ = false;
        try
        {
            if (replay_ && (pending || blocked || stale || action == Action::CancelReplay || close_))
            {
                replay_.reset();
                Notice(pending ? "Replay superseded by a source edit" : "Replay cancelled");
            }
            if (checked)
            {
                if (replay_)
                {
                    check_.get();
                    PublishReplay();
                    ++editor.Views().draws;
                    error_.clear();
                    Notice("Replayed through tick " + std::to_string(tick_));
                }
                else
                {
                    check_ = {};
                }
            }
            else if (replay_)
            {
                CatchUp();
            }
            if (ready)
            {
                if (pending || blocked || stale || close_)
                {
                    build_ = {};
                    retry_ = blocked && !stale;
                }
                else
                {
                    FinishBuild();
                }
            }
            const bool manual = action == Action::ReloadCode || action == Action::RestartOnce;
            if (!build_.valid() && !check_.valid() && !replay_ && !blocked && !close_ &&
                (manual || (pending ? watcher_->Due(now) : retry_)))
            {
                StartBuild(action == Action::RestartOnce);
            }
        }
        catch (const std::exception& ex)
        {
            replay_.reset();
            Notice(std::string("Reload failed. ") + ex.what());
        }
    }

    void ReloadControls()
    {
        auto& editor = *editor_;
        using State = Editor::ReloadState;
        editor.reload_state = replay_                                       ? State::Replaying
                              : retry_ || (watcher_ && watcher_->Pending()) ? State::Pending
                              : (build_.valid() || check_.valid())          ? State::Building
                                                                            : State::Idle;
        editor.replay_reason = ReplayReason();
        if (replay_)
        {
            editor.replay_progress =
                check_.valid() ? "Checking build..."
                               : "Replay " + std::to_string(replay_->game->Cursor()) + "/" + std::to_string(tick_);
        }
    }
#endif

    fs::path DefaultScene(std::string_view) const override
    {
        const auto project = ReadJsonFile(manifest_);
        const auto scene = project.value("scene", std::string{});
        if (scene.empty()) throw std::runtime_error("Missing default scene in " + manifest_.string());
        return fs::canonical(manifest_.parent_path() / scene);
    }

    fs::path ResolveScene(fs::path source) override
    {
        if (fs::weakly_canonical(source).parent_path().parent_path() == klvk::os::GetExecutableDir() / "content")
        {
            throw std::runtime_error("Provide --project with a source scene outside the build directory.");
        }
        const auto settings = source.parent_path() / "rendering.json";
        if (source == settings || (fs::exists(settings) && fs::equivalent(source, settings)))
        {
            throw std::invalid_argument(
                "Choose a different scene path. rendering.json is reserved for graphics settings.");
        }
        return source;
    }

    void Open(const fs::path& source) override
    {
        editor_ = std::make_unique<Editor>(source, host_.context);
        editor_->Views().Attach(*this);
#ifdef KEKE_HOT_RELOAD
        try
        {
            watcher_.emplace(GameplayWatcher::SourceRoot(slug_));
        }
        catch (const std::exception& ex)
        {
            DisableWatcher(ex);
        }
#endif
        if (initial_selection_) editor_->Select(*initial_selection_);
        if (EmbedDiagnostics())
        {
            editor_->RegisterPanel(
                "Diagnostics",
                [this](kiki::Context&, const Scene&, std::string_view) { DrawDiagnostics(); });
        }
        SelectProjectSettings();
        editor_->RegisterPanel(
            "Project Settings",
            [this](kiki::Context& ui, const Scene&, std::string_view selected)
            {
                rendering_->Draw(
                    ui,
                    GetCapabilities(),
                    GetResolution(),
                    GetGraphicsRequirements(),
                    GetRenderingSettings(),
                    selected);
            });
        extensions_.Configure(*editor_);
        GetWindow().SetTitle(("Keke  /  " + editor_->Draft().name).c_str());
    }
    void SelectProjectSettings()
    {
        // Startup resolves rendering.json beside the scene. Keep each directory's
        // draft separate so opening another scene never applies or loses edits.
        const auto root = editor_->ScenePath().parent_path();
        style_error_.clear();
        const auto style = root / "editor.style.json";
        try
        {
            GetUi().SetStyleOverride(fs::exists(style) ? klvk::KikiStyleSchema{}.Load(style) : kiki::Style{});
        }
        catch (const std::exception& e)
        {
            GetUi().SetStyleOverride({});
            style_error_ = "editor.style.json: " + std::string(e.what());
        }
        rendering_ = &rendering_panels_.try_emplace(root, root).first->second;
    }

    bool HasOtherDrafts() const
    {
        return std::ranges::any_of(
            rendering_panels_,
            [this](const auto& entry) { return &entry.second != rendering_ && entry.second.IsDirty(); });
    }

    bool HasSettingsDrafts() const { return rendering_->IsDirty() || HasOtherDrafts(); }

    bool WantsToClose() const override
    {
        if (close_) return true;
        if (!Application::WantsToClose()) return false;
        if (!editor_ || !GetWindow().ShouldClose()) return true;
        if (!editor_->IsDirty() && !HasSettingsDrafts()) return true;
        request_close_ = true;
        return false;
    }
    void Stop()
    {
#ifdef KEKE_HOT_RELOAD
        editor_->offer_restart = false;
#endif
        EndPlay();
        paused_ = false;
    }
    void Preview()
    {
        if (editor_->HasPrefabConflicts())
        {
            preview_version_.reset();
            preview_.reset();
            return;
        }
        if (preview_version_ == editor_->Version()) return;
        try
        {
            preview_version_ = editor_->Version();
            preview_.reset();
            Validate(editor_->Draft());
            preview_ = InstantiateGame(host_.factory, editor_->Draft(), seed_, GameMode::Preview);
            Extract(*preview_);
            editor_->AppendDraftVisuals(frame_);
            host_.activate(*preview_);
            error_.clear();
        }
        catch (const std::exception& ex)
        {
            preview_.reset();
            error_ = ex.what();
        }
    }
    void BetweenFrames() override
    {
        const bool was_deciding = std::exchange(deciding_, request_close_ || GetUi().HasModal());
        if (deciding_)
        {
            if (!was_deciding && (GetWindow().Minimized() || !GetWindow().HasInputFocus())) GetWindow().Restore();
            return;
        }
        editor_->Views().BetweenFrames();
    }
    void Tick() override {}
    void BeforeSwapchainRender() override
    {
        const auto size = GetUi().Size();
#ifdef KEKE_HOT_RELOAD
        ReloadControls();
#endif
        auto& editor = *editor_;
        bool close_requested = false;
        if (request_close_)
        {
            request_close_ = false;
            GetWindow().CancelClose();
            close_requested = !GetUi().HasModal() && editor.RequestClose(GetUi());
        }
        if (!game_) Preview();
        try
        {
            const auto running = child_.Poll();
            if (!running && editor.external_player) error_ = "Player exited";
            editor.external_player = running;
        }
        catch (const std::exception& e)
        {
            editor.external_player = false;
            error_ = e.what();
        }
        Status status{.outcome = Outcome::Running, .score = 0, .message = error_.empty() ? style_error_ : error_};
        if (game_)
        {
            try
            {
                status = game_->Inspect();
            }
            catch (const std::exception& e)
            {
                Stop();
                status.message = e.what();
            }
        }
#ifdef KEKE_HOT_RELOAD
        if (std::chrono::steady_clock::now() < notice_until_) status.message = reload_message_;
#endif
        editor.dropped_ticks = DroppedTicks();
        auto action = editor.Draw(
            GetUi(),
            size,
            game_ != nullptr,
            paused_,
            status,
            game_ ? &frame_ : (preview_ ? &frame_ : nullptr));
        try
        {
            if (asset_version_ != editor.AssetVersion())
            {
                asset_version_ = editor.AssetVersion();
                SelectProjectSettings();
                InvalidateScene();
                preview_version_.reset();
            }
            auto& ui = GetUi();
            constexpr auto discard = "Discard rendering settings?";
            if (close_requested) action = Action::Close;
            if (GetWindow().Drawable() && ui.BeginModal(discard))
            {
                ui.WrappedText("Closing discards unsaved rendering settings in all scene directories.");
                if (ui.Button("Discard and Close")) close_ = true;
                ui.SameLine();
                if (ui.Button("Cancel")) ui.CloseModal();
                ui.EndModal();
            }
            const bool can_restart = !game_ && !editor.external_player && CanRestartInteractively();
            if (GetWindow().Drawable() && ui.HasModal() &&
                rendering_->Confirm(ui, editor, can_restart, HasOtherDrafts()))
            {
                restart_ = {
                    .scene = editor.ScenePath(),
                    .manifest = manifest_path_,
                    .selection = rendering_->Selection(),
                    .seed = seed_};
                close_ = true;
                return;
            }
            switch (action)
            {
            case Action::Close:
                if (HasSettingsDrafts())
                {
                    ui.OpenModal(discard);
                }
                else
                {
                    close_ = true;
                }
                break;
            case Action::ReloadCode:
#ifdef KEKE_HOT_RELOAD
            case Action::RestartOnce:
            case Action::CancelReplay:
#endif
                break;
            case Action::RunPlayer:
                child_.Launch(
                    GetExecutableDir() / (slug_ + "_player"),
                    editor.Draft(),
                    seed_,
                    editor.ScenePath().parent_path(),
                    GetBackend(),
                    GetRenderingSettings());
                editor.external_player = true;
                error_ = "Player launched";
                break;
            case Action::Play:
                asset_root_ = editor.ScenePath().parent_path();
                Validate(editor.Draft());
                BeginPlay(editor.Draft(), InstantiateGame(host_.factory, editor.Draft(), seed_, GameMode::Play));
                preview_.reset();
                paused_ = false;
                preview_version_.reset();
                break;
            case Action::Pause:
                paused_ = !paused_;
                ResetInput();
                break;
            case Action::Step:
                break;
            case Action::Stop:
                child_.Stop();
                Stop();
                break;
            case Action::None:
                break;
            }
            if (game_)
            {
                UpdatePlay(
                    editor.Views(),
                    GetUi(),
                    std::chrono::nanoseconds{GetLastFrameDurationNanoseconds()},
                    paused_,
                    action);
            }
#ifdef KEKE_HOT_RELOAD
            UpdateReload(action);
#endif
            if (game_)
            {
                if (need_frame_)
                {
                    Extract(*game_);
                    ++editor.Views().draws;
                    need_frame_ = false;
                }
            }
            else
            {
                Preview();
            }
            editor.Views().FinishInput(GetUi());
            editor.RenderViews(
                GetUi(),
                *renderer_,
                game_ || preview_ ? &frame_ : nullptr,
                game_ != nullptr,
                game_ ? tick_ : 0);
        }
        catch (const std::exception& e)
        {
            Stop();
            error_ = e.what();
            preview_.reset();
            preview_version_ = editor.Version();
            editor.RenderViews(GetUi(), *renderer_, nullptr, false, 0);
        }
    }
    Restart& restart_;
    std::map<fs::path, RenderingPanel> rendering_panels_;
    RenderingPanel* rendering_ = nullptr;
    const EditorExtensions& extensions_;
    [[maybe_unused]] Engine& engine_;
    std::string target_;
    std::uint64_t asset_version_{};
    std::string slug_;
    fs::path manifest_;
    PlayerProcess child_;
    std::unique_ptr<Editor> editor_;
    std::optional<std::uint64_t> preview_version_;
    std::unique_ptr<Game> preview_;
    std::string error_;
    std::string style_error_;
    bool paused_ = false, close_ = false;
    bool deciding_{};
    mutable bool request_close_ = false;
};
}  // namespace
static int FinishEditor(int result, char** argv, const Restart& restart)
{
    if (result != 0 || restart.scene.empty()) return result;
    // Both the graphics host and the engine have shut down before exec.
    auto tokens = restart.Arguments(argv[0]);
    std::vector<char*> arguments;
    arguments.reserve(tokens.size() + 1);
    for (auto& token : tokens) arguments.push_back(token.data());
    arguments.push_back(nullptr);
    execv("/proc/self/exe", arguments.data());
    std::cerr << std::system_error(errno, std::generic_category(), "Restart editor").what() << '\n';
    return 1;
}
int RunEditorProject(
    int argc,
    char** argv,
    std::string_view slug,
    std::string_view manifest,
    std::string_view target,
    Composition (*project)(EditorExtensions&))
{
    EditorExtensions extensions;
    Restart restart;
    const int result = RunProject(
        argc,
        argv,
        [&] { return project(extensions); },
        [&](Engine& engine)
        { return EditorHost(extensions, engine, target, slug, manifest, restart).Launch(argc, argv, slug); });
    return FinishEditor(result, argv, restart);
}
}  // namespace keke
