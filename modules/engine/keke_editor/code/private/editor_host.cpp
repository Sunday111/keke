#include <unistd.h>

#include <algorithm>
#include <iostream>
#include <keke_app/application.hpp>
#include <keke_app/host.hpp>
#include <keke_editor/editor.hpp>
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
#include "player_process.hpp"
#include "rendering_panel.hpp"
namespace keke
{
namespace
{
namespace fs = std::filesystem;
struct Restart
{
    fs::path scene;
    std::string selection;
    std::uint64_t seed{};
};

class EditorHost final : public Application
{
public:
    EditorHost(
        void (*configure)(Editor&),
        std::string_view slug,
        std::string_view manifest,
        Restart& restart,
        GameFactory factory)
        : Application(std::move(factory)),
          restart_(restart),
          configure_(configure),
          slug_(slug),
          manifest_(manifest)
    {
    }

#ifdef KEKE_HOT_RELOAD
    ~EditorHost() override { game_.reset(); }
#endif

private:
    GameFactory Factory() const
    {
#ifdef KEKE_HOT_RELOAD
        if (code_) return code_->factory;
#endif
        return std::cref(factory_);
    }

#ifdef KEKE_HOT_RELOAD
    std::optional<GameplayWatcher> watcher_;
    std::unique_ptr<GameplayCode> code_;
    std::future<std::unique_ptr<GameplayCode>> build_;
    std::string reload_message_;
    std::chrono::steady_clock::time_point notice_until_;

    void DisableWatcher(const std::exception& ex)
    {
        watcher_.reset();
        std::cerr << "Automatic reload disabled. " << ex.what() << '\n';
        reload_message_ = "Automatic reload disabled. Use Reload C++.";
        notice_until_ = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    }

    void StartBuild()
    {
        build_ = std::async(std::launch::async, [slug = slug_] { return std::make_unique<GameplayCode>(slug); });
        if (watcher_) watcher_->Started();
        notice_until_ = {};
    }

    void UpdateReload()
    {
        const auto now = std::chrono::steady_clock::now();
        // Check readiness first so the subsequent poll includes edits made throughout the build.
        const bool ready = build_.valid() && build_.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
        try
        {
            if (watcher_) watcher_->Poll(now);
        }
        catch (const std::exception& ex)
        {
            DisableWatcher(ex);
        }
        const bool pending = watcher_ && watcher_->Pending();
        if (ready && pending)
        {
            build_ = {};  // Discard the superseded result, including any build error.
        }
        else if (ready)
        {
            FinishBuild();
        }
        if (!build_.valid() && watcher_ && watcher_->Due(now) && !editor_->external_player &&
            !editor_->HasPrefabConflicts())
        {
            StartBuild();
        }
        using State = Editor::ReloadState;
        editor_->reload_state = watcher_ && watcher_->Pending() ? State::Pending
                                : build_.valid()                ? State::Building
                                                                : State::Idle;
    }

    void FinishBuild()
    {
        std::unique_ptr<GameplayCode> next;
        try
        {
            next = build_.get();
            if (editor_->HasPrefabConflicts()) throw std::runtime_error("Resolve prefab conflicts before reloading");
            const auto& draft = editor_->Draft();
            Validate(draft);
            auto candidate = next->factory(draft, seed_, game_ ? GameMode::Play : GameMode::Preview);
            if (!candidate) throw std::runtime_error("Game factory returned null");
            Frame test;
            candidate->Draw(test);
            if (game_)
            {
                candidate->Inspect();
                ResetGame(draft, std::move(candidate));
            }
            else
            {
                editor_->AppendDraftVisuals(test);
                editor_->PrepareView(test);
                preview_ = std::move(candidate);
                preview_version_ = editor_->Version();
                frame_ = std::move(test);
            }
            code_ = std::move(next);
            error_.clear();
            reload_message_ = "C++ reloaded";
        }
        catch (const std::exception& ex)
        {
            std::cerr << ex.what() << '\n';
            reload_message_ = std::string("Reload failed. ") + ex.what();
            if (reload_message_.ends_with('\n')) reload_message_.pop_back();
            if (reload_message_.contains('\n')) reload_message_ = "Reload failed. See terminal for build diagnostics.";
        }
        notice_until_ = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    }
#endif

