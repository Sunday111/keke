#include <sys/resource.h>

#include <algorithm>
#include <chrono>
#include <clip/command.hpp>
#include <cmath>
#include <iostream>
#include <keke_scene/scene.hpp>
#include <keke_world/world.hpp>
#include <stdexcept>
#include <string_view>

namespace keke::tests
{
namespace
{
using Clock = std::chrono::steady_clock;
using Nanoseconds = std::chrono::nanoseconds;
constexpr std::size_t kWarmup = 5;

Nanoseconds Time(auto&& operation)
{
    const auto start = Clock::now();
    operation();
    return std::chrono::duration_cast<Nanoseconds>(Clock::now() - start);
}

void Sample(std::string_view name, std::size_t count, std::size_t samples, auto&& operation)
{
    std::vector<Nanoseconds> durations;
    durations.reserve(samples);
    for (std::size_t i = 0; i < kWarmup; ++i) operation();
    for (std::size_t i = 0; i < samples; ++i) durations.push_back(Time(operation));
    std::ranges::sort(durations);
    auto percentile = [&](std::size_t rank)
    {
        return durations[(rank * samples + 99) / 100 - 1].count();
    };
    std::cout << "case=" << name << " objects=" << count << " samples=" << samples << " p50_ns=" << percentile(50)
              << " p95_ns=" << percentile(95) << " p99_ns=" << percentile(99);
    if (name == "tick")
    {
        std::cout << " median_ns_per_mover=" << static_cast<double>(percentile(50)) / static_cast<double>(count);
    }
    std::cout << '\n';
}

struct Move final : Component
{
    KEKE_COMPONENT(Move, Component, "F8850BC1-E32C-4B8A-BFBA-7B01CDC2C07D")
    void OnFixedUpdate(const FixedStep& step) override
    {
        Owner().GetComponent<Transform2D>().TranslateLocal({step.Seconds() * 60.f, 0.f});
    }
};

void WorldSuite(std::size_t count, std::size_t samples)
{
    World world;
    auto& first = world.CreateObject("A");
    auto& second = world.CreateObject("B");
    first.AddComponent<Transform2D>();
    second.AddComponent<Transform2D>().SetLocalPosition({8.f, 0.f});
    auto& group = first.CreateChild("Movers");
    group.AddComponent<Transform2D>();
    auto* parent = &group;
    const auto create = Time(
        [&]
        {
            for (std::size_t i = 0; i < count; ++i)
            {
                if (i % 16 == 0) parent = &group;
                parent = &parent->CreateChild("Mover");
                parent->AddComponent<Transform2D>();
                parent->AddComponent<Move>();
            }
        });
    const auto last = parent->Handle();
    world.Start();
    Sample("tick", count, samples, [&] { world.Tick(); });
    auto position = [&]
    {
        return parent->GetComponent<Transform2D>().WorldPosition().x();
    };
    const auto chain_size = (count - 1) % 16 + 1;
    const auto displacement = static_cast<float>((kWarmup + samples) * chain_size);
    if (!(std::abs(position() - displacement) < 0.0001f)) throw std::runtime_error("Unexpected movement");
    Sample(
        "disable_enable",
        count,
        samples,
        [&]
        {
            group.SetEnabled(false);
            group.SetEnabled(true);
        });
    if (!parent->IsActive()) throw std::runtime_error("Inactive descendant");
    Sample(
        "keep_world",
        count,
        samples,
        [&]
        {
            group.Reparent(group.Parent() == &first ? &second : &first, ReparentPolicy::KeepWorld);
            if (!(std::abs(position() - displacement) < 0.0001f))
            {
                throw std::runtime_error("Reparent changed world position");
            }
        });
    const auto destroy = Time([&] { group.Destroy(); });
    if (world.Find(last)) throw std::runtime_error("Handle survived subtree destruction");
    std::cout << "case=lifetime objects=" << count << " create_ns=" << create.count()
              << " destroy_ns=" << destroy.count() << '\n';
}

void EditorSuite(std::size_t samples)
{
    constexpr std::size_t count = 10000;
    Scene scene;
    scene.name = "Authoring benchmark";
    scene.objects.reserve(count);
    for (std::size_t i = 0; i < count; ++i)
    {
        Object object;
        object.name = "Object";
        object.id = std::to_string(i);
        if (i >= 2) object.parent = std::to_string(i / 2);
        object.position = {i == 0 ? 2.f : 1.f, 0.f, 0.f};
        scene.objects.push_back(std::move(object));
    }
    Sample("validate", count, samples, [&] { Validate(scene); });
    const auto before = WorldPosition(scene, scene.objects.back());
    Sample("edit_subtree", count, samples, [&] { Reparent(scene, "2", scene.objects[2].parent == "1" ? "0" : "1"); });
    if (!(std::abs(WorldPosition(scene, scene.objects.back()).x() - before.x()) < 0.0001f))
    {
        throw std::runtime_error("Edit changed world position");
    }
    Sample(
        "revision",
        count,
        samples,
        [&]
        {
            if (Revision(scene).empty()) throw std::runtime_error("Missing scene revision");
        });
}
}  // namespace

}  // namespace keke::tests

int main(int argc, char** argv)
{
    try
    {
        clip::Command command("keke_benchmarks");
        command.Option("--suite", "NAME", "world or editor")
            .Option("--samples", "N", "Timed samples per case, default 100");
        const auto args = command.Parse(argc, argv);
        if (!args.help.empty())
        {
            std::cout << args.help;
            return 0;
        }
        const auto name = args.Get("--suite").value_or("");
        const auto samples =
            clip::ParseNumber<std::size_t>(args.Get("--samples").value_or("100"), "--samples", 1, 10000);
        if (name != "world" && name != "editor") throw clip::ParseError("Choose --suite world or --suite editor");
        std::cout << "suite=" << name << " warmup=" << keke::tests::kWarmup << " compiler=" << __VERSION__ << '\n';
        if (name == "editor")
        {
            keke::tests::EditorSuite(samples);
        }
        else
        {
            for (std::size_t n : {1000u, 10000u, 100000u}) keke::tests::WorldSuite(n, samples);
        }
        rusage usage{};
        if (getrusage(RUSAGE_SELF, &usage) == 0)
        {
            // NOLINTNEXTLINE(cppcoreguidelines-pro-type-union-access): getrusage populates ru_maxrss.
            const auto peak = usage.ru_maxrss;
            std::cout << "peak_rss_kib=" << peak << '\n';
        }
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
