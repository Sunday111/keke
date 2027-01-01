#pragma once

#include <algorithm>
#include <chrono>
#include <keke_game/game.hpp>
#include <span>
#include <utility>

namespace keke
{
struct KeyChange
{
    std::chrono::nanoseconds offset;
    Key key;
    bool down;
};

class FixedInput
{
public:
    Input& Pending() { return input_; }
    [[nodiscard]] std::uint64_t DroppedTicks() const { return dropped_; }

    void LoseFocus()
    {
        input_.pressed.fill(false);
        input_.delta = {};
        for (std::size_t i = 0; i < input_.held.size(); ++i) input_.Set(static_cast<Key>(i), false);
    }

    void Suspend()
    {
        input_ = {};
        remainder_ = 0;
    }

    void Advance(std::chrono::nanoseconds elapsed, auto&& tick, std::span<const KeyChange> changes = {})
    {
        using Duration = std::chrono::nanoseconds;
        Duration previous{};
        if (elapsed < previous) throw std::invalid_argument("Negative frame duration");
        for (auto change : changes)
        {
            if (change.offset < previous || change.offset > elapsed || change.key >= Key::Count || change.key < Key::W)
                throw std::invalid_argument("Invalid key or unordered input outside the frame");
            previous = change.offset;
        }

        std::uint64_t budget = 5;
        auto advance = [&](Duration duration)
        {
            constexpr std::uint64_t second = Duration::period::den;
            constexpr std::uint64_t rate = 60;
            const auto ns = static_cast<std::uint64_t>(duration.count());
            remainder_ += (ns % second) * rate;
            const auto due = (ns / second) * rate + remainder_ / second;
            remainder_ %= second;
            const auto steps = std::min(due, budget);
            budget -= steps;
            dropped_ += due - steps;
            for (std::uint64_t i = 0; i < steps; ++i)
            {
                tick(std::as_const(input_));
                input_.ClearEdges();
            }
        };
        previous = {};
        for (auto change : changes)
        {
            advance(change.offset - previous);
            input_.Set(change.key, change.down);
            previous = change.offset;
        }
        advance(elapsed - previous);
    }

private:
    Input input_;
    std::uint64_t remainder_{};
    std::uint64_t dropped_{};
};
}  // namespace keke
