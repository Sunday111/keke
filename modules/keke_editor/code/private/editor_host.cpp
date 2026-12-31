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
    EditorHost(void (*configure)(Editor&), std::string_view slug, Restart& restart)
        : restart_(restart),
          configure_(configure),
          player_name_(std::string(slug) + "_player")
    {
    }

private:
    fs::path ResolveScene(fs::path path) override
    {
        auto source = path;
        if (path.parent_path().parent_path() == klvk::os::GetExecutableDir() / "content")
        {
            const auto slug = path.parent_path().filename();
            const auto relative = fs::path("content") / slug / path.filename();
            for (auto& base :
                 {fs::path("development/examples") / slug,
                  fs::path("modules") / (slug.string() + "_gameplay"),
                  fs::path(".")})
            {
                if (fs::exists(base / relative))
                {
                    source = fs::absolute(base / relative);
                    break;
                }
            }
            if (fs::weakly_canonical(source) == fs::weakly_canonical(path))
                throw std::runtime_error("Provide --project with a source scene outside the build directory.");
        }
        const auto settings = source.parent_path() / "rendering.json";
        if (source == settings || (fs::exists(settings) && fs::equivalent(source, settings)))
            throw std::invalid_argument(
                "Choose a different scene path. rendering.json is reserved for graphics settings.");
        return source;
    }

    void Open(const fs::path& source) override
    {
        editor_ = std::make_unique<Editor>(source);
        editor_->Select(initial_selection_);
        if (EmbedDiagnostics())
            editor_->RegisterPanel(
                "Diagnostics",
                [this](kiki::Context&, const Scene&, std::string_view) { DrawDiagnostics(); });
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
                preview_ = CreateGame(editor_->Draft(), seed_, GameMode::Preview);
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
        Status status{Outcome::Running, 0, error_.empty() ? style_error_ : error_};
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
        editor.dropped_ticks = DroppedTicks();
        auto action =
            editor.Draw(GetUi(), size, bool(game_), paused_, status, game_ ? &frame_ : (preview_ ? &frame_ : nullptr));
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
                restart_ = {editor.ScenePath(), rendering_->Selection(), seed_};
                close_ = true;
                return;
            }
            switch (action)
            {
            case Action::Close:
                if (HasSettingsDrafts())
                    ui.OpenModal(discard);
                else
                    close_ = true;
                break;
            case Action::RunPlayer:
                child_.Launch(
                    GetExecutableDir() / player_name_,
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
                Start(editor.Draft());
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
                        ResetInput();
                    else
                        Advance(editor.origin, editor.extent);
                }
                Extract(*game_);
            }
            else
                Preview();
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
    std::string player_name_;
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
int RunEditor(int argc, char** argv, std::string_view slug, void (*configure)(Editor&))
{
    Restart restart;
    const int result = EditorHost(configure, slug, restart).Launch(argc, argv, slug);
    if (result != 0 || restart.scene.empty()) return result;
    // Tear down both the editor and graphics host before replacing this process.
    // A fresh session must read the saved project settings without CLI overrides.
    const auto seed = std::to_string(restart.seed);
    execl(
        "/proc/self/exe",
        argv[0],
        "--project",
        restart.scene.c_str(),
        "--seed",
        seed.c_str(),
        restart.selection.empty() || restart.selection.starts_with("--") ? static_cast<const char*>(nullptr)
                                                                         : "--selection",
        restart.selection.c_str(),
        static_cast<char*>(nullptr));
    std::cerr << std::system_error(errno, std::generic_category(), "Restart editor").what() << '\n';
    return 1;
}
}  // namespace keke
