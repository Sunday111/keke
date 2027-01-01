#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <keke_game/game.hpp>
#include <keke_world/world.hpp>

namespace keke::orchard
{
constexpr float kArenaX = 7.55f;
constexpr float kArenaY = 3.4f;
constexpr unsigned kRoundTicks = 60 * 60;

enum class Polarity
{
    Sun,
    Moon
};

struct Round final : Component
{
    KEKE_COMPONENT(Round, Component, "FA0B82C3-28DD-4386-8CD3-073E223806CD")
    unsigned elapsed{};
    int shields = 3;
    int collected{};
    int target = 12;
    unsigned recovery{};
    unsigned recovery_ticks = 90;
    Outcome outcome = Outcome::Running;

    void Hit()
    {
        if (recovery == 0 && shields > 0)
        {
            --shields;
            recovery = recovery_ticks;
        }
    }
};

struct Magnet final : Component
{
    KEKE_COMPONENT(Magnet, Component, "56A43553-37DB-4350-8961-DFEC743EEAD4")
    Polarity polarity = Polarity::Sun;
    float radius = 1.2f;
    float strength = 18.f;

    V2 Acceleration(V2 to_basket, Polarity seed) const
    {
        const auto distance = to_basket.Length();
        if (distance >= radius || distance < 0.0001f) return {};
        const auto pull = strength * (1.f - distance / radius);
        return to_basket * ((seed == polarity ? pull : -pull) / distance);
    }
};

inline V2 ClampPosition(V2 point)
{
    return {std::clamp(point.x(), -kArenaX, kArenaX), std::clamp(point.y(), -kArenaY, kArenaY)};
}

struct Pilot final : Component
{
    KEKE_COMPONENT(Pilot, Component, "7B34D171-433D-49AB-9D15-F48DA7A490FE")
    float speed = 5;
    V2 direction{};

    void Read(const Input& input)
    {
        auto axis = [&](Key a, Key b, Key c, Key d) -> float
        {
            return (input.Down(a) || input.Down(b)) - (input.Down(c) || input.Down(d));
        };
        direction = {axis(Key::D, Key::Right, Key::A, Key::Left), axis(Key::W, Key::Up, Key::S, Key::Down)};
        if (direction.SquaredLength() > 1.f) direction = direction.Normalized();
        if (input.Pressed(Key::Space))
        {
            auto& polarity = Owner().GetComponent<Magnet>().polarity;
            polarity = polarity == Polarity::Sun ? Polarity::Moon : Polarity::Sun;
        }
    }

    void OnFixedUpdate(const FixedStep& step) override
    {
        auto& pose = Owner().GetComponent<Transform2D>();
        const auto position = pose.WorldPosition();
        pose.TranslateWorld(ClampPosition(position + direction * (speed * step.Seconds())) - position);
    }
};

struct Seed final : Component
{
    KEKE_COMPONENT(Seed, Component, "61BDC81B-BDF9-4E69-A4AB-BECFF8491E7C")
    Polarity polarity = Polarity::Sun;
    V2 velocity{};
    V2 drift{};
    V2 anchor{};
    bool collected{};

    void Move(V2 basket, const Magnet& field)
    {
        constexpr float dt = FixedStep::Seconds();
        auto& pose = Owner().GetComponent<Transform2D>();
        const auto origin = pose.WorldPosition();
        velocity += (field.Acceleration(basket - origin, polarity) + (anchor - origin) * 0.6f + drift) * dt;
        velocity *= 0.98f;
        pose.TranslateWorld(ClampPosition(origin + velocity * dt) - origin);
    }
};

struct Thorn final : Component
{
    KEKE_COMPONENT(Thorn, Component, "7650D4ED-E82F-4018-B021-8B403B4233AE")
    float amplitude = 0.16f;
    float phase{};
    V2 origin{};
    V2 previous{};

    void OnFixedUpdate(const FixedStep& step) override
    {
        auto& pose = Owner().GetComponent<Transform2D>();
        previous = pose.WorldPosition();
        phase += 1.6f * step.Seconds();
        pose.SetLocalPosition(origin + V2{std::sin(phase) * amplitude, 0});
    }
};
}  // namespace keke::orchard
