#pragma once
#include <keke_app/application.hpp>
#include <keke_editor/editor.hpp>

#include "play_history.hpp"
#include "viewport.hpp"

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
        history_.Begin(scene, asset_root_, seed_);
#endif
    }
    void UpdatePlay(Viewports& views, kiki::Context& ui, std::chrono::nanoseconds elapsed, bool paused, Action action)
    {
        if (paused && action == Action::Step) LiveStep({});
        if (paused || action != Action::None) return;
        if (ui.HasModal())
        {
            ResetInput();
            return;
        }
        if (views.TakeTransfer()) ReleaseInput();
        if (auto* view = views.InputView()) SampleInput(view->canvas, &view->image, &view->Ui(ui));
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
        game_.reset();
        ResetInput();
#ifdef KEKE_HOT_RELOAD
        history_.Stop();
#endif
    }
#ifdef KEKE_HOT_RELOAD
    PlayHistory history_;
#endif
};
}  // namespace keke
