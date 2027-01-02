#include <chrono>
#include <fstream>
#include <iostream>
#include <keke_app/application.hpp>
#include <keke_editor/editor.hpp>
#include <keke_scene/scene.hpp>
#include <keke_scene/schema.hpp>
#include <kiki/ui.hpp>
#include <klvk/events/window_events.hpp>
#include <stdexcept>

#include "viewport.hpp"

#ifdef KEKE_HOT_RELOAD
#include "editor_application.hpp"
#include "editor_restart.hpp"
#include "hot_reload.hpp"
#endif

#ifdef KEKE_SWITCHYARD_RELOAD_TEST
#include <keke_module/module.hpp>
namespace keke
{
extern "C" GameModule* Make_keke_switchyard_example();
}
#endif
namespace keke::tests
{
namespace
{
namespace fs = std::filesystem;

void Check(bool condition, std::string_view error)
{
    if (!condition) throw std::runtime_error(std::string(error));
}

struct Fixture
{
    fs::path root = fs::temp_directory_path() /
                    ("keke-editor-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::path file = root / "scene.json";
    Fixture()
    {
        Check(fs::create_directory(root), "Could not create fixture directory");
        Scene scene;
        scene.name = "Workshop";
        Object room;
        room.id = "room";
        room.name = "Room";
        room.position = {2, 1, 0};
        Object lamp;
        lamp.id = "lamp";
        lamp.name = "Lamp";
        lamp.parent = room.id;
        lamp.position = {1, 0, 0};
        scene.objects = {room, lamp};
        SaveScene(file, scene);
        scene.name = "Gallery";
        SaveScene(root / "gallery.json", scene);
        std::ofstream(root / "lamp.ppm") << "P6\n1 1\n255\nRGB";
    }
    ~Fixture()
    {
        std::error_code ec;
        fs::remove_all(root, ec);
    }
};

#ifdef KEKE_HOT_RELOAD
void TestGameplayWatcher()
{
    using namespace std::chrono_literals;
    Fixture fixture;
    const auto source = fixture.root / "game.cpp";
    const auto header = fixture.root / "game.hpp";
    std::ofstream(source) << "original";
    std::ofstream(header) << "original";
    GameplayWatcher watcher(fixture.root);
    const GameplayWatcher::Time start{};
    std::ofstream(fixture.root / "other.json") << "unrelated";
    watcher.Poll(start);
    Check(!watcher.Pending(), "Unrelated file queued a build");
    std::ofstream(source) << "edit";
    watcher.Poll(start);
    Check(watcher.Pending() && !watcher.Due(start + 499ms), "First edit debounce");
    std::ofstream(fixture.root / "temporary") << "replacement";
    fs::rename(fixture.root / "temporary", header);
    watcher.Poll(start + 400ms);
    Check(!watcher.Due(start + 899ms) && watcher.Due(start + 900ms), "Atomic save did not reset debounce");
    watcher.Started();
    watcher.Poll(start + 901ms);
    Check(!watcher.Pending(), "Duplicate build queued");
    std::ofstream(header) << "during build";
    watcher.Poll(start + 950ms);
    Check(watcher.Pending() && watcher.Due(start + 1450ms), "Lost edit during build");
    auto check_change = [&](auto edit, std::string_view message)
    {
        watcher.Started();
        edit();
        watcher.Poll(start);
        Check(watcher.Pending() && watcher.Due(start + 500ms), message);
    };
    const auto nested = fixture.root / "new" / "nested";
    const auto added = nested / "extra.cpp";
    const auto renamed = nested / "renamed.cpp";
    check_change(
        [&]
        {
            fs::create_directories(nested);
            std::ofstream(added) << "new";
        },
        "Missed new subtree");
    check_change([&] { std::ofstream(added) << "changed"; }, "Missed edit inside new directory");
    check_change([&] { fs::rename(added, renamed); }, "Missed source rename");
    check_change([&] { fs::remove(renamed); }, "Missed source deletion");
    check_change([&] { std::ofstream(nested / "new.hpp") << "header"; }, "Missed new header");
    check_change([&] { fs::rename(nested, fixture.root / "moved"); }, "Missed directory rename");
    check_change([&] { fs::remove_all(fixture.root / "moved"); }, "Missed subtree deletion");
}
#endif

struct Driver
{
    Fixture fixture;
    Editor editor;
    explicit Driver(const fs::path& source = {}, SceneContext context = {})
        : editor(source.empty() ? fixture.file : source, std::move(context))
    {
    }
    kiki::Context ui;
    Frame frame;
    V2 size{1280, 720};
    const kiki::DrawList* draws{};

