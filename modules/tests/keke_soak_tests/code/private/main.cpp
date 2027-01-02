#include <sys/resource.h>

#include <algorithm>
#include <clip/command.hpp>
#include <filesystem>
#include <iostream>
#include <keke_module/module.hpp>
#include <keke_scene/scene.hpp>
#include <stdexcept>

namespace keke
{
extern "C" GameModule* Make_keke_drift_orchard_example();
}

namespace keke::tests
{
namespace
{

void Play(const GameHost& host, const Scene& snapshot)
{
    auto game = host.factory(snapshot, 7, GameMode::Play);
    host.activate(*game);
    auto initial = game->Inspect();
    if (initial.outcome != Outcome::Running || initial.score != 0)
    {
        throw std::runtime_error("New game retained previous state");
    }
    Input input;
    input.held[static_cast<std::size_t>(Key::Right)] = true;
    input.pressed = input.held;
    for (unsigned tick = 0; tick < 60; ++tick)
    {
        game->Tick(input);
        input.pressed.fill(false);
    }
    const auto played = game->Inspect();
    if (played.score == 0 || played.outcome != Outcome::Running)
    {
        throw std::runtime_error("Basket failed to collect a seed");
    }
    Frame frame;
    game->Draw(frame);
    if (frame.sprites.empty()) throw std::runtime_error("Empty game frame");
    input = {};
    input.pressed[static_cast<std::size_t>(Key::R)] = true;
    input.held = input.pressed;
    game->Tick(input);
    auto restarted = game->Inspect();
    if (restarted.score != initial.score || restarted.outcome != initial.outcome ||
        restarted.message != initial.message)
    {
        throw std::runtime_error("Restart did not restore initial state");
    }
}

void Run(const std::filesystem::path& path, std::size_t cycles)
{
    Engine engine({.gameplay = [] { return std::unique_ptr<GameModule>(Make_keke_drift_orchard_example()); }});
    auto host = engine.Host();
    auto draft = LoadScene(path, host.context);
    const auto saved = Revision(draft);
    auto player = std::ranges::find(draft.objects, "player", &Object::id);
    if (player == draft.objects.end()) throw std::runtime_error("Missing Drift Orchard basket");
    player->speed += 1.f;
    const auto edited = Revision(draft);
    if (saved == edited) throw std::runtime_error("Missing pending edit");
    for (std::size_t i = 0; i < cycles; ++i)
    {
        const auto snapshot = Scene(draft);
        Play(host, snapshot);
        if (Revision(snapshot) != edited || Revision(draft) != edited)
        {
            throw std::runtime_error("Play changed authored state");
        }
    }
    if (Revision(LoadScene(path, host.context)) != saved) throw std::runtime_error("Source scene changed on disk");
    std::cout << "Drift Orchard sessions=" << cycles << " ticks_per_session=61";
    rusage usage{};
    if (getrusage(RUSAGE_SELF, &usage) == 0)
    {
        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-union-access): getrusage populates ru_maxrss.
        const auto peak = usage.ru_maxrss;
        std::cout << " peak_rss_kib=" << peak;
    }
    std::cout << '\n';
}
}  // namespace

}  // namespace keke::tests

int main(int argc, char** argv)
{
    try
    {
        clip::Command command("keke_soak_tests");
        command.Option("--cycles", "N", "Number of Play/Stop cycles, default 100")
            .Option("--project", "FILE", "Drift Orchard scene");
        const auto args = command.Parse(argc, argv);
        if (!args.help.empty())
        {
            std::cout << args.help;
            return 0;
        }
        const auto count = clip::ParseNumber<std::size_t>(args.Get("--cycles").value_or("100"), "--cycles", 1, 100000);
        const auto path = args.Get("--project");
        keke::tests::Run(
            path ? std::filesystem::path(*path)
                 : std::filesystem::read_symlink("/proc/self/exe").parent_path() /
                       "content/keke_drift_orchard_example/scene.json",
            count);
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
