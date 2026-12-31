#include <keke_desktop/application.hpp>
#include <keke_desktop/host.hpp>
#include <keke_editor/editor.hpp>
#include <keke_scene/scene.hpp>
#include <keke_scene/visuals.hpp>
#include <klvk/window.hpp>

#include "player_process.hpp"
namespace keke
{
namespace
{
namespace fs = std::filesystem;
class EditorHost final : public Application
{
public:
    EditorHost(void (*configure)(Editor&), std::string_view slug)
        : configure_(configure),
          player_name_(std::string(slug) + "_player")
    {
    }

private:
    void Open(const fs::path& path) override
    {
        auto source = path;
        if (path.parent_path().parent_path() == GetContentDir())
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
        editor_ = std::make_unique<Editor>(source);
        if (EmbedDiagnostics())
            editor_->RegisterPanel(
                "Diagnostics",
                [this](kiki::Context&, const Scene&, std::string_view) { DrawDiagnostics(); });
        if (configure_) configure_(*editor_);
        GetWindow().SetTitle(("Keke  /  " + editor_->draft.name).c_str());
    }
    bool WantsToClose() const override
    {
        if (close_) return true;
        if (!Application::WantsToClose()) return false;
        if (!editor_ || GetRunExitFrame()) return true;
        if (close_prompted_) return false;
        if (!editor_->IsDirty()) return true;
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
        const bool changed = preview_version_ != editor_->Version();
        if (!changed && (!preview_ || !editor_->CameraChanged())) return;
        try
        {
            if (changed)
            {
                preview_version_ = editor_->Version();
                preview_.reset();
                Validate(editor_->draft);
                preview_ = CreateGame(editor_->draft, seed_, GameMode::Preview);
            }
            Extract(*preview_);
            AppendVisuals(frame_, editor_->draft, editor_->ScenePath().parent_path());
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
        if (request_close_)
        {
            request_close_ = false;
            if (!close_prompted_) close_ = editor.RequestClose(GetUi());
            close_prompted_ = true;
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
        Status status{Outcome::Running, 0, error_};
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
        auto action =
            editor.Draw(GetUi(), size, bool(game_), paused_, status, game_ ? &frame_ : (preview_ ? &frame_ : nullptr));
        try
        {
            if (asset_version_ != editor.AssetVersion())
            {
                asset_version_ = editor.AssetVersion();
                InvalidateScene();
                preview_version_.reset();
            }
            switch (action)
            {
            case Action::Close:
                close_ = true;
                return;
            case Action::RunPlayer:
                child_.Launch(GetExecutableDir() / player_name_, editor.draft, seed_, editor.ScenePath().parent_path());
                error_ = "Player launched";
                break;
            case Action::Play:
                preview_.reset();
                asset_root_ = editor.ScenePath().parent_path();
                Start(editor.draft);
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
    void (*configure_)(Editor&);
    std::uint64_t asset_version_{};
    std::string player_name_;
    PlayerProcess child_;
    std::unique_ptr<Editor> editor_;
    std::optional<std::uint64_t> preview_version_;
    std::unique_ptr<Game> preview_;
    std::string error_;
    bool paused_ = false, close_ = false, close_prompted_ = false;
    mutable bool request_close_ = false;
};
}  // namespace
int RunEditor(int argc, char** argv, std::string_view slug, void (*configure)(Editor&))
{
    return EditorHost(configure, slug).Launch(argc, argv, slug);
}
}  // namespace keke
