#pragma once
#include <keke_app/application.hpp>
#include <keke_editor/editor.hpp>

#include "play_history.hpp"
#include "viewport.hpp"
#ifdef KEKE_HOT_RELOAD
#include <keke_module/module.hpp>
#endif

namespace keke
{
// Live session transitions are independent of the editor's views and build jobs.
class EditorApplication : public Application
{
protected:
    using Application::Application;

    void BeginPlay(const Scene& scene, std::unique_ptr<Game> game)
    {
        ResetGame(scene, std::move(game));
#ifdef KEKE_HOT_RELOAD
        ++run_id_;
        history_.Begin(scene, asset_root_, seed_);
#endif
    }
    void UpdatePlay(Viewports& views, kiki::Context& ui, std::chrono::nanoseconds elapsed, bool paused, Action action)
    {
#ifdef KEKE_HOT_RELOAD
        if (replay_)
        {
            if (views.TakeTransfer() || views.commands.Captured()) ReleaseInput();
            if (auto* view = views.InputView()) TrackReleases(view->Ui(ui));
            return;
        }
        if (std::exchange(resuming_, false)) elapsed = {};
#endif
        if (views.commands.Captured()) ReleaseInput();
        if (paused && action == Action::Step) LiveStep({});
        if (paused || action != Action::None || views.commands.prompt) return;
        if (ui.HasModal())
        {
            ResetInput();
            return;
        }
        if (views.TakeTransfer()) ReleaseInput();
        if (auto* view = views.InputView(); view && !views.commands.Captured())
            SampleInput(view->canvas, &view->image, &view->Ui(ui));
        Advance(elapsed, [this](const Input& sample) { LiveStep(sample); });
    }

    void LiveStep(const Input& input)
    {
        Step(input);
#ifdef KEKE_HOT_RELOAD
        history_.Record(input);
#endif
    }
    void EndPlay()
    {
#ifdef KEKE_HOT_RELOAD
        replay_.reset();
        resuming_ = false;
        ++run_id_;
#endif
        game_.reset();
        ResetInput();
#ifdef KEKE_HOT_RELOAD
        history_.Stop();
#endif
    }
#ifdef KEKE_HOT_RELOAD
    PlayHistory history_;
    std::uint64_t run_id_{};
    struct Candidate
    {
        std::unique_ptr<Engine::Replay> game;
        Frame extras;
        VisualOwners owners;
    };
    std::optional<Candidate> replay_;
    bool resuming_{};

    void Freeze(Engine& engine, std::shared_ptr<void> code, const GameplayFactory& factory)
    {
        const auto* run = history_.Run();
        if (!run || run->samples.size() != tick_) throw std::logic_error("Incomplete Play history");
        // Exclude time spent constructing a rejected candidate too.
        ResetPointerBaseline();
        resuming_ = true;
        replay_.emplace(engine.BeginReplay(std::move(code), factory, run->scene, run->seed, history_.Inputs()));
    }

    bool AdvanceReplay(std::size_t ticks)
    {
        auto& [game, extras, owners] = *replay_;
        if (!game->Advance(ticks)) return false;
        const auto& run = *history_.Run();
        PrepareVisuals(extras, owners, run.scene, run.root);
        AddVisuals(game->PreparedFrame(), extras, owners, *game);
        return true;
    }

    void PublishReplay()
    {
        auto& [game, extras, owners] = *replay_;
        auto& frame = game->PreparedFrame();
        game_ = game->Commit();
        extras_ = std::move(extras);
        owners_ = std::move(owners);
        frame_ = std::move(frame);
        need_frame_ = false;
        replay_.reset();
    }
#endif
};
}  // namespace keke
