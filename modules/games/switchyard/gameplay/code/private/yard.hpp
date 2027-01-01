#pragma once

#include <algorithm>
#include <cmath>
#include <keke_game/game.hpp>
#include <keke_world/world.hpp>
#include <string_view>

namespace keke::yard
{
enum class Node : unsigned
{
    Entry,
    Fork,
    West,
    East,
    Clay,
    Pine,
    Salt,
    Gold
};
constexpr std::array kIds{"entry", "fork/switch", "west/switch", "east/switch", "clay", "pine", "salt", "gold"};
constexpr std::array
    kOrders{Node::Salt, Node::Pine, Node::Gold, Node::Clay, Node::Pine, Node::Salt, Node::Gold, Node::Pine};
constexpr std::array kKeys{Key::One, Key::Two, Key::Three};
constexpr std::array<V2, 8> kBoard{
    {{295, 595}, {433, 595}, {652, 550}, {652, 640}, {886, 528}, {886, 572}, {886, 618}, {886, 662}}};
constexpr std::array kNames{"CLAY", "PINE", "SALT", "GOLD"};
constexpr unsigned Id(Node n)
{
    return static_cast<unsigned>(n);
}
constexpr unsigned Depot(Node n)
{
    return Id(n) - Id(Node::Clay);
}

struct Lever final : Component
{
    KEKE_COMPONENT(Lever, Component, "52365945-3830-4B1F-BE3F-CDBD000EA283")
    ComponentHandle<Transform3D> signal;
    bool right{};
    bool reversed{};
    bool initial{};
};

struct Turnout
{
    Node point{};
    Node left{};
    Node right{};
    ComponentHandle<Lever> lever{};
};

struct Dispatch final : Component
{
    KEKE_COMPONENT(Dispatch, Component, "722F0865-37A7-45E7-819E-FE36E81BA317")
    std::array<Turnout, 3> switches{
        {{Node::Fork, Node::West, Node::East},
         {Node::West, Node::Clay, Node::Pine},
         {Node::East, Node::Salt, Node::Gold}}};
    ComponentHandle<Transform3D> sign;
    std::array<V3, 8> positions{};
    float speed{};
    float pan{};
    Node from = Node::Entry;
    Node to = Node::Fork;
    float distance{};
    int delivered{};
    int errors{};
    Outcome result{};
    unsigned flash{};
    bool correct{};
    Input input{};

    Node Load(unsigned ahead = 0) const
    {
        return kOrders[(static_cast<unsigned>(delivered + errors) + ahead) % kOrders.size()];
    }
    V3 Position(Node point) const { return positions[Id(point)]; }
    float Length() const { return (Position(to) - Position(from)).Length(); }
    float Progress() const { return distance / std::max(.001f, Length()); }
    bool Locked(Node point) const
    {
        return (point == from && distance < .5f) || (point == to && Length() - distance <= .5f);
    }
    const Lever& GetLever(const Turnout& turnout) const { return *Owner().GetWorld().Find(turnout.lever); }
    Node Exit(const Turnout& turnout) const
    {
        auto& lever = GetLever(turnout);
        return lever.right != lever.reversed ? turnout.right : turnout.left;
    }

    void Reset()
    {
        delivered = errors = 0;
        flash = 0;
        result = Outcome::Running;
        pan = distance = 0;
        from = Node::Entry;
        to = Node::Fork;
        for (auto& turnout : switches)
        {
            auto& lever = *Owner().GetWorld().Find(turnout.lever);
            lever.right = lever.initial;
        }
    }

    void OnFixedUpdate(const FixedStep& step) override
    {
        if (input.Pressed(Key::R))
        {
            Reset();
            return;
        }
        if (result != Outcome::Running) return;
        if (flash) --flash;
        for (unsigned i = 0; i < switches.size(); ++i)
        {
            auto& turnout = switches[i];
            auto diff = input.cursor - kBoard[Id(turnout.point)];
            bool clicked = input.Pressed(Key::Mouse) && std::abs(diff.x()) <= 42 && std::abs(diff.y()) <= 26;
            if ((input.Pressed(kKeys[i]) || clicked) && !Locked(turnout.point))
            {
                auto& lever = *Owner().GetWorld().Find(turnout.lever);
                if (lever.IsActive()) lever.right = !lever.right;
            }
        }
        int direction = (input.Down(Key::D) || input.Down(Key::Right)) - (input.Down(Key::A) || input.Down(Key::Left));
        pan = std::clamp(pan + static_cast<float>(direction) * step.Seconds() * 2.f, -2.f, 2.f);

        distance += speed * step.Seconds();
        if (distance + .00001f < Length()) return;
        distance = std::max(0.f, distance - Length());
        from = to;
        if (Id(from) < Id(Node::Clay))
        {
            to = Exit(switches[Id(from) - 1]);
            return;
        }
        correct = from == Load();
        flash = 60;
        if (correct)
            ++delivered;
        else
            ++errors;
        if (delivered >= 6) result = Outcome::Won;
        if (errors >= 3) result = Outcome::Lost;
        from = Node::Entry;
        to = Node::Fork;
        distance = 0;
    }
};

void DrawYard(const Dispatch& yard, Frame& frame);
}  // namespace keke::yard
