#include <iostream>
#include <keke_game/fixed_input.hpp>

namespace keke::tests
{
namespace
{
using namespace std::chrono_literals;
using Duration = std::chrono::nanoseconds;

void Check(bool value, const char* reason)
{
    if (!value) throw std::runtime_error(reason);
}

struct Observation
{
    bool press, release, held;
    int distance;
    bool operator==(const Observation&) const = default;
};

auto Trace(int hz)
{
    constexpr std::array changes{
        KeyChange{.offset = 1ms, .key = Key::Space, .down = true},
        KeyChange{.offset = 2ms, .key = Key::Space, .down = false},
        KeyChange{.offset = 20ms, .key = Key::Right, .down = true},
        KeyChange{.offset = 501ms, .key = Key::Right, .down = false},
        KeyChange{.offset = 750ms, .key = Key::Space, .down = true},
        KeyChange{.offset = 750ms, .key = Key::Space, .down = false}};
    std::vector<Observation> trace;
    FixedInput clock;
    int distance{};
    auto tick = [&](const Input& input)
    {
        if (input.Down(Key::Right)) ++distance;
        trace.push_back(
            {.press = input.Pressed(Key::Space),
             .release = input.Released(Key::Space),
             .held = input.Down(Key::Right),
             .distance = distance});
    };
    auto next = changes.begin();
    Duration start{};
    for (int frame = 1; frame <= hz; ++frame)
    {
        const auto end = Duration{1s} * frame / hz;
        std::vector<KeyChange> events;
        while (next != changes.end() && next->offset <= end)
        {
            events.push_back(*next++);
            events.back().offset -= start;
        }
        clock.Advance(end - start, tick, events);
        start = end;
    }
    Check(trace.size() == 60 && !clock.DroppedTicks(), "One second must deliver 60 ticks");
    Check(
        trace.front() == Observation{.press = true, .release = true, .held = false, .distance = 0},
        "Lost a sub-tick tap");
    Check(
        trace[1] == Observation{.press = false, .release = false, .held = true, .distance = 1},
        "Catch-up must separate input by tick");
    Check(
        trace[30] == Observation{.press = false, .release = false, .held = false, .distance = 29},
        "Movement duration changed");
    Check(
        trace[45] == Observation{.press = true, .release = true, .held = false, .distance = 29},
        "Equal timestamps must preserve insertion order");
    return trace;
}

void TestSession()
{
    FixedInput clock;
    auto& input = clock.Pending();
    input.Set(Key::W, true);
    input.delta = {3, 2};
    auto unexpected = [](const Input&)
    {
        throw std::runtime_error("Unexpected tick");
    };
    clock.Advance(5ms, unexpected);
    input.delta += V2{4, 5};
    int steps{};
    clock.Advance(
        100ms,
        [&](const Input& sample)
        {
            Check(
                sample.Down(Key::W) && sample.Pressed(Key::W) == (steps == 0),
                "Held key or press repeated incorrectly");
            const float expected = steps == 0 ? 7.f : 0.f;
            Check(
                std::abs(sample.delta.x() - expected) < .0001f && std::abs(sample.delta.y() - expected) < .0001f,
                "Pointer motion repeated or lost");
            ++steps;
        });
    Check(steps == 5 && clock.DroppedTicks() == 1, "Catch-up must cap at five ticks");
    clock.LoseFocus();
    clock.LoseFocus();
    clock.Advance(
        12ms,
        [&](const Input& sample)
        {
            Check(!sample.Down(Key::W) && sample.Released(Key::W), "Focus loss left a key held");
            ++steps;
        });
    Check(steps == 6, "Catch-up discarded fractional time");
    input.Set(Key::Space, true);
    clock.Advance(15ms, unexpected);
    clock.Suspend();
    clock.Advance(2ms, unexpected);
    clock.Advance(
        15ms,
        [&](const Input& sample)
        {
            Check(
                !sample.Down(Key::Space) && !sample.Pressed(Key::Space) && !sample.Released(Key::W),
                "Input survived suspension");
            ++steps;
        });
    Check(steps == 7, "Resume changed tick rate");
}

void TestBounds()
{
    FixedInput clock;
    int steps{};
    auto tick = [&](const Input&)
    {
        ++steps;
    };
    constexpr std::array reversed{
        KeyChange{.offset = 21ms, .key = Key::W, .down = true},
        KeyChange{.offset = 20ms, .key = Key::W, .down = false}};
    try
    {
        clock.Advance(40ms, tick, reversed);
        throw std::runtime_error("Invalid trace accepted");
    }
    catch (const std::invalid_argument&)
    {
    }
    Check(steps == 0 && !clock.Pending().Down(Key::W), "Invalid trace partially applied");
    constexpr std::array changes{
        KeyChange{.offset = 100ms, .key = Key::W, .down = true},
        KeyChange{.offset = 200ms, .key = Key::W, .down = false}};
    clock.Advance(1s, tick, changes);
    Check(steps == 5 && clock.DroppedTicks() == 55, "Input events must not reset frame budget");
    clock.Advance(Duration::max(), tick);
    Check(steps == 10 && clock.DroppedTicks() == 50 + 553402322211ULL, "Long frame overflowed");
}
}  // namespace

}  // namespace keke::tests

int main()
{
    const auto reference = keke::tests::Trace(60);
    keke::tests::Check(
        keke::tests::Trace(30) == reference && keke::tests::Trace(144) == reference,
        "Presentation rate affected gameplay");
    keke::tests::TestSession();
    keke::tests::TestBounds();
    std::cout << "Input tests passed\n";
}
