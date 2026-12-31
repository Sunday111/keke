#pragma once

#include "orchard.hpp"

namespace keke::orchard
{
constexpr float kPixelsPerUnit = 80.f;

inline V2 PixelOffset(V2 world)
{
    return {world.x() * kPixelsPerUnit, -world.y() * kPixelsPerUnit};
}

inline V2 Screen(V2 world)
{
    return V2{640.f, 360.f} + PixelOffset(world);
}

constexpr Color kSun{1.f, 0.71f, 0.18f, 1.f};
constexpr Color kMoon{0.22f, 0.94f, 0.91f, 1.f};
constexpr Color kThorn{1.f, 0.29f, 0.36f, 1.f};
constexpr Color kInk{0.035f, 0.09f, 0.13f, 1.f};

struct Painter
{
    Frame& frame;
    float time;

    void Rect(V2 center, V2 size, Color color, float angle = 0) const
    {
        frame.sprites.push_back({center, size, color, angle});
    }

    void Floor() const
    {
        Rect({640, 360}, {1280, 720}, kInk);
        for (int row = 0; row < 8; ++row)
        {
            const float light = 1.f - std::abs(3.5f - static_cast<float>(row)) / 5.f;
            Rect(
                {640, static_cast<float>(80 + row * 80)},
                {1264, 79},
                {.045f + .02f * light, .13f + .05f * light, .155f + .04f * light, 1.f});
            for (int column = 0; column < 15; ++column)
            {
                const auto n = column * 17 + row * 29;
                const auto x = static_cast<float>(48 + column * 80 + n % 56);
                const auto y = static_cast<float>(64 + row * 80 + n % 32);
                Rect({x, y}, {3, 3}, {.13f, .28f, .27f, 1.f}, 0.785f);
                if (n % 3 == 0)
                {
                    const auto sway = .25f * std::sin(time + static_cast<float>(n));
                    Rect({x + 7, y - 6}, {7, 16}, {.08f, .22f, .21f, 1.f}, .8f + sway);
                    Rect({x - 4, y - 4}, {5, 12}, {.1f, .24f, .2f, 1.f}, -.6f + sway);
                }
            }
        }
    }

    void Sign(V2 p, Polarity polarity, Color color) const
    {
        Rect(p, {15, 4}, color);
        if (polarity == Polarity::Sun) Rect(p, {4, 15}, color);
    }

    void Fruit(V2 p, const Seed& seed) const
    {
        const bool sun = seed.polarity == Polarity::Sun;
        const Color tint = sun ? kSun : kMoon;
        const auto angle = sun ? .7854f : 0.f;
        for (int i = 3; i > 0; --i)
        {
            const auto width = static_cast<float>(13 - 3 * i);
            Rect(p - PixelOffset(seed.velocity * (.05f * static_cast<float>(i))), {width, width}, tint, angle);
        }
        const float pulse = 34.f + std::sin(time * 4.f + p.x() * .02f) * 3.f;
        Rect(p, {pulse, pulse}, {tint.x(), tint.y(), tint.z(), .13f}, angle);
        Rect(p, {23, 23}, tint, angle);
        Rect(p + V2{5, -18}, {6, 12}, {.43f, .84f, .42f, 1.f}, .87f);
        Sign(p, seed.polarity, kInk);
    }

    void Mine(V2 p) const
    {
        for (int i = 0; i < 4; ++i) Rect(p, {34, 34}, kThorn, time * .48f + static_cast<float>(i) * .3927f);
        Rect(p, {23, 23}, kInk, .7854f);
        Rect(p + V2{0, -3}, {4, 12}, kThorn);
        Rect(p + V2{0, 8}, {4, 4}, kThorn);
    }

    void Basket(V2 p, Polarity polarity, unsigned recovery) const
    {
        Rect(p + V2{0, 12}, {54, 28}, {.04f, .09f, .1f, 1.f});
        Rect(p + V2{0, 3}, {46, 31}, {.69f, .32f, .15f, 1.f});
        for (int i = -2; i <= 2; ++i) Rect(p + V2{static_cast<float>(i * 9), 4}, {4, 28}, {.94f, .58f, .29f, 1.f});
        Rect(p + V2{0, -12}, {54, 7}, {1.f, .82f, .52f, 1.f});
        Rect(p, {23, 23}, kInk);
        Rect(p + V2{0, 20}, {43, 3}, {.93f, .58f, .29f, 1.f});
        Sign(p, polarity, recovery && recovery % 12 < 6 ? kThorn : polarity == Polarity::Sun ? kSun : kMoon);
    }

    void Ring(V2 p, Polarity polarity, float radius) const
    {
        for (int i = 0; i < 32; ++i)
        {
            const float angle = static_cast<float>(i) * .19634954f + time * (polarity == Polarity::Sun ? .45f : -.45f);
            const V2 direction{std::cos(angle), std::sin(angle)};
            Color tint = polarity == Polarity::Sun ? kSun : kMoon;
            if (i % 2 == 0) Rect(p + direction * 36.f, {4, 8}, tint, angle);
            tint.w() = .42f;
            Rect(p + direction * (kPixelsPerUnit * radius), {2, 8}, tint, angle);
        }
    }

    void Hud(const Round& round, Polarity polarity) const
    {
        Rect({31, 20}, {18, 18}, kSun, .7854f);
        Rect({39, 12}, {6, 12}, {.43f, .84f, .42f, 1.f}, .87f);
        frame.labels.push_back({{58, 10}, "DRIFT ORCHARD", kSun});
        frame.labels.push_back(
            {{325, 10}, "Gather matching seeds.  Dodge the red thorns.", Color{.84f, .92f, .85f, 1.f}});
        const bool sun = polarity == Polarity::Sun;
        const auto tint = sun ? kSun : kMoon;
        Rect({1090, 20}, {21, 21}, tint, sun ? .7854f : 0.f);
        Sign({1090, 20}, polarity, kInk);
        frame.labels.push_back({{1117, 10}, sun ? "SUN FIELD" : "MOON FIELD", tint});
        const float remaining = static_cast<float>(kRoundTicks - round.elapsed) / static_cast<float>(kRoundTicks);
        Rect({640, 678}, {1264, 4}, {.12f, .29f, .28f, 1.f});
        Rect({8 + 632 * remaining, 678}, {1264 * remaining, 4}, remaining < .2f ? kThorn : kMoon);
        for (int i = 0; i < 3; ++i)
            Rect(
                {static_cast<float>(37 + 28 * i), 699},
                {15, 15},
                i < round.shields ? kThorn : Color{.24f, .13f, .17f, 1.f},
                .785f);
        frame.labels.push_back(
            {{125, 690}, "SEEDS   " + std::to_string(round.collected) + " / " + std::to_string(round.target), kSun});
        frame.labels.push_back(
            {{400, 690}, "WASD  steer     SPACE  flip polarity     R  replay", Color{.84f, .92f, .85f, 1.f}});
        frame.labels.push_back({{1180, 690}, std::to_string((kRoundTicks - round.elapsed + 59) / 60) + " s", kMoon});
        if (round.outcome != Outcome::Running)
        {
            Rect({640, 360}, {480, 108}, kInk);
            const bool won = round.outcome == Outcome::Won;
            frame.labels.push_back(
                {{540, 332},
                 won             ? "HARVEST COMPLETE"
                 : round.shields ? "TIME EXPIRED"
                                 : "BASKET BROKEN",
                 won ? kSun : kThorn});
            frame.labels.push_back({{540, 370}, "Press R to play again"});
        }
    }
};
}  // namespace keke::orchard
