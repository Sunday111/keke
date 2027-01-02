#include <keke_example_support/canvas.hpp>
#include <keke_example_support/mode.hpp>
#include <keke_module/module.hpp>
#include <random>

#include "board.hpp"

namespace forge
{
namespace
{
using arcade::Mode;
using keke::Color;
using keke::Frame;
using keke::Game;
using keke::GameMode;
using keke::Input;
using keke::Key;
using keke::Outcome;
using keke::Scene;
using keke::Status;
using keke::V2;
struct Pilot
{
    Piece active, preview;
    int gravity{}, held{}, direction{};
    Intent Read(const Input& input, Key minus, Key plus, Key rotate, Key soft, Key drop)
    {
        int axis = static_cast<int>(input.Down(plus) || input.Pressed(plus)) -
                   static_cast<int>(input.Down(minus) || input.Pressed(minus));
        if (direction != axis || input.Pressed(minus) || input.Pressed(plus)) held = 0;
        direction = axis;
        bool move = held == 0 || (held >= 12 && held % 4 == 0);
        if (axis) held = held == 15 ? 12 : held + 1;
        return {
            .sideways = move ? axis : 0,
            .rotate = input.Pressed(rotate),
            .soft = input.Pressed(soft) || input.Down(soft),
            .drop = input.Pressed(drop)};
    }
};

class Twinforge final : public Game
{
public:
    Twinforge(const arcade::Settings& options, std::uint64_t seed)
        : mode(arcade::InitialMode(options)),
          period(options.Get<int>("fall_ticks", 5, 120)),
          target(options.Get<int>("target", 0, 1000)),
          foundation(options.Get<bool>("foundation", false, true)),
          initial(static_cast<std::uint32_t>(seed ^ (seed >> 32)))
    {
        Reset();
    }

