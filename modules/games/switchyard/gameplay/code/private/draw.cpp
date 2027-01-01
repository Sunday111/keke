#include "yard.hpp"

namespace keke::yard
{
namespace
{
constexpr Color kPanel{.04f, .075f, .105f, 1};
constexpr Color kMuted{.25f, .36f, .42f, 1};
constexpr Color kPrint{.83f, .91f, .9f, 1};
constexpr Color kMint{.2f, .93f, .72f, 1};
constexpr Color kAmber{1, .74f, .22f, 1};
constexpr Color kAlert{1, .32f, .26f, 1};
constexpr std::array<Color, 4> kPaint{
    {{1, .37f, .20f, 1}, {.28f, .94f, .5f, 1}, {.32f, .72f, 1, 1}, {1, .8f, .16f, 1}}};

void Line(Frame& frame, V2 a, V2 b, float width, Color color)
{
    auto d = b - a;
    frame.sprites.push_back(
        {.center = (a + b) * .5f, .size = {d.Length(), width}, .color = color, .angle = std::atan2(d.y(), d.x())});
}

void Track(Frame& f, const Dispatch& d, Node from, Node to, bool selected)
{
    auto a = d.Position(from);
    auto b = d.Position(to);
    auto path = b - a;
    auto length = path.Length();
    if (length < .01f) return;
    auto yaw = std::atan2(path.y(), path.x());
    auto side = V3{-std::sin(yaw), std::cos(yaw), 0};
    auto midpoint = (a + b) * .5f;
    f.boxes.push_back(
        {.center = midpoint + V3{0, 0, .02f},
         .size = {length, .68f, .06f},
         .color = {.21f, .27f, .29f, 1},
         .yaw = yaw});
    for (int offset = 11; offset < 3000; offset += 34)
    {
        const float t = static_cast<float>(offset) / 100.f;
        if (t >= length) break;
        f.boxes.push_back(
            {.center = a + path * (t / length) + V3{0, 0, .068f},
             .size = {.11f, .60f, .05f},
             .color = {.30f, .22f, .19f, 1},
             .yaw = yaw});
    }
    for (float shift : {-.17f, .17f})
    {
        f.boxes.push_back(
            {.center = midpoint + side * shift + V3{0, 0, .12f},
             .size = {length, .043f, .065f},
             .color = selected ? kMint : kMuted,
             .yaw = yaw});
    }
    Line(f, kBoard[Id(from)], kBoard[Id(to)], selected ? 6.f : 3.f, selected ? kMint : kMuted);
}

void Cargo(Frame& f, V3 pos, Node cargo, float yaw)
{
    V3 axis{std::cos(yaw), std::sin(yaw), 0};
    unsigned index = Depot(cargo);
    f.boxes.push_back({.center = pos + V3{0, 0, .28f}, .size = {.95f, .58f, .26f}, .color = kPanel, .yaw = yaw});
    f.boxes.push_back({.center = pos + V3{0, 0, .60f}, .size = {.87f, .53f, .45f}, .color = kPaint[index], .yaw = yaw});
    for (unsigned j = 0; j <= index; ++j)
    {
        f.boxes.push_back(
            {.center = pos + axis * (.17f * static_cast<float>(j) - .085f * static_cast<float>(index)) + V3{0, 0, .84f},
             .size = {.08f, .43f, .055f},
             .color = kPanel,
             .yaw = yaw});
    }
}

void Board(Frame& f, const Dispatch& d)
{
    auto label = [&](float x, float y, std::string text, Color color = kPrint)
    {
        f.labels.push_back({.position = {x, y}, .text = std::move(text), .color = color});
    };
    auto rect = [&](float x, float y, float w, float h, Color c)
    {
        f.sprites.push_back({.center = {x, y}, .size = {w, h}, .color = c});
    };
    auto mark = [&](float x, float y, unsigned n)
    {
        rect(x, y, 68, 28, kPaint[n]);
        for (unsigned j = 0; j <= n; ++j)
        {
            rect(x + 12.f * static_cast<float>(j) - 6.f * static_cast<float>(n), y, 5, 17, kPanel);
        }
    };
    auto load = Depot(d.Load());
    label(60, 520, "MANIFEST", kMint);
    mark(94, 568, load);
    label(145, 555, kNames[load], kPaint[load]);
    label(60, 617, "UP NEXT", kMuted);
    label(60, 645, kNames[Depot(d.Load(1))]);
    rect(248, 596, 2, 159, kMuted);
    for (unsigned i = 0; i < 4; ++i)
    {
        auto y = kBoard[4 + i].y();
        mark(886, y, i);
        label(935, y - 11, kNames[i], i == load ? kPaint[i] : kPrint);
    }
    rect(1018, 596, 2, 159, kMuted);
    label(1046, 520, "DELIVERIES");
    for (int i = 0; i < 6; i++) rect(static_cast<float>(1056 + 26 * i), 564, 20, 14, i < d.delivered ? kMint : kMuted);
    label(1046, 602, "MISTAKES");
    for (int i = 0; i < 3; i++) rect(static_cast<float>(1069 + 52 * i), 646, 44, 14, i < d.errors ? kAlert : kMuted);
    for (unsigned i = 0; i < 3; ++i)
    {
        const auto& turnout = d.switches[i];
        auto point = turnout.point;
        auto position = d.Position(point);
        auto destination = d.Exit(turnout);
        auto locked = d.Locked(point);
        auto light = locked ? kAlert : point == d.to ? kAmber : kMint;
        auto delta = d.Position(destination) - position;
        auto angle = std::atan2(delta.y(), delta.x());
        f.boxes.push_back({.center = position + V3{0, 0, .16f}, .size = {.73f, .73f, .12f}, .color = kPanel});
        f.boxes.push_back(
            {.center = position + V3{0, 0, .23f}, .size = {.56f, .12f, .05f}, .color = light, .yaw = angle});
        const auto& lever = d.GetLever(turnout);
        auto* signal = d.Owner().GetWorld().Find(lever.signal);
        if (signal && signal->IsActive())
        {
            auto post = signal->WorldPosition();
            f.boxes.push_back({.center = post, .size = {.09f, .09f, .73f}, .color = kPanel});
            Box lamp{.center = post + V3{0, 0, .44f}, .size = {.25f, .25f, .28f}, .color = light};
            if (lever.reversed) lamp.mesh = "keke_switchyard_example/signal.obj";
            f.boxes.push_back(std::move(lamp));
        }
        auto p = kBoard[Id(point)];
        rect(p.x(), p.y(), 84, 52, light);
        rect(p.x(), p.y(), 78, 46, kPanel);
        label(p.x() - 31, p.y() - 12, std::to_string(i + 1), light);
        float tilt = (destination == turnout.right) ? 1.f : -1.f;
        Line(f, p + V2{-3, 0}, p + V2{23, tilt * 13}, 5, light);
        rect(p.x() + 23, p.y() + tilt * 13, 11, 11, light);
        if (locked) label(p.x() - 30, p.y() + 26, "LOCK", kAlert);
    }
    auto* sign = d.Owner().GetWorld().Find(d.sign);
    if (sign && sign->IsActive())
    {
        f.boxes.push_back({.center = sign->WorldPosition(), .size = {.5f, .14f, .22f}, .color = kAmber});
    }
    auto origin = kBoard[Id(d.from)];
    auto dot = origin + (kBoard[Id(d.to)] - origin) * d.Progress();
    rect(dot.x(), dot.y(), 18, 18, kPrint);
    rect(dot.x(), dot.y(), 12, 12, kPaint[load]);
    if (d.result != Outcome::Running || d.flash)
    {
        rect(640, 91, 400, 52, kPanel);
        if (d.result == Outcome::Won)
        {
            label(515, 79, "SHIFT COMPLETE    /    R  AGAIN", kMint);
        }
        else if (d.result == Outcome::Lost)
        {
            label(515, 79, "SHIFT FAILED    /    R  RETRY", kAlert);
        }
        else
        {
            label(576, 79, d.correct ? "DELIVERED" : "WRONG DEPOT", d.correct ? kMint : kAlert);
        }
    }
}
}  // namespace

void DrawYard(const Dispatch& d, Frame& f)
{
    f.eye = {d.pan, -10, 9.5f};
    f.target = {0, -2.7f, 0};
    auto base = d.Owner().GetComponent<Transform3D>().WorldPosition();
    f.boxes.push_back({.center = base + V3{0, 0, -.5f}, .size = {13.2f, 12, .75f}, .color = kPanel});
    f.boxes.push_back({.center = base + V3{0, 0, -.125f}, .size = {13, 11.8f, .25f}, .color = {.13f, .31f, .29f, 1}});
    for (float side : {-1.f, 1.f})
    {
        for (int i = 0; i < 9; ++i)
        {
            V3 pos =
                base + V3{side * (6.1f - .1f * static_cast<float>(i % 3)), static_cast<float>(i) * 1.18f - 4.6f, .29f};
            f.boxes.push_back({.center = pos, .size = {.16f, .16f, .58f}, .color = {.31f, .22f, .18f, 1}});
            f.boxes.push_back(
                {.center = pos + V3{0, 0, .5f},
                 .size = {.68f, .68f, .85f},
                 .color = {.07f, .51f, .39f, 1},
                 .yaw = .3f * static_cast<float>(i)});
            f.boxes.push_back(
                {.center = pos + V3{0, 0, 1},
                 .size = {.43f, .43f, .48f},
                 .color = {.18f, .65f, .36f, 1},
                 .yaw = .3f * static_cast<float>(i)});
        }
    }
    f.sprites.push_back({.center = {640, 595}, .size = {1220, 202}, .color = kPanel});
    f.sprites.push_back({.center = {640, 495}, .size = {1220, 3}, .color = kMint});
    Track(f, d, Node::Entry, Node::Fork, true);
    for (auto& turnout : d.switches)
    {
        for (auto target : {turnout.left, turnout.right}) Track(f, d, turnout.point, target, d.Exit(turnout) == target);
    }
    for (Node n : {Node::Clay, Node::Pine, Node::Salt, Node::Gold})
    {
        auto p = d.Position(n);
        f.boxes.push_back({.center = p + V3{0, .63f, .47f}, .size = {1.38f, 1.12f, .92f}, .color = kMuted});
        f.boxes.push_back({.center = p + V3{0, .63f, 1.01f}, .size = {1.54f, 1.25f, .18f}, .color = kPaint[Depot(n)]});
        f.boxes.push_back({.center = p + V3{0, .05f, .43f}, .size = {1.13f, .07f, .82f}, .color = kPanel});
        Cargo(f, p + V3{0, .63f, .99f}, n, 0);
    }
    auto delta = d.Position(d.to) - d.Position(d.from);
    Cargo(f, d.Position(d.from) + delta * d.Progress(), d.Load(), std::atan2(delta.y(), delta.x()));
    Board(f, d);
}
}  // namespace keke::yard
