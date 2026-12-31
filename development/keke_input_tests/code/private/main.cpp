#include <iostream>
#include <keke_game/fixed_input.hpp>

namespace
{
using namespace keke;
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
        KeyChange{1ms, Key::Space, true},
        KeyChange{2ms, Key::Space, false},
        KeyChange{20ms, Key::Right, true},
        KeyChange{501ms, Key::Right, false},
        KeyChange{750ms, Key::Space, true},
        KeyChange{750ms, Key::Space, false}};
    std::vector<Observation> trace;
    FixedInput clock;
    int distance{};
    auto tick = [&](const Input& input)
    {
        if (input.Down(Key::Right)) ++distance;
        trace.push_back({input.Pressed(Key::Space), input.Released(Key::Space), input.Down(Key::Right), distance});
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
    Check(trace.front() == Observation{true, true, false, 0}, "Lost a sub-tick tap");
    Check(trace[1] == Observation{false, false, true, 1}, "Catch-up must separate input by tick");
    Check(trace[30] == Observation{false, false, false, 29}, "Movement duration changed");
    Check(trace[45] == Observation{true, true, false, 29}, "Equal timestamps must preserve insertion order");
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
    constexpr std::array reversed{KeyChange{21ms, Key::W, true}, KeyChange{20ms, Key::W, false}};
    try
    {
        clock.Advance(40ms, tick, reversed);
        throw std::runtime_error("Invalid trace accepted");
    }
    catch (const std::invalid_argument&)
    {
    }
    Check(steps == 0 && !clock.Pending().Down(Key::W), "Invalid trace partially applied");
    constexpr std::array changes{KeyChange{100ms, Key::W, true}, KeyChange{200ms, Key::W, false}};
    clock.Advance(1s, tick, changes);
    Check(steps == 5 && clock.DroppedTicks() == 55, "Input events must not reset frame budget");
    clock.Advance(Duration::max(), tick);
    Check(steps == 10 && clock.DroppedTicks() == 50 + 553402322211ULL, "Long frame overflowed");
}
}  // namespace

int main()
{
    const auto reference = Trace(60);
    Check(Trace(30) == reference && Trace(144) == reference, "Presentation rate affected gameplay");
    TestSession();
    TestBounds();
    std::cout << "Input tests passed\n";
}