    Action Draw(bool playing = false, bool paused = false)
    {
        ui.BeginFrame(size, 1 / 60.f);
        auto action = editor.Draw(ui, size, playing, paused, {}, &frame);
        editor.Views().FinishInput(ui);
        draws = &ui.EndFrame();
        return action;
    }
    [[nodiscard]] V2 At(std::string_view name) const
    {
        for (auto& item : *draws)
        {
            if (item.text == name) return item.bounds.position + V2{3, 3};
        }
        throw std::runtime_error("Missing control " + std::string(name));
    }
    Action Click(std::string_view name, bool playing = false, bool paused = false)
    {
        Draw(playing, paused);
        ui.Move(At(name));
        ui.Mouse(kiki::ButtonId::Left, true);
        Draw(playing, paused);
        ui.Mouse(kiki::ButtonId::Left, false);
        return Draw(playing, paused);
    }
    void Drag(V2 start, V2 end, bool cancel = false)
    {
        ui.Move(start);
        ui.Mouse(kiki::ButtonId::Left, true);
        Draw();
        ui.Move((start + end) * .5f);
        Draw();
        ui.Move(end);
        Draw();
        if (cancel) ui.Keyboard(kiki::Key::Escape, true);
        ui.Mouse(kiki::ButtonId::Left, false);
        Draw();
        if (cancel) ui.Keyboard(kiki::Key::Escape, false);
        Draw();
    }
};

struct LampSettings
{
    bool lit = true;
};

void MoveCamera(Driver& d)
{
    d.frame.boxes.push_back({.center = {}, .size = {1, 1, 1}, .color = {1, 1, 1, 1}});
    d.Draw();
    const auto start = d.editor.Canvas().position + d.editor.Canvas().size * .5f;
    auto drag = [&](kiki::ButtonId button)
    {
        d.ui.Move(start);
        d.Draw();
        d.ui.Mouse(button, true);
        d.Draw();
        d.ui.Move(start + V2{8, 0});
        d.Draw();
        const auto first = d.editor.Camera(d.frame);
        d.ui.Move(start + V2{16, 0});
        d.Draw();
        const auto second = d.editor.Camera(d.frame);
        d.ui.Move(start + V2{24, 0});
        d.ui.Mouse(button, false);
        d.Draw();
        const auto released = d.editor.Camera(d.frame);
        Check((*released.eye - *second.eye).Length() > .001f, "Camera dropped release motion");
        d.ui.Mouse(button, true);
        d.ui.Move(start + V2{32, 0});
        d.ui.Mouse(button, false);
        d.Draw();
        Check((*released.eye - *d.editor.Camera(d.frame).eye).Length() > .001f, "Camera lost single-frame gesture");
        const auto before = d.editor.Camera(d.frame);
        d.ui.Mouse(button, true);
        d.Draw();
        d.ui.Move(start + V2{48, 0});
        d.ui.Mouse(button, false);
        d.ui.Move({1, 1});
        d.ui.Mouse(button, true);
        d.Draw();
        Check((*before.eye - *d.editor.Camera(d.frame).eye).Length() > .001f, "Outside press lost camera release");
        d.ui.Mouse(button, false);
        d.Draw();
        Check((*first.eye - *second.eye).Length() > .001f, "Camera did not accumulate motion");
        Check(d.frame.eye == Frame{}.eye && d.frame.target == V3{}, "Camera modified game frame");
    };
    drag(kiki::ButtonId::Right);
    drag(kiki::ButtonId::Middle);
}

void TestCamera()
{
    Driver d;
    MoveCamera(d);
    const auto moved = d.editor.Camera(d.frame);
    d.ui.Move(d.editor.Canvas().position + d.editor.Canvas().size * .5f);
    d.ui.Mouse(kiki::ButtonId::Middle, true);
    d.Draw();
    d.size += V2{300, 150};
    d.ui.Move(d.ui.MousePosition() + V2{80, 20});
    d.Draw();
    Check(d.editor.Camera(d.frame).eye == moved.eye, "Resize jumped the camera");
    d.ui.Mouse(kiki::ButtonId::Middle, false);
    d.Draw();
    Check(d.Click("Play") == Action::Play, "Play from moved scene");
    d.Draw(true);
    d.Click("Reset layout", true);
    Check(d.Click("Stop", true) == Action::Stop, "Stop from Game");
    d.Draw();
    Check(d.editor.Camera(d.frame).eye == moved.eye, "Play lost Scene camera");
    d.ui.Move(d.editor.Canvas().position + d.editor.Canvas().size * .5f);
    d.ui.Keyboard(kiki::Key::Home, true);
    d.Draw();
    Check(d.editor.Camera(d.frame).eye == d.frame.eye, "Failed to restore game camera");
}

#ifdef KEKE_HOT_RELOAD
class MovingModule final : public GameModule
{
public:
    struct Actor final : Game
    {
        int x{};
        int speed{};
        bool fail{};
        void Tick(const Input& input) override
        {
            if (fail) throw std::runtime_error("rejected movement");
            if (input.Down(Key::D)) x += speed;
            if (input.Pressed(Key::Space)) x += 10;
        }
        void Draw(Frame& frame) const override { frame.labels.push_back({.position = {}, .text = std::to_string(x)}); }
        [[nodiscard]] Status Inspect() const override
        {
            return {.outcome = Outcome::Running, .score = x, .message = {}};
        }
        [[nodiscard]] std::optional<V3> PositionOf(std::string_view) const override
        {
            return V3{static_cast<float>(x), 0, 0};
        }
    };
    explicit MovingModule(int speed) : speed_(speed) {}
    [[nodiscard]] TypeId GetTypeId() const noexcept override
    {
        return TypeId::Create("F1C7D23B-CC12-4FBA-A9AA-3923A9EBD120");
    }
    std::unique_ptr<Game> CreateGame(const Scene&, SessionContext&) override
    {
        auto actor = std::make_unique<Actor>();
        actor->speed = speed_;
        actor->fail = speed_ == 0;
        return actor;
    }

private:
    int speed_;
};

void TestReplay()
{
    using namespace std::chrono_literals;
    struct Host final : EditorApplication
    {
        using Application::asset_root_;
        using Application::DroppedTicks;
        using Application::frame_;
        using Application::game_;
        using Application::tick_;
        using EditorApplication::AdvanceReplay;
        using EditorApplication::BeginPlay;
        using EditorApplication::EditorApplication;
        using EditorApplication::EndPlay;
        using EditorApplication::Freeze;
        using EditorApplication::history_;
        using EditorApplication::PublishReplay;
        using EditorApplication::replay_;
        using EditorApplication::run_id_;
        using EditorApplication::UpdatePlay;
    };
    for (const auto speed : {2, 0, -1})
    {
        Driver d;
        d.Click("Add Viewport");
        d.Click("Play");
        auto& views = d.editor.Views();
        auto& ui = d.ui;
        Engine engine({.gameplay = [] { return std::make_unique<MovingModule>(1); }});
        auto source = engine.Host();
        Host host(source);
        host.asset_root_ = d.fixture.root;
        auto draft = d.editor.Draft();
        draft.objects.front().visual = Visual{.asset = "lamp.ppm"};
        host.BeginPlay(draft, source.factory(draft, 7, GameMode::Play));
        const auto original = host.run_id_;
        const auto update = [&](auto elapsed)
        {
            ui.BeginFrame(d.size, .01f);
            auto action = d.editor.Draw(ui, d.size, true, false, {}, &d.frame);
            host.UpdatePlay(views, ui, elapsed, false, action);
            views.FinishInput(ui);
            ui.EndFrame();
        };
        const auto canvas = views.InputView()->canvas;
        ui.Move(canvas.position + canvas.size * .5f);
        ui.Keyboard(kiki::Key::D, true);
        update(1s);
        ui.Keyboard(kiki::Key::Space, true);
        ui.Keyboard(kiki::Key::Space, false);
        update(10ms);
        Check(host.tick_ == 5 && host.DroppedTicks() == 55, "Pre-freeze clock");
        host.Freeze(engine, std::make_shared<int>(0), [&] { return std::make_unique<MovingModule>(speed); });
        ui.Keyboard(kiki::Key::D, false);
        ui.Keyboard(kiki::Key::W, true);
        ui.Move(canvas.position + canvas.size * .6f);
        update(3s);
        if (speed == 0)
        {
            try
            {
                (void)host.AdvanceReplay(1);
                Check(false, "Failed tick accepted");
            }
            catch (const std::runtime_error& e)
            {
                Check(std::string_view(e.what()) == "rejected movement", "Unexpected error");
            }
            host.replay_.reset();
        }
        else
        {
            Check(!host.AdvanceReplay(2), "Premature replay");
            update(2s);
            Check(host.tick_ == 5 && host.game_->Inspect().score == 5, "Published partial replay");
            if (speed < 0)
            {
                host.replay_.reset();
            }
            else
            {
                Check(host.AdvanceReplay(3), "Replay stalled");
                host.PublishReplay();
                Check(
                    host.frame_.labels.front().text == "10" && host.frame_.sprites.at(0).center == V2{1440, 360},
                    "Private HUD or authored sprite");
            }
        }
        update(1s);
        update(6ms);
        Check(host.tick_ == 5 && host.DroppedTicks() == 55, "Frozen time or lost remainder");
        update(1ms);
        const auto& input = host.history_.Run()->samples.at(5);
        Check(
            host.tick_ == 6 && input.Pressed(Key::Space) && input.Released(Key::Space) && input.Released(Key::D) &&
                !input.Down(Key::W) && input.delta == V2{},
            "Lost pending input or stale movement");
        Check(host.game_->Inspect().score == (speed == 2 ? 20 : 15), "Wrong first live tick");
        update(17ms);
        Check(host.tick_ == 7 && !host.history_.Run()->samples.back().Pressed(Key::Space), "Repeated pending tap");
        try
        {
            host.Freeze(
                engine,
                std::make_shared<int>(0),
                []() -> std::unique_ptr<GameModule> { throw std::runtime_error("rejected construction"); });
            Check(false, "Failed factory accepted");
        }
        catch (const std::runtime_error& e)
        {
            Check(std::string_view(e.what()) == "rejected construction", "Unexpected factory error");
        }
        ui.Move(canvas.position + canvas.size * .7f);
        update(2s);
        update(17ms);
        Check(host.tick_ == 8 && host.history_.Run()->samples.back().delta == V2{}, "Motion across rejected freeze");
        ui.Keyboard(kiki::Key::D, true);
        update(17ms);
        Check(host.history_.Run()->samples.back().Down(Key::D), "Movement before replay");
        host.Freeze(engine, std::make_shared<int>(0), [] { return std::make_unique<MovingModule>(3); });
        for (auto ch : std::u32string_view(U":cancel-replay")) ui.Character(ch);
        d.editor.reload_state = Editor::ReloadState::Replaying;
        ui.Keyboard(kiki::Key::Enter, true);
        ui.Keyboard(kiki::Key::Enter, false);
        update(1s);
        Check(views.commands.action == Action::CancelReplay, "Missing replay cancel command");
        host.replay_.reset();
        d.editor.reload_state = Editor::ReloadState::Idle;
        update(1s);
        update(17ms);
        Check(!host.history_.Run()->samples.back().Down(Key::D), "Replay command retained held movement");
        host.Freeze(engine, std::make_shared<int>(0), [] { return std::make_unique<MovingModule>(3); });
        ui.Move(views.items.front().canvas.position + views.items.front().canvas.size * .5f);
        ui.Mouse(kiki::ButtonId::Left, true);
        update(2s);
        Check(!views.InputView(), "Frozen Scene focus");
        host.EndPlay();
        host.BeginPlay(draft, source.factory(draft, 7, GameMode::Play));
        Check(!host.replay_ && original != host.run_id_ && host.history_.Run()->samples.empty(), "Stop reused old run");
    }
    Driver d;
    Check(!d.editor.replay, "Replay must be opt-in");
    d.Click("Restart");
    d.Click("Use Replay");
    Check(d.editor.replay, "Replay not selected");
    d.editor.replay_reason = "Input history is full";
    d.editor.offer_restart = true;
    d.Draw(true);
    Check(
        d.Click("Reload and Restart", true) == Action::RestartOnce && d.editor.replay,
        "One-shot restart changed policy");
    d.editor.reload_state = Editor::ReloadState::Replaying;
    d.ui.Keyboard(kiki::Key::F6, true);
    Check(d.Draw(true) == Action::None, "Paused during catch-up");
    Check(d.Click("Cancel", true) == Action::CancelReplay, "Missing replay cancellation");
}

void TestHistory(bool several)
{
    using namespace std::chrono_literals;
    struct Trace final : Game
    {
        std::vector<Input> calls;
        float x{};
        bool active{};
        void Tick(const Input& input) override
        {
            Check(active, "Tick before activation");
            if (input.Pressed(Key::R)) throw std::runtime_error("tick rejected");
            calls.push_back(input);
            if (input.Down(Key::D)) ++x;
            if (input.Pressed(Key::Space)) x += 10;
        }
        [[nodiscard]] Status Inspect() const override
        {
            return {.outcome = x >= 20 ? Outcome::Won : Outcome::Running, .score = static_cast<int>(x), .message = {}};
        }
        [[nodiscard]] std::optional<V3> PositionOf(std::string_view) const override { return V3{x, 0, 0}; }
        void Draw(Frame&) const override {}
    };
    struct Host final : EditorApplication
    {
        Host() : EditorApplication(GameHost{}) { seed_ = 5; }
        using Application::asset_root_;
        using Application::DroppedTicks;
        using Application::host_;
        using Application::ReleaseInput;
        using Application::ResetInput;
        using Application::tick_;
        using EditorApplication::BeginPlay;
        using EditorApplication::EndPlay;
        using EditorApplication::history_;
        using EditorApplication::LiveStep;
        using EditorApplication::UpdatePlay;
    } host;
    Driver d;
    if (several)
    {
        d.Click("Add Viewport");
        d.Click("Add Viewport");
    }
    auto draft = d.editor.Draft();
    draft.objects.front().position.x() = 4;
    host.asset_root_ = d.fixture.root;
    auto make = [](const Scene& scene, std::uint64_t seed)
    {
        auto trace = std::make_unique<Trace>();
        trace->x = scene.objects.front().position.x() + static_cast<float>(seed);
        return trace;
    };
    bool reject = false;
    host.host_.activate = [&](Game& game)
    {
        if (reject) throw std::runtime_error("restart rejected");
        static_cast<Trace&>(game).active = true;
    };
    auto game = make(draft, 5);
    auto& live = *game;
    host.BeginPlay(draft, std::move(game));
    auto& history = host.history_;
    const auto& run = *history.Run();
    draft.objects.front().position.x() = 99;
    Check(run.samples.empty() && run.seed == 5 && run.root == d.fixture.root, "Wrong play start");
    auto& ui = d.ui;
    auto& views = d.editor.Views();
    auto update = [&](std::chrono::nanoseconds elapsed, bool paused = false)
    {
        ui.BeginFrame(d.size, 1.f / 120);
        const auto action = d.editor.Draw(ui, d.size, true, paused, {}, &d.frame);
        host.UpdatePlay(views, ui, elapsed, paused, action);
        views.FinishInput(ui);
        ui.EndFrame();
    };
    Check(d.Click("Play") == Action::Play && views.InputView(), "Missing initial game view");
    const auto canvas = views.InputView()->canvas;
    ui.Move(canvas.position + canvas.size * .4f);
    ui.Keyboard(kiki::Key::Space, true);
    ui.Keyboard(kiki::Key::Space, false);
    ui.Keyboard(kiki::Key::D, true);
    update(5ms);
    Check(run.samples.empty(), "Recorded pending input");
    ui.Move(canvas.position + canvas.size * .5f);
    update(46ms);
    Check(
        run.samples.size() == 3 && run.samples[0].Pressed(Key::Space) && run.samples[0].Released(Key::Space) &&
            std::abs(run.samples[0].delta.x() - 128) < .01f && std::abs(run.samples[0].delta.y() - 72) < .01f &&
            !run.samples[1].Pressed(Key::Space) && run.samples[1].delta == V2{},
        "Fixed input edges");
    if (several)
    {
        const auto& scene = views.items.front().canvas;
        ui.Move(scene.position + scene.size * .5f);
        ui.Mouse(kiki::ButtonId::Left, true);
    }
    else
    {
        ui.Keyboard(kiki::Key::D, false);
    }
    update(1s);
    if (several)
    {
        Check(!views.InputView(), "Scene did not take focus");
        ui.Mouse(kiki::ButtonId::Left, false);
    }
    Check(
        host.DroppedTicks() == 55 && run.samples.size() == 8 && run.samples[3].Released(Key::D),
        "Dropped time or focus");
    host.ResetInput();
    update(1s, true);
    update(1s, true);
    ui.Keyboard(kiki::Key::F7, true);
    update(1s, true);
    auto same = [](const Input& a, const Input& b)
    {
        return a.held == b.held && a.pressed == b.pressed && a.released == b.released && a.cursor == b.cursor &&
               a.delta == b.delta;
    };
    Check(
        run.samples.size() == 9 && host.tick_ == 9 && std::ranges::equal(run.samples, live.calls, same) &&
            same(run.samples.back(), {}),
        "Trace disagrees with game");
    auto replay = make(run.scene, run.seed);
    host.host_.activate(*replay);
    for (const auto& sample : run.samples)
    {
        replay->Tick(sample);
        if (replay->calls.size() == 1) Check(replay->Inspect().score == 20, "Incorrect first score");
    }
    Check(
        replay->Inspect().outcome == Outcome::Won && replay->Inspect().score == 22 &&
            replay->PositionOf("") == live.PositionOf(""),
        "Replayed result");
    reject = true;
    try
    {
        host.BeginPlay(draft, make(draft, 5));
    }
    catch (const std::runtime_error&)
    {
    }
    Check(history.Run() == &run && host.tick_ == 9, "Rejected restart changed recording");
    Input bad;
    bad.Set(Key::R, true);
    try
    {
        host.LiveStep(bad);
    }
    catch (const std::runtime_error&)
    {
    }
    Check(run.samples.size() == 9 && host.tick_ == 9, "Failed tick recorded");
    reject = false;
    host.BeginPlay(draft, make(draft, 5));
    Check(
        history.Run()->samples.empty() && host.tick_ == 0 &&
            history.Run()->scene.objects.front().position == draft.objects.front().position,
        "Restart retained history");
    if (!several)
    {
        ui.Keyboard(kiki::Key::D, true);
        update(20ms);
        Check(history.Run()->samples.back().Down(Key::D), "Expected movement");
        ui.Mouse(kiki::ButtonId::Left, true);
        update(5ms);
        ui.Mouse(kiki::ButtonId::Left, false);
        ui.Character(':');
        update(20ms);
        ui.Keyboard(kiki::Key::Escape, true);
        update(20ms);
        ui.Keyboard(kiki::Key::Escape, false);
        update(9ms);
        const auto& resumed = history.Run()->samples.back();
        Check(host.tick_ == 2 && resumed.Pressed(Key::Mouse), "Command lost pending click or fractional time");
        Check(resumed.Released(Key::D) && !resumed.Down(Key::D), "Held movement leaked out of command mode");
        ui.Keyboard(kiki::Key::D, false);
        ui.Keyboard(kiki::Key::D, true);
        update(20ms);
        Check(history.Run()->samples.back().Down(Key::D), "Fresh movement lost on dismissal");
        bool invoked{};
        d.editor.RegisterCommand(
            {.id = "test",
             .name = "Test",
             .shortcut = {.key = kiki::Key::W},
             .execute = [&](const CommandContext&) { invoked = true; }});
        ui.Keyboard(kiki::Key::W, true);
        const auto before = host.tick_;
        update(17ms);
        const auto& sample = history.Run()->samples.back();
        Check(
            invoked && host.tick_ == before + 1 && sample.Released(Key::D) && !sample.Pressed(Key::W),
            "Shortcut interrupted the clock or leaked input");
    }
    host.EndPlay();
    Check(!history.Run(), "Stop retained history");
    history = PlayHistory(2);
    host.BeginPlay(draft, make(draft, 5));
    host.LiveStep({});
    host.LiveStep({});
    Check(history.Run()->samples.size() == 2, "Early overflow");
    host.LiveStep({});
    host.LiveStep({});
    Check(!history.Run() && !history.Unavailable().empty() && host.tick_ == 4, "Overflow stopped game");
    history = PlayHistory(2, std::pmr::null_memory_resource());
    host.BeginPlay(draft, make(draft, 5));
    host.LiveStep({});
    Check(!history.Run() && !history.Unavailable().empty() && host.tick_ == 1, "Allocation failure stopped game");
}
#endif

void TestCommands()
{
    using K = kiki::Key;
    Driver d;
    auto& ui = d.ui;
    auto type = [&](std::string_view value)
    {
        for (auto ch : value) ui.Character(static_cast<char32_t>(ch));
    };
    auto tap = [&](K key)
    {
        ui.Keyboard(key, true);
        ui.Keyboard(key, false);
    };
    d.Draw();
    tap(K::Semicolon);
    d.Draw();
    Check(!ui.HasModal(), "Physical punctuation opened commands");
    tap(K::Period);
    type(":play");
    tap(K::Enter);
    Check(d.Draw() == Action::Play && !ui.HasModal(), "Typed command lost same-frame text");
    Check(d.Click("Step", true, true) == Action::Step, "Step button");
    tap(K::F7);
    Check(d.Draw(true, true) == Action::Step, "Step shortcut");
    type(":st");
    tap(K::Tab);
    d.Draw(true, true);
    Check(ui.HasModal(), "Completion dismissed the menu");
    tap(K::Enter);
    Check(d.Draw(true, true) == Action::Step && !ui.HasModal(), "Completion failed");
    type(":st");
    tap(K::DownArrow);
    tap(K::Enter);
    Check(d.Draw(true, true) == Action::Stop, "Arrow selection");
    type(":step");
    tap(K::Enter);
    Check(d.Draw(true) == Action::None && ui.HasModal(), "Unpaused Step");
    (void)d.At("Pause first");
    tap(K::Escape);
    d.Draw(true);
    Check(!ui.HasModal() && !ui.WantsKeyboard(), "Escape retained command focus");
    d.editor.external_player = true;
    type(":play");
    tap(K::Enter);
    Check(d.Draw() == Action::None && ui.HasModal(), "External player bypass");
    tap(K::Escape);
    d.Draw();
    d.editor.external_player = false;
    d.Click(": Commands");
    type("reload-code");
    tap(K::Enter);
#ifdef KEKE_HOT_RELOAD
    Check(d.Draw() == Action::ReloadCode, "Missing reload command");
    d.editor.reload_state = Editor::ReloadState::Replaying;
    type(":step");
    tap(K::Enter);
    Check(d.Draw(true, true) == Action::None && ui.HasModal(), "Replay accepted Step");
    d.editor.reload_state = Editor::ReloadState::Idle;
#else
    Check(d.Draw() == Action::None && ui.HasModal(), "Reload without LLVM");
    (void)d.At("No matching command");
#endif
    tap(K::Escape);
    d.Draw();
    d.Click("+ Root");
    Check(d.editor.IsDirty(), "Expected an undoable edit");
    d.Click(": Commands");
    d.Draw();  // Allow the popup to resize after the previous query.
    d.Click("Previous");
    d.Click(":undo  Undo  Ctrl+Z");
    Check(!d.editor.IsDirty() && !ui.HasModal(), "Mouse command paging");
    d.Click("+ Root");
    for (auto command : {":close", ":reload"})
    {
        type(command);
        tap(K::Enter);
        Check(d.Draw() == Action::None && ui.HasModal(), "Enter dismissed the unsaved changes prompt");
        d.Draw();
        (void)d.At("Discard");
        d.Click("Cancel");
        Check(d.editor.IsDirty() && !ui.HasModal(), "Lost the dirty draft");
    }
    bool plain = false;
    d.editor.RegisterCommand(
        {.id = "test.plain",
         .name = "Plain S",
         .shortcut = {.key = K::S},
         .execute = [&plain](const CommandContext&) { plain = true; }});
    ui.Keyboard(K::LeftCtrl, true);
    tap(K::S);
    ui.Keyboard(K::LeftCtrl, false);
    d.Draw();
    Check(!plain && !d.editor.IsDirty(), "Quick Ctrl+S dispatched plain S");
    tap(K::S);
    d.Draw();
    Check(plain, "Missing plain shortcut");
    d.Click("+ Root");
    type(":st");
    d.Draw();
    tap(K::Backspace);
    type("ave");
    tap(K::Enter);
    d.Draw();
    Check(!d.editor.IsDirty() && !ui.HasModal(), "Out-of-order command edit");
    Driver keyboard;
    keyboard.Draw();
    keyboard.ui.Keyboard(K::Tab, true);
    keyboard.Draw();
    keyboard.ui.Keyboard(K::Tab, false);
    const auto previous = keyboard.ui.FocusedId();
    keyboard.ui.Character(':');
    keyboard.Draw();
    keyboard.ui.Keyboard(K::Escape, true);
    keyboard.Draw();
    keyboard.Draw();
    Check(previous && previous == keyboard.ui.FocusedId(), "Lost control focus after Escape");
    keyboard.ui.Keyboard(K::Escape, false);
    bool invoked = false;
    keyboard.editor.RegisterCommand(
        {.id = "sample", .name = "Sample", .execute = [&](const CommandContext&) { invoked = true; }});
    for (auto ch : std::u32string_view(U":sample")) keyboard.ui.Character(ch);
    keyboard.ui.Keyboard(K::Enter, true);
    keyboard.Draw();
    keyboard.ui.Keyboard(K::Enter, false);
    keyboard.Draw();
    Check(invoked && previous == keyboard.ui.FocusedId(), "Lost control focus after command");
    keyboard.Draw(true, true);
    keyboard.ui.Keyboard(K::Tab, true);
    keyboard.Draw(true, true);
    keyboard.ui.Keyboard(K::Tab, false);
    auto paused_focus = keyboard.ui.FocusedId();
    for (auto ch : std::u32string_view(U":step")) keyboard.ui.Character(ch);
    keyboard.ui.Keyboard(K::Enter, true);
    Check(keyboard.Draw(true, true) == Action::Step, "Step lost on submission");
    keyboard.ui.Keyboard(K::Enter, false);
    keyboard.Draw(true, true);
    Check(paused_focus && paused_focus == keyboard.ui.FocusedId(), "Step dropped toolbar focus");
    for (auto key : {K::Enter, K::Space})
    {
        Driver cancel;
        cancel.Draw();
        cancel.ui.Keyboard(K::Tab, true);
        cancel.Draw();
        cancel.ui.Keyboard(K::Tab, false);
        cancel.ui.Character(':');
        cancel.Draw();
        cancel.ui.Keyboard(key, true);
        cancel.ui.Keyboard(K::Escape, true);
        cancel.Draw();
        Check(!cancel.ui.HasModal(), "Cancellation activated the command menu");
    }
    Driver traversal;
    traversal.Draw();
    traversal.ui.Keyboard(K::Tab, true);
    traversal.ui.Keyboard(K::Tab, false);
    for (auto ch : std::u32string_view(U":close")) traversal.ui.Character(ch);
    traversal.ui.Keyboard(K::Enter, true);
    Check(traversal.Draw() == Action::None, "Tab traversal dispatched a command");
    d.Click("+ Root");
    type(":sa");
    tap(K::Tab);
    tap(K::Enter);
    d.Draw();
    Check(!d.editor.IsDirty() && !ui.HasModal() && !ui.FocusedId(), "Completion restored the Tab destination");
    Driver mouse;
    mouse.Draw();
    for (auto ch : std::u32string_view(U":st")) mouse.ui.Character(ch);
    mouse.Draw();
    mouse.Click(":stop  Stop  F8");
    mouse.ui.Move({0, 0});
    mouse.Draw();
    Check(mouse.ui.HasModal(), "Unavailable row closed the command prompt");
    (void)mouse.At("Nothing running");
    Driver text;
    text.Click("Search");
    Check(text.ui.WantsText(), "Search focus");
    text.ui.Character(':');
    text.Draw();
    Check(!text.ui.HasModal() && text.ui.WantsText(), "Search colon opened commands");
    for (auto ch : std::u32string_view(U":close")) text.ui.Character(ch);
    text.ui.Keyboard(K::Tab, true);
    text.ui.Keyboard(K::Tab, false);
    text.ui.Keyboard(K::Enter, true);
    Check(text.Draw() == Action::None && !text.ui.HasModal(), "Tab handed a text field's input to commands");
    std::weak_ptr<int> owner;
    {
        Driver plugin;
        auto alive = std::make_shared<int>(0);
        owner = alive;
        EditorCommand command{
            .id = "sample.view",
            .name = "Inspect view",
            .scope = CommandScope::View,
            .execute = [alive](const CommandContext& c) { *alive += static_cast<int>(c.view); }};
        plugin.editor.RegisterCommand(command);
        bool rejected = false;
        try
        {
            plugin.editor.RegisterCommand(command);
        }
        catch (const std::invalid_argument&)
        {
            rejected = true;
        }
        Check(rejected, "Duplicate command");
        plugin.Draw();
        auto run = [&]
        {
            for (auto ch : std::string_view(":sample.view")) plugin.ui.Character(static_cast<char32_t>(ch));
            plugin.Draw();
        };
        auto enter = [&]
        {
            plugin.ui.Keyboard(K::Enter, true);
            plugin.ui.Keyboard(K::Enter, false);
            plugin.Draw();
        };
        run();
        enter();
        Check(*alive == 1, "Wrong target");
        plugin.Click("Add Viewport");
        plugin.Draw();
        run();
        plugin.editor.Views().items.back().close = true;
        enter();
        Check(*alive == 1 && !plugin.ui.HasModal(), "Command redirected after close");
    }
    Check(owner.expired(), "Command outlived the editor");
}

void TestPointer()
{
    struct Host final : Application
    {
        Host() : Application(GameHost{}) {}
        using Application::ReleaseInput;
        using Application::ResetInput;
        using Application::SampleInput;
    } host;
    auto& ui = host.GetUi();
    kiki::Rect canvas{.position = {0, 40}, .size = {1280, 720}};
    auto sample = [&]
    {
        ui.BeginFrame({1280, 800}, 1.f / 120);
        const auto input = host.SampleInput(canvas, nullptr, &ui);
        ui.EndFrame();
        return input;
    };
    ui.Move({20, 100});
    ui.Keyboard(kiki::Key::W, true);
    Check(sample().Down(Key::W), "Missing initial key press");
    host.ReleaseInput();
    Check(!sample().Down(Key::W) && sample().Released(Key::W), "Transfer inherited a held key");
    ui.Keyboard(kiki::Key::W, false);
    sample();
    ui.Keyboard(kiki::Key::W, true);
    Check(sample().Pressed(Key::W), "Fresh key press ignored after transfer");
    ui.Keyboard(kiki::Key::W, false);
    sample();
    ui.Move({40, 100});
    ui.Mouse(kiki::ButtonId::Left, true);
    Check(sample().delta == V2{}, "Hover leaked into drag");
    ui.Move({50, 20});
    auto drag = sample();
    Check(
        drag.Pressed(Key::Mouse) && drag.Down(Key::Mouse) && drag.cursor == V2{40, 60} && drag.delta == V2{10, -80},
        "Lost pending click or captured motion");
    canvas.position.x() += 8;
    Check(sample().delta == drag.delta, "Mapping change erased or extended a pending drag");
    ui.Mouse(kiki::ButtonId::Left, false);
    sample();
    ui.Move({90, 100});
    host.GetEventManager().Emit(klvk::events::OnFocusLost{});
    host.ReleaseInput();
    auto released = sample();
    Check(
        released.Pressed(Key::Mouse) && released.Released(Key::Mouse) && released.delta == V2{},
        "Transfer dropped click or kept drag delta");
    ui.Move({50, 20});
    ui.Mouse(kiki::ButtonId::Left, true);
    const auto bar = sample();
    Check(!bar.Down(Key::Mouse) && bar.delta == V2{}, "Bar changed previous capture");
    host.ResetInput();
    ui.Mouse(kiki::ButtonId::Left, false);
    ui.Move({40, 100});
    ui.Mouse(kiki::ButtonId::Left, true);
    sample();
    ui.Move({60, 100});
    ui.Mouse(kiki::ButtonId::Left, false);
    ui.Move({120, 100});
    ui.Mouse(kiki::ButtonId::Left, true);
    Check(sample().delta == V2{20, 0}, "New drag lost previous release");
    ui.Move({130, 100});
    ui.Mouse(kiki::ButtonId::Left, false);
    ui.Move({60, 20});
    ui.Mouse(kiki::ButtonId::Left, true);
    const auto overlap = sample();
    Check(!overlap.Down(Key::Mouse) && overlap.delta == V2{30, 0}, "Bar redirected a pending release");
    host.ResetInput();
    kiki::Context second;
    second.Keyboard(kiki::Key::W, true);
    second.BeginFrame({1280, 800}, 1.f / 120);
    const auto& held = host.SampleInput(canvas, nullptr, &second);
    host.GetEventManager().Emit(klvk::events::OnFocusLost{});
    Check(held.Down(Key::W), "Late focus loss cancelled the new window's input");
    second.EndFrame();
}

void TestViews()
{
    Driver d;
    auto& views = d.editor.Views();
    d.Click("Add Viewport");
    d.Click("Add Viewport");
    d.Draw();
    Driver startup(d.fixture.file);
    startup.ui.Keyboard(kiki::Key::F5, true);
    Check(startup.Draw() == Action::Play, "First frame Play");
    auto& initial = startup.editor.Views();
    Check(
        !initial.items.front().GameView() && initial.InputView() && initial.InputView()->game,
        "Play ignored a restored Game view");
    auto* second = views.Find("Viewport 2");
    auto* third = views.Find("Viewport 3");
    Check(views.items.size() == 3 && second && third && second->Visible() && third->Visible(), "Missing side views");
    Check(d.Click("Play") == Action::Play && views.InputView() == third, "Play did not focus the last Game");
    const auto bar = second->image.bounds.position + V2{10, 10};
    Check(!second->canvas.Contains(bar), "Expected a letterbox bar");
    d.ui.Move(bar);
    for (auto button : {kiki::ButtonId::Right, kiki::ButtonId::Middle})
    {
        d.ui.Mouse(button, true);
        d.Draw(true);
        Check(views.InputView() == third, "Bar transferred gameplay focus");
        d.ui.Mouse(button, false);
        d.Draw(true);
    }
    auto point = [&](const Viewport& view)
    {
        return view.canvas.position + view.canvas.size * .5f;
    };
    d.ui.Move(point(*second));
    d.ui.Mouse(kiki::ButtonId::Left, true);
    d.Draw(true);
    Check(views.InputView() == second, "Click did not transfer focus");
    d.ui.Move(point(*third));
    d.Draw(true);
    Check(views.InputView() == second, "Drag crossed views");
    d.ui.Mouse(kiki::ButtonId::Left, false);
    d.Draw(true);
    d.ui.Move(point(views.items.front()));
    d.ui.Mouse(kiki::ButtonId::Left, true);
    d.Draw(true);
    Check(!views.InputView(), "Scene still sent game input");
    d.ui.Mouse(kiki::ButtonId::Left, false);
    d.Draw(true);
    views.dock.Select(d.ui, "Hierarchy");
    views.dock.Select(d.ui, "Inspector");
    d.Draw(true);
    Check(!second->Visible() && !third->Visible() && !views.InputView(), "Hidden Game received input");
    Driver restored(d.fixture.file);
    restored.Draw();
    auto& again = restored.editor.Views();
    Check(again.items.size() == 3 && again.Find("Viewport 2")->game, "Missing saved views");
    restored.Click("Play");
    Check(again.items.front().temporary && again.InputView() == &again.items.front(), "Missing temporary Game");
    restored.Click("X", true);
    restored.Draw(true);
    Check(!again.Find("Viewport") && again.items.size() == 2 && !again.InputView(), "Closing temporary view");
    restored.Click("Reset layout", true);
    Check(again.items.size() == 1 && again.items.front().temporary, "Reset during Play");
    restored.Click("Add Viewport", true);
    restored.ui.Keyboard(kiki::Key::Space, true);
    restored.Draw(true);
    Check(again.items.size() == 2 && !restored.ui.WantsKeyboard(), "Space reactivated Add Viewport");
    restored.ui.Keyboard(kiki::Key::Space, false);
    restored.Click("Reset layout", true);
    restored.Click("Stop", true);
    Check(!again.items.front().GameView(), "Reset saved temporary mode");
    again.dock.Redock(restored.ui, "Viewport", kiki::Dock::Right);
    restored.Click("Add Viewport");
    restored.Draw();
    Check(again.items.front().Visible() && again.items.back().Visible(), "New view covered the only visible view");
    restored.Drag(restored.At("Viewport"), {470, 190});
    Check(
        again.dock.Location("Viewport") == kiki::Dock::Floating && again.Save().contains("\"Viewport\" Right"),
        "Floating lost the previous dock");
}

void TestViewport()
{
    Driver d;
    d.Draw();
    const auto docked = d.editor.Canvas();
    Driver legacy;
    auto local = legacy.fixture.root / ".keke/local";
    fs::create_directories(local);
    std::ofstream(local / "editor.layout") << R"(layout1 0.2 0.24 0.24
"Viewport" Float 0 40 80 295 320
)";
    legacy.Draw();
    Check(
        legacy.editor.Canvas().position == docked.position && legacy.editor.Canvas().size == docked.size,
        "Legacy layout left the viewport floating");
    d.Drag(d.At("Viewport"), {470, 190});
    auto floating = d.editor.Canvas();
    Check(floating.size.x() < docked.size.x() && floating.position.y() > 190, "Viewport did not float");
    const auto center = floating.position + floating.size * V2{11.f / 16, 3.5f / 9};
    d.Click("Game");
    d.Drag(center, center + V2{24, 0});
    Check(!d.editor.IsDirty(), "Game view edited draft");
    d.Click("Scene");
    d.Drag(center, center + V2{24, 0});
    Check(d.editor.IsDirty(), "Floating scene did not pick");
    d.Click("Undo");
    d.ui.Move(center);
    d.ui.Mouse(kiki::ButtonId::Left, true);
    d.ui.Move(center + V2{15, 0});
    d.ui.Mouse(kiki::ButtonId::Left, false);
    d.Draw();
    Check(d.editor.IsDirty(), "Lost drag completed in one frame");
    d.Click("Undo");
    d.ui.Move(center);
    d.ui.Mouse(kiki::ButtonId::Left, true);
    d.ui.Mouse(kiki::ButtonId::Left, false);
    d.ui.Move(center + V2{30, 0});
    d.Draw();
    Check(!d.editor.IsDirty(), "Motion after release moved a scene object");
    d.ui.Move(center);
    d.ui.Mouse(kiki::ButtonId::Left, true);
    d.Draw();
    d.ui.Mouse(kiki::ButtonId::Left, false);
    d.ui.Move({1, 1});
    d.ui.Mouse(kiki::ButtonId::Left, true);
    d.Draw();
    d.ui.Mouse(kiki::ButtonId::Left, false);
    d.Draw();
    Check(!d.editor.IsDirty(), "Next press redirected an object drag");
    d.Click("720p");
    d.Click("Fit");
    d.Click("Reset layout");
    d.Draw();
    Check(d.editor.Canvas().size == docked.size && d.editor.Canvas().position == docked.position, "Reset viewport");
    const auto lamp = docked.position + docked.size * V2{11.f / 16, 3.5f / 9};
    d.ui.Move(lamp);
    d.ui.Mouse(kiki::ButtonId::Left, true);
    d.Draw();
    d.ui.Move(lamp + V2{50, 0});
    d.Draw();
    const auto moved = d.editor.Draft().objects.back().position;
    Check(moved.x() > 1, "Lamp drag did not start");
    d.size = {1600, 960};
    d.Draw();
    d.ui.Mouse(kiki::ButtonId::Left, false);
    d.Draw();
    Check(d.editor.Draft().objects.back().position == moved, "Resize changed an active Scene drag");
    d.Click("Undo");
    Check(!d.editor.IsDirty(), "Resize split a drag into two edits");
    Check(d.editor.Canvas().size.x() > docked.size.x(), "Fit did not resize");
}

void Test()
{
    TestCamera();
    TestPointer();
    TestCommands();
    TestViews();
    TestViewport();
#ifdef KEKE_HOT_RELOAD
    Restart restart{.scene = "/tmp/other scene", .manifest = "/tmp/game.keke.json", .selection = "--yard", .seed = 42};
    Check(
        restart.Arguments("sample_editor") ==
            std::vector<std::string>{
                "sample_editor",
                "--project",
                "/tmp/other scene",
                "--seed",
                "42",
                "--manifest",
                "/tmp/game.keke.json",
                "--restore-selection",
                "id:--yard"},
        "Restart lost project options");
    restart.selection.clear();
    Check(restart.Arguments("sample_editor").back() == "id:", "Restart lost root selection");
#endif
    SceneRegistration registration;
    registration.Register(ComponentSchema<LampSettings>("LampSettings").Field<&LampSettings::lit>("lit", "Lit"));
    auto context = registration.Finish();
    Driver d({}, context);
    auto& editor = d.editor;
    auto revision = Revision(editor.Draft());
    auto version = editor.Version();
    d.Draw();
    Check(!editor.IsDirty() && editor.Version() == version, "Idle updates changed scene");
    Check(std::abs(editor.Canvas().size.x() / editor.Canvas().size.y() - 16.f / 9) < .0001f, "Sprite viewport aspect");
    d.Drag(d.At("lamp.ppm"), editor.Canvas().position + editor.Canvas().size * .5f);
    auto& placed = editor.Draft().objects.back();
    Check(
        placed.visual && placed.visual->asset == "lamp.ppm" && placed.position.SquaredLength() < .0001f,
        "Drop texture at viewport centre");
    Frame preview;
    editor.AppendDraftVisuals(preview);
    Check(
        preview.sprites.size() == 1 && (preview.sprites.front().center - V2{640, 360}).Length() < 1.f,
        "Dropped sprite preview");
    d.Click("Undo");
    Check(editor.Draft().objects.size() == 2 && !editor.IsDirty(), "Undo texture drop");
    Frame restored;
    editor.AppendDraftVisuals(restored);
    Check(restored.sprites.empty(), "Undo retained a stale sprite");
    d.Click("+ Sprite");
    Check(editor.Draft().objects.front().visual.has_value(), "Add sprite");
    d.Click("Undo");
    Check(!editor.Draft().objects.front().visual, "Undo visual");
    d.Click("Local rotation and scale");
    d.Draw();
    const auto start = d.At("Rotate Y (rad)");
    d.ui.Move(start);
    d.ui.Mouse(kiki::ButtonId::Left, true);
    d.Draw();
    d.ui.Move(start + V2{170, 0});
    d.Draw();
    const auto turned = editor.Draft().objects.front().LocalFrame().x;
    d.Draw();
    Check(
        turned.x() < 0 && (editor.Draft().objects.front().LocalFrame().x - turned).Length() < 1.e-5f,
        "Pitch jumped while dragging");
    d.ui.Keyboard(kiki::Key::Escape, true);
    d.Draw();
    d.ui.Mouse(kiki::ButtonId::Left, false);
    d.ui.Keyboard(kiki::Key::Escape, false);
    d.Draw();
    Check(!editor.IsDirty() && Revision(editor.Draft()) == revision, "Cancel rotation");
    d.Click("Local rotation and scale");
    d.Click("Add component");
    d.Click("LampSettings");
    Check(editor.Draft().objects.front().components.contains("LampSettings"), "Attach registered component");
    d.Click("Lit");
    Check(
        !ComponentFields(editor.Draft().objects.front()).at("LampSettings").at("lit").get<bool>(),
        "Typed field edit");
    d.Click("Undo");
    d.Click("Undo");
    Check(!editor.IsDirty(), "Undo component edits");
    d.Draw();
    auto speed = d.At("Speed");
    d.Drag(speed, speed + V2{40, 0});
    Check(
        editor.IsDirty() && editor.Draft().objects.front().speed > 2.99f && editor.Version() > version,
        "Missing draft edit");
    Check(Revision(LoadScene(d.fixture.file, context)) == revision, "Inspector modified disk");
#ifdef KEKE_HOT_RELOAD
    TestReplay();
    TestHistory(false);
    TestHistory(true);
    TestGameplayWatcher();
    editor.reload_state = Editor::ReloadState::Pending;
    d.Draw();
    (void)d.At("Reload pending");
    editor.reload_state = Editor::ReloadState::Building;
    d.Draw(true);
    (void)d.At("Building C++...");
    editor.reload_state = Editor::ReloadState::Idle;
    Check(d.Click("Reload C++") == Action::ReloadCode, "Reload code in Preview");
    Check(d.Click("Reload C++", true) == Action::ReloadCode, "Reload code in Play");
    Check(d.Click("Reload C++", true, true) == Action::ReloadCode, "Reload code while paused");
    Check(editor.IsDirty() && Revision(LoadScene(d.fixture.file, context)) == revision, "Code reload saved the draft");
#endif
    Check(d.Click("Play") == Action::Play, "Play");
    Check(d.Click("Pause", true) == Action::Pause, "Pause");
    Check(d.Click("Step", true, true) == Action::Step, "Step");
    Check(d.Click("Resume", true, true) == Action::Pause, "Resume");
    Check(d.Click("Stop", true) == Action::Stop, "Stop");
    Check(d.Click("Run player") == Action::RunPlayer, "Run player");
    d.Click("Undo");
    Check(!editor.IsDirty() && revision == Revision(editor.Draft()), "Drag must form one undo step across Play");
    d.Click("Redo");
    d.Click("Save");
    Check(!editor.IsDirty() && LoadScene(d.fixture.file, context).objects.front().speed > 2.99f, "Save draft");
    d.Drag(d.At("Lamp"), d.At("Workshop"));
    Check(
        editor.Draft().objects.at(1).parent.empty() && editor.Draft().objects.at(1).position.x() > 2.99f,
        "Keep world on reparent");
    d.Click("Undo");
    Check(!editor.IsDirty() && editor.Draft().objects.at(1).parent == "room", "Undo parent");
    V2 lamp = editor.Canvas().position + editor.Canvas().size * V2{11.f / 16, 3.5f / 9};
    d.Drag(lamp, lamp + V2{50, 0}, true);
    Check(!editor.IsDirty(), "Escape must cancel viewport drag");
    d.Drag(lamp, lamp + V2{50, 0});
    Check(editor.IsDirty() && editor.Draft().objects.at(1).position.x() > 1.1f, "Viewport picking and drag");
    d.Click("Undo");
    d.Click("+ Root");
    Check(editor.Draft().objects.size() == 3, "Add root");
    d.Click("Close");
    Check(d.ui.HasModal(), "Unsaved close prompt");
    d.Click("Cancel");
    Check(!d.ui.HasModal() && editor.IsDirty(), "Cancelling close lost edits");
    auto changed = LoadScene(d.fixture.file, context);
    changed.name = "External";
    SaveScene(d.fixture.file, changed);
    d.Click("Save");
    Check(
        editor.IsDirty() && LoadScene(d.fixture.file, context).name == "External",
        "Stale draft overwrote external change");
    d.Click("Reload");
    Check(d.ui.HasModal(), "Reload prompt");
    d.ui.Keyboard(kiki::Key::Escape, true);
    d.Draw();
    d.ui.Keyboard(kiki::Key::Escape, false);
    d.Draw();
    d.Click("gallery.json");
    d.ui.Keyboard(kiki::Key::F5, true);
    d.ui.Mouse(kiki::ButtonId::Left, true);
    Check(d.Draw() == Action::None && d.ui.HasModal(), "Play started behind a scene change prompt");
    d.ui.Keyboard(kiki::Key::F5, false);
    d.ui.Mouse(kiki::ButtonId::Left, false);
    d.Draw();
    d.Click("Cancel");
    d.Click("Open scene");
    Check(d.ui.HasModal(), "Switching scene must prompt for unsaved changes");
    d.Click("Discard");
    Check(!editor.IsDirty() && editor.Draft().name == "Gallery", "Open alternate scene");
    auto width = editor.Canvas().size.x();
    d.Drag(d.At("Inspector"), d.At("Hierarchy"));
    Check(editor.Canvas().size.x() > width, "Dock layout did not collapse empty region");
}

void TestImportedVisual()
{
    Driver d;
    d.size = {1800, 1000};
    auto& editor = d.editor;
    auto preview = [&]
    {
        Frame frame;
        editor.AppendDraftVisuals(frame);
        Check(frame.sprites.size() == 1, "Expected one imported sprite");
        return frame.sprites.front().texture;
    };
    d.Click("lamp.ppm");
    d.Click("Import");
    d.Click("Assign to selected");
    const auto& visual = editor.Draft().objects.front().visual;
    Check(visual && visual->asset_id && visual->asset.empty(), "Import assignment must use the asset ID");
    auto id = *visual->asset_id;
    Check(preview() == "lamp.ppm" && editor.Save(), "Save imported sprite");
    auto saved = Revision(LoadScene(d.fixture.file));

    d.Click("Move");
    auto rename = [&](std::u32string_view name)
    {
        d.Click("Destination");
        d.ui.Keyboard(kiki::Key::LeftCtrl, true);
        d.ui.Keyboard(kiki::Key::A, true);
        d.Draw();
        d.ui.Keyboard(kiki::Key::A, false);
        d.ui.Keyboard(kiki::Key::LeftCtrl, false);
        for (auto ch : name) d.ui.Character(ch);
        d.Draw();
        d.Click("Confirm move");
    };
    rename(U".hidden/light.ppm");
    Check(d.ui.HasModal() && !fs::exists(d.fixture.root / ".hidden"), "Hidden move escaped the browser");
    rename(U"light.ppm");
    const auto source = d.fixture.root / "light.ppm";
    Check(
        !d.ui.HasModal() && fs::exists(source) && fs::exists(d.fixture.root / "light.ppm.meta.json"),
        "Move imported source and metadata");
    Check(
        preview() == "light.ppm" && !editor.IsDirty() && Revision(LoadScene(d.fixture.file)) == saved,
        "Move must update preview without a scene edit");
    d.Click("Reload");
    Check(
        editor.Draft().objects.front().visual->asset_id == id && preview() == "light.ppm",
        "Resolve moved ID after reload");

    const auto version = editor.AssetVersion();
    std::ofstream(source) << "broken image";
    Check(d.Click("Play") == Action::None, "Play accepted stale content before refresh");
    d.Click("Import");
    d.Draw();
    (void)d.At("Stale preview");
    Check(editor.AssetVersion() == version && preview() == "light.ppm", "Failed reimport evicted the valid preview");
    Check(d.Click("Run player") == Action::None, "Run player accepted stale content");
    d.ui.Keyboard(kiki::Key::F5, true);
    Check(d.Draw() == Action::None, "F5 accepted stale content");
    d.ui.Keyboard(kiki::Key::F5, false);
    d.Draw();
    std::ofstream(source) << "P6\n1 1\n255\nXYZ";
    d.Click("Import");
    Check(editor.AssetVersion() > version && d.Click("Play") == Action::Play, "Reimport did not restore play");
    Check(editor.Draft().objects.front().visual->asset_id == id, "Reimport changed ID");

    std::ofstream(d.fixture.root / "path.ppm") << "P6\n1 1\n255\nABC";
    d.Click("Refresh");
    d.Click("path.ppm");
    d.Click("Assign to selected");
    const auto& path = editor.Draft().objects.front().visual;
    Check(
        path && !path->asset_id && path->asset == "path.ppm" && preview() == "path.ppm",
        "Path assignment retained an ID");
    d.Click("Undo");
    Check(preview() == "light.ppm", "Undo lost the imported asset");

    Driver other(d.fixture.file);
    other.size = d.size;
    other.editor.Select("lamp");
    other.Click("light.ppm");
    const auto before_import = editor.AssetVersion();
    std::ofstream(source) << "P6\n1 1\n255\nUVW";
    other.Click("Import");
    Check(d.Click("Play") == Action::Play && editor.AssetVersion() > before_import, "Play reused an old generation");
    const auto before_move = editor.AssetVersion();
    Check(d.Click("Play") == Action::Play && editor.AssetVersion() == before_move, "Play evicted an unchanged preview");

    fs::rename(source, d.fixture.root / "shifted.ppm");
    fs::rename(d.fixture.root / "light.ppm.meta.json", d.fixture.root / "shifted.ppm.meta.json");
    other.Click("Move");
    Check(!other.ui.HasModal(), "Move dialog accepted a stale selection");
    Check(
        d.Click("Run player") == Action::RunPlayer && editor.AssetVersion() > before_move && preview() == "shifted.ppm",
        "Run ignored an external move");
}

void TestNestedAssetScope()
{
    Fixture fixture;
    auto scene = LoadScene(fixture.file);
    scene.objects.front().visual.emplace().asset_id = AssetId{"00000000-0000-4000-8000-000000000001"};
    const auto directory = fixture.root / "sub";
    fs::create_directory(directory);
    SaveScene(directory / "scene.json", scene);
    std::ofstream(directory / "inside.ppm") << "P6\n1 1\n255\nXYZ";
    Driver d(fixture.file);
    d.size = {1800, 1000};
    const auto previous = d.editor.AssetVersion();
    MoveCamera(d);
    d.Click("sub/scene.json");
    d.Click("Open scene");
    Check(
        d.editor.ScenePath() == directory / "scene.json" && d.editor.AssetVersion() > previous,
        "Stale scene kept settings from the previous directory");
    d.Draw();
    Check(d.editor.Camera(d.frame).eye == d.frame.eye, "Scene retained preview camera");
    (void)d.At("Stale preview");

    Driver nested(directory / ".." / "." / "sub" / "scene.json");
    nested.size = d.size;
    nested.Draw();
    (void)nested.At("gallery.json");
    d.Click("sub/inside.ppm");
    d.Click("Import");
    d.Click("Assign to selected");
    struct PreviewHost final : Application
    {
        PreviewHost() : Application(GameHost{}) {}
        using Application::Extract;
        using Application::frame_;
    } host;
    struct EmptyGame final : Game
    {
        void Tick(const Input&) override {}
        void Draw(Frame&) const override {}
        [[nodiscard]] Status Inspect() const override { return {}; }
    } game;
    auto& preview = host.frame_;
    preview = std::move(d.frame);
    preview.eye = {10, 10, 10};
    preview.target = {1, 2, 3};
    preview.scene_root = fixture.root;
    preview.sprites.emplace_back();
    preview.labels.emplace_back();
    host.Extract(game);
    Check(
        preview.eye == Frame{}.eye && preview.target == V3{} && preview.scene_root.empty() && preview.boxes.empty() &&
            preview.sprites.empty() && preview.labels.empty(),
        "Stale preview on scene change");
    d.editor.AppendDraftVisuals(preview);
    Check(
        preview.scene_root == directory && preview.sprites.size() == 1 &&
            preview.sprites.front().texture == "inside.ppm",
        "Nested assets must resolve relative to the current scene");
    Check(d.editor.Draft().objects.front().visual->asset_id.has_value(), "Nested assignment lost the import ID");
}

void TestRepairMissingVisual()
{
    Fixture fixture;
    auto scene = LoadScene(fixture.file);
    const AssetId missing{"00000000-0000-4000-8000-000000000001"};
    scene.objects.front().visual.emplace().asset_id = missing;
    SaveScene(fixture.file, scene);
    const auto metadata = fixture.root / "lamp.ppm.meta.json";
    std::ofstream(metadata) << "bad metadata";
    Driver d(fixture.file);
    d.size = {1800, 1000};
    d.Draw();
    (void)d.At("Stale preview");
    Check(d.Click("Play") == Action::None, "Play accepted an unresolved catalogue");
    fs::remove(metadata);
    d.Click("lamp.ppm");
    d.Click("Import");
    Check(d.Click("Run player") == Action::None, "Import silently replaced a missing ID");
    d.Click("Assign to selected");
    const auto& visual = d.editor.Draft().objects.front().visual;
    Check(visual && visual->asset_id && *visual->asset_id != missing && visual->asset.empty(), "Repair missing ID");
    Frame frame;
    d.editor.AppendDraftVisuals(frame);
    Check(frame.sprites.size() == 1 && frame.sprites[0].texture == "lamp.ppm", "Missing repaired preview");
    Check(d.Click("Play") == Action::Play, "Repair did not restore play");
}

void TestConflictReview()
{
    Fixture source;
    constexpr auto conflict = R"({
        "name":"Workshop","objects":[],
        "prefabs":{"lamp":{"objects":[{"id":"lens","name":"Inherited","speed":7}]}},
        "instances":[{"id":"left","prefab":"lamp","overrides":{"lens":{
            "name":{"base":"Base","value":"Local"},"speed":{"base":2,"value":5}
        }}}]
    })";
    std::ofstream(source.file) << conflict;
    Driver d(source.file);
    auto& editor = d.editor;
    auto& scene = editor.Draft();
    Check(
        editor.HasPrefabConflicts() && !editor.IsDirty() && !editor.Save(),
        "Opening a conflict must not write its candidate");
    Check(d.Click("Play") == Action::None && d.Click("Run player") == Action::None, "Played unresolved conflicts");
    d.ui.Keyboard(kiki::Key::F5, true);
    Check(d.Draw() == Action::None, "F5 bypassed conflict review");
    d.ui.Keyboard(kiki::Key::F5, false);
    d.Click("+ Root");
    Check(scene.objects.size() == 1, "Edited unresolved conflict preview");
    d.Click("Keep local");
    Check(editor.IsDirty() && !editor.Save(), "Saved a partial resolution");
    d.Click("Reload");
    Check(d.ui.HasModal(), "Reload lost partial choices");
    d.Click("Cancel");
    d.Click("Keep local");
    d.Click("Back");
    d.Click("Use inherited");
    d.Click("Resolve conflicts");
    Check(
        editor.IsDirty() && scene.objects.front().name == "Local" && std::abs(scene.objects.front().speed - 7) < .001f,
        "Resolution lost independent choices");
    d.Click("Undo");
    Check(!editor.Save() && d.Click("Play") == Action::None, "Undo lost conflict guard");
    d.Click("Redo");
    Check(
        !editor.HasPrefabConflicts() && d.Click("Play") == Action::Play && editor.Save(),
        "Resolved draft unavailable");
    const auto saved = LoadScene(source.file);
    Check(
        saved.objects.front().name == "Local" && std::abs(saved.objects.front().speed - 7) < .001f,
        "Saved choices were lost");
    std::ofstream(source.file) << conflict;
    d.Click("Reload");
    d.Click("Use inherited");
    d.Click("Keep local");
    std::ofstream(source.file, std::ios::app) << " ";
    d.Click("Resolve conflicts");
    Check(!editor.Save() && d.Click("Play") == Action::None, "Resolution ignored external edit");
    d.Click("Reload");
    d.Click("Discard");
    d.Click("Use inherited");
    d.Click("Keep local");
    d.Click("Resolve conflicts");
    SaveScene(source.file, saved);
    Check(
        !editor.Save() && editor.IsDirty() && std::abs(scene.objects.front().speed - 5) < .001f,
        "Saving stale review overwrote file or dropped draft");
}