    fs::path DefaultScene(std::string_view) const override
    {
        const auto project = ReadJsonFile(manifest_);
        const auto scene = project.value("scene", std::string{});
        if (scene.empty()) throw std::runtime_error("Missing default scene in " + manifest_.string());
        return (manifest_.parent_path() / scene).lexically_normal();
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
        editor_ = std::make_unique<Editor>(source);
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
        editor_->Select(initial_selection_);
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
        if (configure_) configure_(*editor_);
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
        game_.reset();
        paused_ = false;
        ResetInput();
    }
    void Preview()
    {
        if (editor_->HasPrefabConflicts())
        {
            preview_version_.reset();
            preview_.reset();
            return;
        }
        const bool changed = preview_version_ != editor_->Version();
        if (!changed && (!preview_ || !editor_->CameraChanged())) return;
        try
        {
            if (changed)
            {
                preview_version_ = editor_->Version();
                preview_.reset();
                Validate(editor_->Draft());
                preview_ = Factory()(editor_->Draft(), seed_, GameMode::Preview);
            }
            Extract(*preview_);
            editor_->AppendDraftVisuals(frame_);
            editor_->PrepareView(frame_);
            error_.clear();
        }
        catch (const std::exception& ex)
        {
            preview_.reset();
            error_ = ex.what();
        }
    }
    void Update(V2 size) override
    {
#ifdef KEKE_HOT_RELOAD
        UpdateReload();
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
            if (ui.BeginModal(discard))
            {
                ui.WrappedText("Closing discards unsaved rendering settings in all scene directories.");
                if (ui.Button("Discard and Close")) close_ = true;
                ui.SameLine();
                if (ui.Button("Cancel")) ui.CloseModal();
                ui.EndModal();
            }
            const bool can_restart = !game_ && !editor.external_player && CanRestartInteractively();
            if (ui.HasModal() && rendering_->Confirm(ui, editor, can_restart, HasOtherDrafts()))
            {
                restart_ = {.scene = editor.ScenePath(), .selection = rendering_->Selection(), .seed = seed_};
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
                if (!build_.valid()) StartBuild();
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
                error_ = "Player launched";
                break;
            case Action::Play:
                preview_.reset();
                asset_root_ = editor.ScenePath().parent_path();
                Start(editor.Draft(), Factory());
                paused_ = false;
                preview_version_.reset();
                break;
            case Action::Pause:
                paused_ = !paused_;
                ResetInput();
                break;
            case Action::Step:
                if (game_ && paused_) game_->Tick({});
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
                if (!paused_ && action == Action::None)
                {
                    if (GetUi().HasModal())
                    {
                        ResetInput();
                    }
                    else
                    {
                        Advance(editor.origin, editor.extent);
                    }
                }
                Extract(*game_);
            }
            else
            {
                Preview();
            }
            if (game_ || preview_) Present(frame_, editor.origin, editor.extent);
        }
        catch (const std::exception& e)
        {
            Stop();
            error_ = e.what();
            preview_.reset();
            preview_version_ = editor.Version();
        }
    }
    Restart& restart_;
    std::map<fs::path, RenderingPanel> rendering_panels_;
    RenderingPanel* rendering_ = nullptr;
    void (*configure_)(Editor&);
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
    mutable bool request_close_ = false;
};
}  // namespace
int RunEditor(
    int argc,
    char** argv,
    std::string_view slug,
    std::string_view manifest,
    void (*configure)(Editor&),
    GameFactory factory)
{
    Restart restart;
    const int result = EditorHost(configure, slug, manifest, restart, std::move(factory)).Launch(argc, argv, slug);
    if (result != 0 || restart.scene.empty()) return result;
    // Tear down both the editor and graphics host before replacing this process.
    // A fresh session must read the saved project settings without CLI overrides.
    const auto seed = std::to_string(restart.seed);
    std::vector<std::string> tokens{argv[0], "--project", restart.scene.string(), "--seed", seed};
    if (!restart.selection.empty() && !restart.selection.starts_with("--"))
    {
        tokens.emplace_back("--selection");
        tokens.push_back(restart.selection);
    }
    std::vector<char*> arguments;
    arguments.reserve(tokens.size() + 1);
    for (auto& token : tokens) arguments.push_back(token.data());
    arguments.push_back(nullptr);
    execv("/proc/self/exe", arguments.data());
    std::cerr << std::system_error(errno, std::generic_category(), "Restart editor").what() << '\n';
    return 1;
}
}  // namespace keke
