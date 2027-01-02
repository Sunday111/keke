#include <algorithm>
#include <cmath>
#include <iostream>
#include <keke_app/application.hpp>
#include <keke_app/host.hpp>
#include <keke_scene/scene.hpp>
#include <keke_scene/visuals.hpp>
#include <keke_scene_assets/resolver.hpp>
#include <klvk/events/event_listener.hpp>
#include <klvk/events/window_events.hpp>
#include <klvk/platform/os/os.hpp>
#include <klvk/rhi/backends.hpp>
#include <klvk/run_config.hpp>
#include <klvk/window.hpp>
#include <nlohmann/json.hpp>
namespace keke
{
Application::Application(GameHost host) : host_(std::move(host))
{
    focus_ = GetEventManager().AddEventListener(
        klvk::events::EventListener<klvk::events::OnFocusLost>::PtrFromFunctions(
            [this](const auto&)
            {
                if (input_source_ == InputSource::SecondaryViewport) return;
                if (input_source_ == InputSource::MainViewport) return ReleaseInput();
                ticks_.LoseFocus();
                last_cursor_.reset();
            }));
}
int Application::Launch(int argc, char** argv, std::string_view slug)
{
    bool report_project_error = false;
    try
    {
        auto args = klvk::ParseRunArguments(
            argc,
            argv,
            [](clip::Command& c)
            {
                c.Option("--project", "FILE", "Path to an authored scene")
                    .Option("--manifest", "FILE", "Use the default scene from a game project")
                    .Option("--scene", "FILE", "Alternate scene")
                    .Option("--snapshot", "FILE", "Play a saved snapshot")
                    .Option("--asset-root", "DIR", "Scene assets for a detached snapshot")
                    .Option("--selection", "ID", "Select an editor object by literal ID")
                    .Option("--restore-selection", "id:ID", "Restore selection after graphics restart")
                    .Option("--seed", "N", "Simulation seed")
                    .Flag(
                        "--built-apis",
                        "List the graphics APIs compiled into this executable as JSON without opening a device");
            });
        if (args.help.empty())
        {
            report_project_error = args.graphics_json;
            auto& cli = args.application_arguments;
            if (cli.Contains("--built-apis"))
            {
                auto apis = nlohmann::json::array();
                for (auto backend : {klvk::rhi::Backend::Vulkan, klvk::rhi::Backend::OpenGL})
                {
                    if (IsBackendBuilt(backend)) apis.push_back(Name(backend));
                }
                std::cout << apis.dump() << '\n';
                return 0;
            }
            bool supplied = false;
            for (auto name : {"--scene", "--project", "--snapshot"})
            {
                if (auto path = cli.Get(name))
                {
                    if (supplied) throw std::invalid_argument("Supply one scene path");
                    supplied = true;
                    scene_ = std::filesystem::absolute(*path);
                }
            }
            if (auto root = cli.Get("--asset-root"))
            {
                if (!cli.Contains("--snapshot")) throw std::invalid_argument("--asset-root requires --snapshot");
                asset_root_ = std::filesystem::absolute(*root);
            }
            if (auto value = cli.Get("--seed")) seed_ = clip::ParseNumber<std::uint64_t>(*value, "--seed");
            if (auto id = cli.Get("--selection")) initial_selection_ = *id;
            if (auto saved = cli.Get("--restore-selection"))
            {
                if (initial_selection_ || !saved->starts_with("id:"))
                {
                    throw std::invalid_argument("Expected one restored selection in id:ID format");
                }
                initial_selection_ = saved->substr(3);
            }
            if (auto path = cli.Get("--manifest"))
            {
                manifest_path_ = std::filesystem::absolute(*path);
                const auto project = ReadJsonFile(manifest_path_);
                if (project.at("version") != 2 || project.at("game") != slug)
                {
                    throw std::invalid_argument("Project does not match this game");
                }
                if (!supplied)
                {
                    const std::filesystem::path relative = project.at("scene").get<std::string>();
                    if (relative.empty() || relative.is_absolute())
                    {
                        throw std::invalid_argument("Expected a relative scene path");
                    }
                    scene_ = std::filesystem::canonical(manifest_path_.parent_path() / relative);
                }
            }
            else if (!supplied)
            {
                scene_ = DefaultScene(slug);
            }
            scene_ = ResolveScene(scene_);
            args.rendering_path = (asset_root_.empty() ? scene_.parent_path() : asset_root_) / "rendering.json";
        }
        report_project_error = false;
        RunWithArguments(std::move(args));
        return 0;
    }
    catch (const std::exception& error)
    {
        if (report_project_error)
        {
            std::cout << nlohmann::json{{"version", 1}, {"accepted", false}, {"error", error.what()}}.dump() << '\n';
        }
        std::cerr << error.what() << '\n';
        return 1;
    }
}
std::filesystem::path Application::DefaultScene(std::string_view slug) const
{
    return klvk::os::GetExecutableDir() / "content" / slug / "scene.json";
}
void Application::Initialize()
{
    klvk::Application::Initialize();
    SetClearColor(Renderer::Background);
    SetTargetFramerate(60);
    renderer_ = std::make_unique<Renderer>(*this);
    Open(scene_);
}
void Application::Open(const std::filesystem::path& path)
{
    auto scene = LoadScene(path, host_.context);
    if (asset_root_.empty()) asset_root_ = path.parent_path();
    GetWindow().SetTitle(scene.name.c_str());
    Start(scene, host_.factory);
}
void Application::ReleaseInput()
{
    // A click accepted by a Game image still belongs to this session until the next tick.
    auto& input = ticks_.Pending();
    const bool click = input.Pressed(Key::Mouse);
    ticks_.LoseFocus();
    input.pressed[static_cast<size_t>(Key::Mouse)] = click;
    last_cursor_.reset();
}
void Application::ResetInput()
{
    ticks_.Suspend();
    last_cursor_.reset();
}
void Application::Start(const Scene& scene, const GameFactory& factory)
{
    Validate(scene);
    ResetGame(scene, InstantiateGame(factory, scene, seed_, GameMode::Play));
}
void Application::ResetGame(const Scene& scene, std::unique_ptr<Game> game)
{
    Frame extras;
    VisualOwners owners;
    AppendVisuals(extras, scene, asset_root_, &owners, ResolveVisualAssets(scene, asset_root_));
    if (host_.activate) host_.activate(*game);
    extras_ = std::move(extras);
    owners_ = std::move(owners);
    game_ = std::move(game);
    tick_ = 0;
    need_frame_ = true;
    ticks_ = {};
    last_cursor_.reset();
}
const Input& Application::SampleInput(kiki::Rect canvas, const kiki::ImageRegion* region, const kiki::Context* source)
{
    auto& input = ticks_.Pending();
    const auto& ui = source ? *source : GetUi();
    input_source_ = !source              ? InputSource::Player
                    : source == &GetUi() ? InputSource::MainViewport
                                         : InputSource::SecondaryViewport;
    if (mapping_.position != canvas.position || mapping_.size != canvas.size)
    {
        last_cursor_.reset();
        mapping_ = canvas;
    }
    const auto button = kiki::ButtonId::Left;
    const bool clicked = ui.MouseClicked(button);
    const auto pointer = clicked ? ui.MousePressPosition(button) : ui.MousePosition();
    const auto point = CanvasPoint(canvas, pointer);
    const bool inside = point && !ui.IsActive() &&
                        (region ? (clicked ? ui.ImagePressed(*region) : ui.ImageContains(*region, pointer))
                                : !ui.OverlayCapturesMouse());
    const bool keyboard = canvas.size.Min() > 0 && !ui.WantsKeyboard();
    const auto release = ui.MouseReleasePosition(button);
    auto track = [&](V2 position)
    {
        const auto cursor = (position - canvas.position) * V2{1280, 720} / canvas.size;
        if (last_cursor_) input.delta += cursor - *last_cursor_;
        // A click may span several presentation frames before the first fixed tick.
        if (!input.Pressed(Key::Mouse)) input.cursor = cursor;
        last_cursor_ = cursor;
    };
    if (canvas.size.Min() <= 0)
    {
        input.Set(Key::Mouse, false);
        last_cursor_.reset();
    }
    if (clicked && input.Down(Key::Mouse))
    {
        if (release && ui.MouseDown(button)) track(*release);
        input.Set(Key::Mouse, false);
        last_cursor_.reset();
    }
    if (clicked && inside)
    {
        if (!input.Released(Key::Mouse)) input.delta = {};
        input.Set(Key::Mouse, true);
        input.cursor = *point;
        last_cursor_ = *point;
    }
    if (input.Down(Key::Mouse) && !ui.MouseDown(button))
    {
        if (release) track(*release);
        input.Set(Key::Mouse, false);
        last_cursor_.reset();
    }
    else if (input.Down(Key::Mouse) || (inside && !input.Released(Key::Mouse)))
    {
        track(ui.MousePosition());
    }
    else
    {
        last_cursor_.reset();
    }
    using K = kiki::Key;
    constexpr std::array keys{
        K::W,
        K::A,
        K::S,
        K::D,
        K::UpArrow,
        K::DownArrow,
        K::LeftArrow,
        K::RightArrow,
        K::Space,
        K::E,
        K::R,
        K::Num1,
        K::Num2,
        K::Num3,
        K::Num4,
        K::M,
        K::G,
        K::RightCtrl,
        K::P};
    static_assert(keys.size() == static_cast<size_t>(Key::Mouse));
    auto route = [&](Key key, bool pressed, bool down)
    {
        if (pressed)
        {
            input.Set(key, false);
            input.Set(key, true);
        }
        if (!down) input.Set(key, false);
    };
    for (size_t i = 0; i < keys.size(); ++i)
    {
        route(static_cast<Key>(i), keyboard && ui.KeyPressed(keys[i]), keyboard && ui.KeyDown(keys[i]));
    }
    return input;
}
void Application::Step(const Input& input)
{
    game_->Tick(input);
    ++tick_;
    need_frame_ = true;
}
void Application::Advance()
{
    ticks_.Advance(
        std::chrono::nanoseconds{GetLastFrameDurationNanoseconds()},
        [this](const Input& sample)
        {
            Step(sample);
            if (last_cursor_) ticks_.Pending().cursor = *last_cursor_;
        });
}
void Application::Extract(const Game& game)
{
    frame_.eye = Frame{}.eye;
    frame_.target = {};
    frame_.scene_root.clear();
    frame_.sprites.clear();
    frame_.boxes.clear();
    frame_.labels.clear();
    game.Draw(frame_);
    if (&game == game_.get())
    {
        frame_.scene_root = extras_.scene_root;
        for (size_t i = 0; i < owners_.meshes.size(); ++i)
        {
            if (auto position = game.PositionOf(owners_.meshes[i])) extras_.boxes[i].center = *position;
        }
        for (size_t i = 0; i < owners_.sprites.size(); ++i)
        {
            if (auto position = game.PositionOf(owners_.sprites[i]))
            {
                extras_.sprites[i].center = SpritePosition(*position);
            }
        }
        frame_.boxes.append_range(extras_.boxes);
        frame_.sprites.append_range(extras_.sprites);
    }
}
void Application::Tick()
{
    const auto framebuffer = GetUi().Size();
    const auto canvas = FitCanvas(framebuffer);
    SampleInput(canvas);
    Advance();
    Extract(*game_);
    renderer_->Display(frame_, canvas);
}
int RunPlayer(int argc, char** argv, std::string_view slug, GameHost host)
{
    return Application{std::move(host)}.Launch(argc, argv, slug);
}
}  // namespace keke