void TestPrefabStructure()
{
    Driver d;
    d.size = {1600, 1400};
    std::ofstream(d.fixture.file) << R"({
        "name":"Workshop","objects":[],
        "prefabs":{"lamp":{"objects":[{"id":"mount","name":"Mount"},{"id":"lens","name":"Lens","parent":"mount"},
            {"id":"bracket","name":"Bracket","parent":"mount"}]}},
        "instances":[{"id":"left","prefab":"lamp"}]
    })";
    d.Click("Reload");
    d.editor.Select("left/lens");
    d.Draw();
    d.Drag(d.At("Lens"), d.At("Bracket"));
    const auto& scene = d.editor.Draft();
    const std::vector<std::string> parent{"parent"};
    Check(OverrideFields(scene, "left/lens") == parent, "Reparent lost structural edit");
    d.Click("Local overrides");
    d.Click("Apply");
    d.Click("Apply all");
    Check(OverrideFields(scene, "left/lens") == parent, "Promoted parent override");
    d.Click("Revert");
    Check(OverrideFields(scene, "left/lens").empty(), "Revert parent");
    d.Click("Delete");
    d.Click("Delete subtree");
    Check(
        scene.objects.size() == 2 && RemovedPrefabObjects(scene, "left/mount") == std::vector<std::string>{"left/lens"},
        "Missing removed prefab child");
    d.Click("Undo");
    Check(scene.objects.size() == 3, "Undo prefab deletion");
    d.Click("Redo");
    Check(d.editor.Save(), "Save prefab deletion");
    d.Click("Reload");
    d.editor.Select("left/bracket");
    d.Click("Restore");
    Check(
        scene.objects.size() == 3 && RemovedPrefabObjects(scene, "left/mount").empty(),
        "Restore from another member");
    d.Click("Undo");
    Check(scene.objects.size() == 2 && !d.editor.IsDirty(), "Undo restored prefab child");

    // The inherited preview would attach the lens to a hidden bracket.
    std::ofstream(d.fixture.file) << R"({
        "name":"Workshop","objects":[],
        "prefabs":{"lamp":{"objects":[{"id":"mount","name":"Mount"},{"id":"lens","name":"Lens","parent":"bracket"},
            {"id":"bracket","name":"Bracket","parent":"mount"}]}},
        "instances":[{"id":"left","prefab":"lamp","removed":["bracket"],
          "overrides":{"lens":{"parent":{"base":"old","value":"mount"}}}}]
    })";
    d.Click("Reload");
    Check(d.editor.HasPrefabConflicts() && scene.objects.empty(), "Invalid preview exposed to editor");
    d.Click("Use inherited");
    Check(d.editor.HasPrefabConflicts() && !d.editor.Save(), "Accepted missing parent");
    d.Click("Keep local");
    d.Click("Resolve conflicts");
    Check(d.editor.Save() && LoadScene(d.fixture.file).objects.at(1).parent == "left/mount", "Repair missing parent");
}