    void Tick(const Input& input) override
    {
        if (input.Pressed(Key::R))
        {
            Reset();
            return;
        }
        if (outcome != Outcome::Running) return;
        if (!started)
        {
            if (input.Pressed(Key::M))
            {
                mode = arcade::Next(mode);
                Reset();
            }
            if (!input.Pressed(Key::Space) && !input.Pressed(Key::Mouse)) return;
            started = true;
        }
        if (input.Pressed(Key::P)) paused = !paused;
        if (paused) return;
        ++age;
        std::array<Intent, 2> actions{};
        actions[0] = pilots[0].Read(input, Key::A, Key::D, Key::E, Key::S, Key::W);
        if (mode == Mode::Pair)
        {
            actions[1] = pilots[1].Read(input, Key::Left, Key::Right, Key::RightCtrl, Key::Down, Key::Up);
        }
        if (mode == Mode::Computer && pilots[1].active.count && age % 6 == 0)
        {
            actions[1] = Partner(board, pilots[1].active, pilots[0].active);
        }
        std::array<Piece, 2> proposed{};
        for (std::size_t i = 0; i < 2; ++i)
        {
            auto& current = pilots[i].active;
            if (!current.count) continue;
            auto valid = [&](const Piece& candidate)
            {
                return board.Fits(candidate) && !candidate.Touches(pilots[1 - i].active);
            };
            auto piece = current;
            if (actions[i].rotate)
            {
                auto rotated = piece.Rotate();
                for (auto kick : {centre, left, right, up, down, Cell{.x = -2, .y = 0}, Cell{.x = 2, .y = 0}})
                {
                    auto candidate = rotated.Shift(kick);
                    if (valid(candidate))
                    {
                        piece = candidate;
                        break;
                    }
                }
            }
            auto shifted = piece.Shift({.x = actions[i].sideways, .y = 0});
            proposed[i] = valid(shifted) ? shifted : piece;
        }
        if (!proposed[0].Touches(proposed[1]))
        {
            for (std::size_t i = 0; i < 2; ++i) pilots[i].active = proposed[i];
        }

        Descend(actions);
        if (pilots[0].active.count || pilots[1].active.count) return;
        int cleared = board.Clear();
        lines += cleared;
        score += cleared * cleared * 100;
        if (target && lines >= target)
        {
            outcome = Outcome::Won;
            return;
        }
        Spawn();
    }
    [[nodiscard]] Status Inspect() const override
    {
        if (outcome != Outcome::Running)
        {
            return {
                .outcome = outcome,
                .score = score,
                .message = outcome == Outcome::Won ? "Goal reached" : "Overflow"};
        }
        if (!started) return {.outcome = outcome, .score = score, .message = std::string(ModeName())};
        if (paused) return {.outcome = outcome, .score = score, .message = "Paused"};
        if (!pilots[0].active.count) return {.outcome = outcome, .score = score, .message = "Left locked"};
        if (mode != Mode::Solo && !pilots[1].active.count)
        {
            return {.outcome = outcome, .score = score, .message = "Right locked"};
        }
        return {.outcome = outcome, .score = score, .message = "Lines " + std::to_string(lines)};
    }
    void Draw(Frame& frame) const override;

private:
    void Descend(const std::array<Intent, 2>& actions)
    {
        std::array<bool, 2> due{};
        for (std::size_t i = 0; i < pilots.size(); ++i)
        {
            auto& pilot = pilots[i];
            due[i] = pilot.active.count && (++pilot.gravity >= Interval() || actions[i].soft || actions[i].drop);
        }
        while (due[0] || due[1])
        {
            for (std::size_t i = 0; i < pilots.size(); ++i)
            {
                auto& pilot = pilots[i];
                if (!due[i] || board.Fits(pilot.active.Shift(down))) continue;
                board.Settle(pilot.active, i == 0 ? Metal::Copper : Metal::Ice);
                pilot.active = {};
                due[i] = false;
            }
            const bool together = due[0] && due[1];
            for (std::size_t i = 0; i < pilots.size(); ++i)
            {
                if (!due[i]) continue;
                auto& pilot = pilots[i];
                const auto next = pilot.active.Shift(down);
                if (!together && !board.Fits(next)) continue;
                if (!together && next.Touches(pilots[1 - i].active))
                {
                    pilot.gravity = Interval();
                    due[i] = false;
                    continue;
                }
                pilot.active = next;
                pilot.gravity = 0;
                due[i] = actions[i].drop;
            }
        }
    }
    [[nodiscard]] std::string_view ModeName() const
    {
        return mode == Mode::Solo ? "SOLO" : mode == Mode::Pair ? "CO-OP" : "CPU PARTNER";
    }
    [[nodiscard]] int Interval() const { return std::max(5, period - lines / 3 * 2); }
    void Reset()
    {
        board = {};
        board.margin = mode == Mode::Solo ? 3 : 0;
        random.seed(initial);
        pilots = {};
        for (std::size_t i = 0; i < pilots.size(); ++i) pilots[i].preview = patterns[i];
        outcome = Outcome::Running;
        score = lines = 0;
        started = paused = false;
        Spawn();
        if (foundation)
        {
            auto& row = board.rows.back();
            row.fill(Metal::Stone);
            for (auto& p : pilots)
            {
                p.active.Each(
                    [&](Cell cell)
                    {
                        if (cell.y == p.active.pivot.y) row[static_cast<std::size_t>(cell.x)] = Metal::Empty;
                    });
            }
        }
    }
    void Spawn()
    {
        age = 0;
        for (std::size_t i = 0; i < (mode == Mode::Solo ? 1u : 2u); ++i)
        {
            auto& pilot = pilots[i];
            pilot.active = pilot.preview.Shift({.x = mode == Mode::Solo ? 7 : i == 0 ? 4 : 11, .y = 1});
            pilot.preview = patterns[random() % patterns.size()];
            pilot.gravity = pilot.direction = pilot.held = 0;
            if (!board.Fits(pilot.active)) outcome = Outcome::Lost;
        }
    }
    Mode mode;
    int period, target;
    bool foundation;
    std::uint32_t initial;
    std::mt19937 random;
    Board board;
    std::array<Pilot, 2> pilots{};
    Outcome outcome{};
    int lines{}, score{};
    std::uint64_t age{};
    bool started{}, paused{};
};

constexpr Color night{.03f, .047f, .105f, 1}, slate{.094f, .137f, .22f, 1}, rim{.18f, .25f, .38f, 1},
    white{.93f, .96f, .88f, 1}, orange{1, .47f, .23f, 1}, ice{.23f, .87f, .93f, 1}, gold{1, .83f, .38f, 1};
void Twinforge::Draw(Frame& frame) const
{
    arcade::Canvas c{frame};
    auto block = [&](V2 point, Color tint, float size)
    {
        c.Rect(point, {size - 2, size - 2}, tint);
        c.Rect(point, {size - 6, size - 6}, night);
        c.Rect(point, {size - 9, size - 9}, tint);
        c.Rect(point + V2{0, size * .21f}, {size - 9, size * .16f}, {0, 0, 0, .2f});
        c.Rect(point - V2{size * .19f, size * .19f}, {size * .22f, 3}, white);
    };
    auto pos = [](Cell cell)
    {
        return V2{400 + static_cast<float>(cell.x) * 32, 88 + static_cast<float>(cell.y) * 32};
    };
    c.Rect({640, 360}, {1280, 720}, night);
    for (int i = 0; i < 24; ++i)
    {
        float x = static_cast<float>(i) * 58;
        c.Rect({x, 360}, {1, 1200}, slate, .42f);
    }
    auto solo = mode == Mode::Solo;
    const auto width = solo ? 320.f : 512.f;
    c.Rect({640, 360}, {width + 18, 594}, rim);
    c.Rect({640, 360}, {width + 8, 584}, night);
    for (int x = board.margin; x < Board::width - board.margin; ++x)
    {
        for (int y = 0; y < Board::height; ++y)
        {
            auto at = pos({.x = x, .y = y});
            auto metal = board.rows[static_cast<std::size_t>(y)][static_cast<std::size_t>(x)];
            if (metal == Metal::Empty)
            {
                c.Rect(at, {31, 31}, {.065f, .093f, .16f, 1});
            }
            else
            {
                block(at, metal == Metal::Copper ? orange : metal == Metal::Ice ? ice : rim, 32);
            }
        }
    }
    c.Text({640, 17}, "TWINFORGE", 5, white);
    for (std::size_t i = 0; i < 2; ++i)
    {
        const auto tint = i == 0 ? orange : ice;
        const auto x = i == 0 ? 196.f : 1084.f;
        const bool cpu = i == 1 && mode == Mode::Computer;
        c.Rect({x, 360}, {308, 580}, rim);
        c.Rect({x, 360}, {302, 574}, night);
        c.Rect({x, 91}, {300, 8}, tint);
        c.Text({x, 124}, i == 0 ? "COPPER" : solo ? "FORGE" : cpu ? "ICE CPU" : "ICE", 5, tint);
        auto& pilot = pilots[i];
        if (!solo || i == 0)
        {
            c.Text({x, 204}, "NEXT", 3, white);
            pilot.preview.Each(
                [&](Cell cell)
                { block(V2{x, 287} + V2{static_cast<float>(cell.x), static_cast<float>(cell.y)} * 26.f, tint, 26); });
            if (pilot.active.count)
            {
                auto shadow = board.Landing(pilot.active, pilots[1 - i].active);
                shadow.Each(
                    [&](Cell cell)
                    {
                        c.Rect(pos(cell), {28, 28}, tint);
                        c.Rect(pos(cell), {24, 24}, slate);
                    });
                pilot.active.Each([&](Cell cell) { block(pos(cell), tint, 32); });
            }
            else
            {
                c.Text({x, 351}, "LOCKED", 3, tint);
            }
        }
        else
        {
            c.Text({x, 226}, "COMPLETE ROWS", 3, white);
            c.Text({x, 284}, "TO SCORE", 3, white);
        }
        c.Rect({x, 400}, {240, 3}, rim);
        if (cpu || (i && solo))
        {
            c.Text({x, 456}, cpu ? "AI ASSISTS" : "SOLO RUN", 3, tint);
            c.Text({x, 526}, target ? "GOAL " + std::to_string(target) : "ENDLESS", 3, white);
        }
        else
        {
            c.Text({x, 433}, i == 0 ? "A D   SLIDE" : "LEFT RIGHT MOVE", 3, white);
            c.Text({x, 483}, i == 0 ? "E   ROTATE" : "RCTRL   ROTATE", 3, tint);
            c.Text({x, 533}, i == 0 ? "S   SOFT DROP" : "DOWN  SOFT DROP", 3, white);
            c.Text({x, 583}, i == 0 ? "W   HARD DROP" : "UP    HARD DROP", 3, white);
        }
    }
    if (!started || paused || outcome != Outcome::Running)
    {
        c.Rect({640, 359}, {width + 16, 192}, rim);
        c.Rect({640, 359}, {width + 8, 184}, night);
        auto title = !started ? ModeName() : paused ? "PAUSED" : outcome == Outcome::Won ? "CLEARED" : "OVERFLOW";
        c.Text({640, 299}, title, 5, gold);
        c.Text({640, 362}, !started ? "SPACE TO START" : paused ? "P TO RESUME" : "R TO RESET", 3, white);
        c.Text({640, 406}, !started ? "M CHANGE MODE" : "SCORE " + std::to_string(score), 3, ice);
    }
    c.Text({196, 680}, "SCORE " + std::to_string(score), 3, orange);
    c.Text({640, 680}, "P PAUSE    R RESET", 3, white);
    c.Text({1084, 680}, "LINES " + std::to_string(lines), 3, ice);
}
}  // namespace
}  // namespace forge
namespace keke
{
namespace
{
class TwinforgeModule final : public GameModule
{
public:
    static constexpr auto ReflectType()
    {
        return refl::StaticClassTypeInfo<TwinforgeModule>(
            "TwinforgeModule",
            TypeId::Create("42367CF9-C7E9-4E3A-A92E-ABF5EF61CBD1"));
    }
    [[nodiscard]] TypeId GetTypeId() const noexcept override { return TypeIdOf<TwinforgeModule>(); }
    std::unique_ptr<Game> CreateGame(const Scene& scene, SessionContext& context) override
    {
        return std::make_unique<forge::Twinforge>(arcade::Settings(scene, "forge"), context.Seed());
    }
};
}  // namespace
extern "C" GameModule* Make_keke_twinforge_example()
{
    return std::make_unique<TwinforgeModule>().release();
}

}  // namespace keke