void TestPrefabInspector()
{
    Driver d;
    d.size = {1600, 1400};
    std::ofstream(d.fixture.file) << R"({
        "name":"Workshop","objects":[],
        "prefabs":{"lamp":{"objects":[{"id":"lens","name":"Lens","properties":{"power":2}}]}},
        "instances":[{"id":"left","prefab":"lamp","overrides":{"lens":{
            "properties":{"base":{"power":2},"value":{"power":4}},"speed":{"base":2,"value":5}
        }}},{"id":"right","prefab":"lamp"}]
    })";
    d.Click("Reload");
    d.editor.Select("left/lens");
    d.Click("Local overrides");
    auto& scene = d.editor.Draft();
    d.Click("Name");
    auto press = [&](kiki::Key key)
    {
        d.ui.Keyboard(key, true);
        d.Draw();
        d.ui.Keyboard(key, false);
        d.Draw();
    };
    d.ui.Keyboard(kiki::Key::LeftCtrl, true);
    press(kiki::Key::A);
    d.ui.Keyboard(kiki::Key::LeftCtrl, false);
    press(kiki::Key::Backspace);
    press(kiki::Key::Enter);
    Check(scene.objects.at(0).name == "Lens" && !d.editor.IsDirty(), "Invalid name escaped rollback");
    (void)d.At("Each scene object needs an id and name");
    d.Click("Apply");
    Check(std::abs(scene.objects.at(1).properties.at("power") - 4) < .001f, "Apply one property to sibling");
    Check(OverrideFields(scene, "left/lens") == std::vector<std::string>{"speed"}, "Keep other fields local");
    d.Click("Undo");
    Check(!d.editor.IsDirty(), "Undo field promotion");
    d.Click("Revert");
    Check(std::abs(scene.objects.at(0).properties.at("power") - 2) < .001f, "Revert one property");
    d.Click("Undo");
    Check(!d.editor.IsDirty() && OverrideFields(scene, "left/lens").size() == 2, "Undo field revert");
}
#ifdef KEKE_SWITCHYARD_RELOAD_TEST
void TestReplacement(const fs::path& path)
{
    std::weak_ptr<GameplayCode> last;
    {
        constexpr auto target = "keke_switchyard_example";
        Engine engine({.gameplay = [] { return std::unique_ptr<GameModule>(Make_keke_switchyard_example()); }});
        const auto scene = LoadScene(path);
        auto host = engine.Host();
        std::unique_ptr<Game> game;
        auto start = [&](GameMode mode)
        {
            auto prepared = host.factory(scene, 7, mode);
            host.activate(*prepared);
            game = std::move(prepared);
        };
        start(GameMode::Preview);
        start(GameMode::Play);
        const auto original = game->Inspect().message;
        for (int i = 0; i < 3; ++i)
        {
            auto next = std::make_shared<GameplayCode>(target, target);
            Frame frame;
            auto make = [&]
            {
                return std::unique_ptr<GameModule>(next->module());
            };
            if (i == 0)
            {
                bool rejected = false;
                try
                {
                    (void)engine.PrepareReplacement(next, make, frame, {}, 7, GameMode::Play);
                }
                catch (const std::runtime_error& error)
                {
                    rejected = std::string_view(error.what()).contains("yard");
                }
                Check(rejected, "Expected rejection of missing yard");
                last = next;
                next.reset();
                Check(last.expired(), "Rejected code still owned");
                game->Tick({});
                Check(game->Inspect().message == original, "Rejected replacement changed the active game");
                continue;
            }
            auto candidate = engine.PrepareReplacement(next, make, frame, scene, 7, GameMode::Play);
            Check(
                candidate->Inspect().message != original,
                "Edit the Switchyard status message after building the test host");
            host.activate(*candidate);
            game = std::move(candidate);
            Check(last.expired(), "Retired code still owned");
            last = next;
            next.reset();
            Check(!last.expired(), "Active code unloaded");
            game->Tick({});
            Check(game->Inspect().message != original, "Old gameplay shadowed replacement");
            start(GameMode::Preview);
            start(GameMode::Play);
            Check(game->Inspect().message != original, "Restart used the original module");
        }
    }
    Check(last.expired(), "Code retained after shutdown");
}
#endif
}  // namespace
}  // namespace keke::tests

int main([[maybe_unused]] int argc, [[maybe_unused]] char** argv)
{
    try
    {
#ifdef KEKE_SWITCHYARD_RELOAD_TEST
        if (argc == 3 && std::string_view(argv[1]) == "--reload")
        {
            keke::tests::TestReplacement(argv[2]);
            return 0;
        }
#endif
        if (argc != 1)
        {
            throw std::invalid_argument("Unexpected arguments. --reload requires a hot reload build with Switchyard");
        }
        keke::tests::Test();
        keke::tests::TestPrefabInspector();
        keke::tests::TestConflictReview();
        keke::tests::TestPrefabStructure();
        keke::tests::TestImportedVisual();
        keke::tests::TestRepairMissingVisual();
        keke::tests::TestNestedAssetScope();
    }
    catch (const std::exception& e)
    {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
