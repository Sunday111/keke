#include <deque>
#include <keke_example_support/canvas.hpp>
#include <keke_example_support/mode.hpp>
#include <keke_module/module.hpp>
#include <random>

namespace keke
{
namespace
{
struct Cell
{
    int x, y;
    bool operator==(const Cell&) const = default;
};
constexpr Cell east{.x = 1, .y = 0};
struct Palette
{
    Color black, shade, dim, light, bright, fruit;
    std::string_view name;
};
constexpr std::array<Palette, 3> themes{
    {{.black = {.008f, .053f, .054f, 1},
      .shade = {.025f, .112f, .10f, 1},
      .dim = {.074f, .26f, .19f, 1},
      .light = {.25f, .76f, .41f, 1},
      .bright = {.77f, 1, .53f, 1},
      .fruit = {1, .37f, .28f, 1},
      .name = "PHOSPHOR"},
     {.black = {.073f, .035f, .012f, 1},
      .shade = {.15f, .068f, .016f, 1},
      .dim = {.34f, .15f, .038f, 1},
      .light = {.97f, .52f, .09f, 1},
      .bright = {1, .85f, .43f, 1},
      .fruit = {.32f, .94f, .87f, 1},
      .name = "AMBER"},
     {.black = {.022f, .039f, .112f, 1},
      .shade = {.046f, .091f, .20f, 1},
      .dim = {.12f, .22f, .4f, 1},
      .light = {.21f, .68f, .96f, 1},
      .bright = {.73f, .97f, 1, 1},
      .fruit = {1, .36f, .72f, 1},
      .name = "ICE"}}};

struct Grid
{
    int columns, rows;
    float pitch;
    [[nodiscard]] V2 Pixel(Cell cell) const
    {
        return V2{640, 360} +
               V2{static_cast<float>(cell.x - columns / 2), static_cast<float>(cell.y - rows / 2)} * pitch;
    }
    [[nodiscard]] bool Contains(Cell c) const { return c.x >= 0 && c.x < columns && c.y >= 0 && c.y < rows; }
    [[nodiscard]] std::size_t Index(Cell c) const { return static_cast<std::size_t>(c.y * columns + c.x); }
    [[nodiscard]] std::string Size() const { return std::to_string(columns) + "X" + std::to_string(rows); }
};
constexpr std::array grids{
    Grid{.columns = 19, .rows = 11, .pitch = 50},
    Grid{.columns = 29, .rows = 15, .pitch = 36},
    Grid{.columns = 43, .rows = 23, .pitch = 24}};

struct Rider
{
    std::deque<Cell> body, turns;
    Cell heading{};
    int score{};
    void Start(Cell head, int sign)
    {
        body.clear();
        turns.clear();
        score = 0;
        heading = {.x = sign, .y = 0};
        for (int i = 0; i < 5; ++i) body.push_back({.x = head.x - i * sign, .y = head.y});
        for (int i = 1; i <= 2; ++i) body.push_back({.x = head.x - 4 * sign, .y = head.y + i * sign});
        body.push_back({.x = head.x - 3 * sign, .y = head.y + 2 * sign});
    }
    void Turn(Cell direction)
    {
        Cell last = turns.empty() ? heading : turns.back();
        if (direction.x * last.x + direction.y * last.y == 0 && turns.size() < 2) turns.push_back(direction);
    }
    Cell Next()
    {
        if (!turns.empty())
        {
            heading = turns.front();
            turns.pop_front();
        }
        return {.x = body.front().x + heading.x, .y = body.front().y + heading.y};
    }
};

struct AppleBurst
{
    static constexpr int duration = 26;
    Cell cell{};
    int age = duration;

    void Draw(const arcade::Canvas& canvas, const Grid& grid, const Palette& palette) const
    {
        if (age >= duration) return;
        const auto origin = grid.Pixel(cell);
        const float t = static_cast<float>(age) / duration;
        const float fade = 1.f - t;
        for (int i = 0; i < 16; ++i)
        {
            float angle = static_cast<float>(i) * .39269908f + .19f;
            V2 dir{std::cos(angle), std::sin(angle)};
            float range = i % 2 == 0 ? 2.1f : 1.4f;
            const auto offset = dir * (.49f + range * t * (2.f - t)) + V2{0, .8f * t * t};
            const auto point = origin + offset * grid.pitch;
            const auto edge = grid.Pixel({.x = 0, .y = 0}) - V2{grid.pitch, grid.pitch} * .4f;
            if (point.x() < edge.x() || point.x() > 1280 - edge.x() || point.y() < edge.y() ||
                point.y() > 720 - edge.y())
            {
                continue;
            }
            auto tint = i % 3 == 0 ? palette.bright : palette.fruit;
            tint[3] = std::min(1.f, fade * 2.f);
            float pixel = std::ceil(6.f * fade);
            canvas.Rect(point, {pixel, pixel}, tint);
            if (i % 3 == 0)
            {
                canvas.Rect(point, {pixel * 2.4f, 2}, tint);
                canvas.Rect(point, {2, pixel * 2.4f}, tint);
            }
            else if (t < .65f)
            {
                canvas.Rect(point - dir * 9.f, {pixel * .5f, pixel * .5f}, tint);
            }
        }
    }
};

class Snake final : public Game
{
public:
    Snake(const arcade::Settings& settings, std::uint64_t seed)
        : initial(static_cast<std::uint32_t>(seed ^ (seed >> 32))),
          theme(settings.Get<std::size_t>("palette", 1, 3) - 1),
          grid(settings.Get<std::size_t>("grid", 1, 3) - 1),
          mode(arcade::InitialMode(settings)),
          scanlines(settings.Get<bool>("scanlines", false, true)),
          interval(settings.Get<int>("step_ticks", 3, 30)),
          target(settings.Get<int>("target", 0, 1024))
    {
        Reset();
    }

    void Tick(const Input& input) override
    {
        if (input.Pressed(Key::One)) theme = 0;
        if (input.Pressed(Key::Two)) theme = 1;
        if (input.Pressed(Key::Three)) theme = 2;
        if (input.Pressed(Key::R))
        {
            Reset();
            return;
        }
        if (!paused && burst.age < AppleBurst::duration) ++burst.age;
        if (state.outcome != Outcome::Running) return;
        if (!started)
        {
            if (input.Pressed(Key::M))
            {
                mode = arcade::Next(mode);
                Reset();
            }
            if (input.Pressed(Key::G))
            {
                grid = (grid + 1) % grids.size();
                Reset();
            }
            if (!input.Pressed(Key::Space) && !input.Pressed(Key::Mouse)) return;
            started = true;
        }
        if (input.Pressed(Key::E)) paused = !paused;
        if (paused) return;
        ++time;
        auto steer = [&](Rider& rider, Key up, Key down, Key left, Key right)
        {
            if (input.Pressed(up)) rider.Turn({.x = 0, .y = -1});
            if (input.Pressed(down)) rider.Turn({.x = 0, .y = 1});
            if (input.Pressed(left)) rider.Turn({.x = -1, .y = 0});
            if (input.Pressed(right)) rider.Turn(east);
        };
        steer(riders[0], Key::W, Key::S, Key::A, Key::D);
        if (mode != arcade::Mode::Computer) steer(riders[Count() - 1], Key::Up, Key::Down, Key::Left, Key::Right);
        if (!Countdown().empty()) return;
        if (++counter < Period()) return;
        counter = 0;
        if (mode == arcade::Mode::Computer) riders[1].Turn(ComputerTurn());
        Move();
    }

    [[nodiscard]] Status Inspect() const override
    {
        if (state.outcome != Outcome::Running) return state;
        if (paused) return {.outcome = Outcome::Running, .score = state.score, .message = "Paused"};
        if (auto digit = Countdown(); !digit.empty())
        {
            return {.outcome = Outcome::Running, .score = state.score, .message = std::string(digit)};
        }
        return {
            .outcome = Outcome::Running,
            .score = state.score,
            .message = started ? "Moving"
                               : (Count() == 1                     ? "Solo "
                                  : mode == arcade::Mode::Computer ? "CPU "
                                                                   : "Duel ") +
                                     board.Size()};
    }

    void Draw(Frame& frame) const override;

private:
    [[nodiscard]] std::size_t Count() const { return mode == arcade::Mode::Solo ? 1 : 2; }

    [[nodiscard]] Cell ComputerTurn() const
    {
        constexpr std::array directions{east, Cell{.x = 0, .y = -1}, Cell{.x = 0, .y = 1}, Cell{.x = -1, .y = 0}};
        constexpr auto capacity = grids.back().columns * grids.back().rows;
        const auto& computer = riders[1];
        auto rival = riders[0].body.front();
        auto choice = computer.heading;
        int bestScore = -1000000;
        for (auto turn : directions)
        {
            const Cell first{.x = computer.body.front().x + turn.x, .y = computer.body.front().y + turn.y};
            if (!board.Contains(first) || (occupied[board.Index(first)] && first != computer.body.back())) continue;
            std::array<Cell, capacity> queue{};
            std::array<int, capacity> distance{};
            queue[0] = first;
            distance[board.Index(first)] = 1;
            std::size_t end = 1;
            for (std::size_t i = 0; i < end; ++i)
            {
                auto current = queue[i];
                for (auto step : directions)
                {
                    Cell cell{.x = current.x + step.x, .y = current.y + step.y};
                    if (!board.Contains(cell)) continue;
                    auto index = board.Index(cell);
                    if (occupied[index] || distance[index]) continue;
                    distance[index] = distance[board.Index(current)] + 1;
                    queue[end++] = cell;
                }
            }
            int path = distance[board.Index(apple)];
            int score = path ? 2000 - path * 10 : 0;
            if (end < computer.body.size()) score -= 5000;
            if (std::abs(first.x - rival.x) + std::abs(first.y - rival.y) == 1) score -= 10000;
            if (turn == computer.heading) ++score;
            if (score > bestScore)
            {
                bestScore = score;
                choice = turn;
            }
        }
        return choice;
    }

    [[nodiscard]] std::string_view Countdown() const
    {
        constexpr std::uint64_t ticksPerSecond = 60;
        constexpr std::string_view digits = "321";
        if (Count() != 2 || time == 0 || time > digits.size() * ticksPerSecond) return {};
        return digits.substr((time - 1) / ticksPerSecond, 1);
    }

    [[nodiscard]] int Period() const
    {
        const int leader = Count() == 1 ? riders[0].score : std::max(riders[0].score, riders[1].score);
        return interval - std::min(interval / 3, leader / 10);
    }
    void Reset()
    {
        board = grids[grid];
        occupied.assign(static_cast<std::size_t>(board.columns * board.rows), false);
        apple = {.x = board.columns / 2, .y = board.rows / 2};
        auto offset = std::min(5, board.columns / 2 - 4);
        for (std::size_t i = 0; i < Count(); ++i)
        {
            int sign = i == 0 ? 1 : -1;
            riders[i].Start({.x = apple.x - offset * sign, .y = apple.y}, sign);
            for (Cell c : riders[i].body) occupied[board.Index(c)] = true;
        }
        state = {};
        started = false;
        paused = false;
        counter = 0;
        time = 0;
        burst = {};
        random.seed(initial);
    }
    void Move()
    {
        std::array<Cell, 2> next{};
        for (std::size_t i = 0; i < Count(); ++i)
        {
            next[i] = riders[i].Next();
            if (next[i] != apple) occupied[board.Index(riders[i].body.back())] = false;
        }
        auto crashed = [&](Cell c)
        {
            return !board.Contains(c) || occupied[board.Index(c)];
        };
        const bool clash = Count() == 2 && next[0] == next[1];
        const bool first = clash || crashed(next[0]);
        const bool second = clash || (Count() == 2 && crashed(next[1]));
        if (first || second)
        {
            state.outcome = first && second ? Outcome::Draw : first ? Outcome::Lost : Outcome::Won;
            if (Count() == 1)
            {
                state.message = board.Contains(next[0]) ? "Tail hit" : "Wall hit";
            }
            else
            {
                state.message = first && second ? "Draw" : first ? "P2 wins" : "P1 wins";
            }
            return;
        }
        bool ate = false;
        for (std::size_t i = 0; i < Count(); ++i)
        {
            auto& rider = riders[i];
            rider.body.push_front(next[i]);
            occupied[board.Index(next[i])] = true;
            if (next[i] != apple)
            {
                rider.body.pop_back();
                continue;
            }
            ate = true;
            burst = {.cell = apple, .age = 0};
            ++rider.score;
            ++state.score;
            best = std::max(best, rider.score);
            if (rider.score == target)
            {
                state.outcome = i == 0 ? Outcome::Won : Outcome::Lost;
                state.message = Count() == 1 ? "Target met" : i == 0 ? "P1 wins" : "P2 wins";
            }
        }
        if (!ate || state.outcome != Outcome::Running) return;
        auto remaining = occupied.size() - riders[0].body.size() - (Count() == 2 ? riders[1].body.size() : 0);
        if (!remaining)
        {
            state.outcome = Outcome::Won;
            state.message = "Board cleared";
            if (Count() == 2)
            {
                state.outcome = riders[0].score == riders[1].score  ? Outcome::Draw
                                : riders[0].score > riders[1].score ? Outcome::Won
                                                                    : Outcome::Lost;
                state.message = riders[0].score == riders[1].score ? "Draw"
                                : state.outcome == Outcome::Won    ? "P1 wins"
                                                                   : "P2 wins";
            }
            return;
        }
        auto rank = random() % remaining;
        for (int y = 0; y < board.rows; ++y)
        {
            for (int x = 0; x < board.columns; ++x)
            {
                if (!occupied[board.Index({.x = x, .y = y})] && rank-- == 0)
                {
                    apple = {.x = x, .y = y};
                    return;
                }
            }
        }
    }
    std::uint32_t initial;
    std::size_t theme, grid;
    arcade::Mode mode;
    bool scanlines;
    int interval, target;
    Grid board{};
    std::mt19937 random;
    std::vector<bool> occupied;
    std::array<Rider, 2> riders;
    Cell apple{};
    AppleBurst burst;
    Status state;
    bool started{}, paused{};
    int counter{}, best{};
    std::uint64_t time{};
};

void Snake::Draw(Frame& frame) const
{
    const bool cpu = mode == arcade::Mode::Computer;
    arcade::Canvas c{frame};
    auto& p = themes[theme];
    c.Rect({640, 360}, {1280, 720}, p.black);
    const auto pitch = board.pitch;
    const float scale = pitch / 36.f;
    const auto size = V2{static_cast<float>(board.columns), static_cast<float>(board.rows)} * pitch;
    c.Rect({640, 360}, size + V2{24, 24}, p.light);
    c.Rect({640, 360}, size + V2{16, 16}, p.black);
    c.Rect({640, 360}, size + V2{8, 8}, p.dim);
    c.Rect({640, 360}, size, p.shade);
    for (int x = 1; x < board.columns; ++x)
    {
        frame.VerticalLine(board.Pixel({.x = x, .y = board.rows / 2}) - V2{pitch * .5f, 0}, size.y(), p.black);
    }
    for (int y = 1; y < board.rows; ++y)
    {
        frame.HorizontalLine(board.Pixel({.x = board.columns / 2, .y = y}) - V2{0, pitch * .5f}, size.x(), p.black);
    }
    for (float x : {55.f, 1225.f})
    {
        for (int j = 0; j < 15; ++j)
        {
            c.Rect({x, 108 + 36.f * static_cast<float>(j)}, {28, 12}, j < 15 - Period() ? p.light : p.dim);
        }
    }
    c.Text({224, 18}, "SNAKE", 6, p.bright);
    c.Text({518, 30}, (Count() == 1 ? "SCORE " : "P1 ") + std::to_string(riders[0].score), 3, p.light);
    c.Text(
        {780, 30},
        Count() == 1 ? "BEST " + std::to_string(best) : (cpu ? "CPU " : "P2 ") + std::to_string(riders[1].score),
        3,
        Count() == 1 ? p.bright : p.fruit);
    c.Text({1056, 30}, p.name, 3, p.light);
    if (!occupied[board.Index(apple)])
    {
        auto a = board.Pixel(apple);
        c.Rect(a, V2{36, 36} * scale, p.black);
        c.Rect(a + V2{0, 3} * scale, V2{24, 14} * scale, p.fruit);
        c.Rect(a + V2{0, 3} * scale, V2{16, 22} * scale, p.fruit);
        c.Rect(a + V2{4, -11} * scale, V2{10, 5} * scale, p.bright);
        c.Rect(a + V2{-5, -1} * scale, V2{5, 5} * scale, p.bright);
    }
    for (std::size_t i = 0; i < Count(); ++i)
    {
        const auto& rider = riders[i];
        Color tint = i == 0 ? p.light : p.fruit;
        auto prev = board.Pixel(rider.body.front());
        for (auto cell : rider.body)
        {
            auto pos = board.Pixel(cell);
            c.Rect((prev + pos) * .5f, V2{20, 20} * scale, tint);
            c.Rect(pos, V2{32, 24} * scale, tint);
            c.Rect(pos, V2{24, 32} * scale, tint);
            c.Rect(pos, V2{20, 20} * scale, p.black);
            c.Rect(pos, V2{12, 12} * scale, tint);
            c.Rect(pos - V2{6, 8} * scale, V2{8, 4} * scale, p.bright);
            prev = pos;
        }
        auto h = board.Pixel(rider.body.front());
        V2 forward{static_cast<float>(rider.heading.x), static_cast<float>(rider.heading.y)};
        V2 side{forward.y(), -forward.x()};
        c.Rect(h, V2{34, 26} * scale, i == 0 ? p.bright : tint);
        c.Rect(h, V2{26, 34} * scale, i == 0 ? p.bright : tint);
        for (float sign : {-1.f, 1.f})
        {
            c.Rect(h + (forward * 5.f + side * (sign * 8.f)) * scale, V2{6, 6} * scale, p.black);
        }
        if (time % 48 < 24) c.Rect(h + forward * (20.f * scale), V2{7, 7} * scale, p.fruit);
    }
    burst.Draw(c, board, p);
    if (auto digit = Countdown(); !digit.empty() && !paused)
    {
        c.Rect({640, 198}, {136, 136}, p.dim);
        c.Rect({640, 198}, {128, 128}, p.black);
        c.Text({640, 149}, digit, 14, p.bright);
        c.Text({640, 510}, (cpu ? "P1 WASD    CPU RIVAL" : "P1 WASD    P2 ARROWS"), 3, p.light);
    }
    else if (!started || paused || state.outcome != Outcome::Running)
    {
        const auto title = !started                         ? "PRESS SPACE"
                           : paused                         ? "PAUSED"
                           : state.outcome == Outcome::Draw ? "DRAW"
                           : Count() == 2 ? (state.outcome == Outcome::Won ? "P1 WINS" : (cpu ? "CPU WINS" : "P2 WINS"))
                           : state.outcome == Outcome::Won ? "YOU WIN"
                                                           : "GAME OVER";
        c.Rect({640, 198}, {494, 96}, p.dim);
        c.Rect({640, 198}, {486, 88}, p.black);
        c.Text({640, 177}, title, 6, p.bright);
        if (!started)
        {
            c.Text(
                {640, 510},
                std::string("M MODE  ") +
                    (Count() == 1 ? "SOLO"
                     : cpu        ? "CPU"
                                  : "DUEL") +
                    "     G GRID  " + board.Size(),
                3,
                p.bright);
            c.Text(
                {640, 564},
                Count() == 1 ? "EAT THE FRUIT   AVOID THE WALLS"
                             : (cpu ? "P1 WASD    CPU RIVAL" : "P1 WASD    P2 ARROWS"),
                2,
                p.light);
        }
        else
        {
            c.Text({640, 510}, paused ? "E TO RESUME" : "R TO RESTART", 3, p.light);
        }
    }
    c.Text(
        {640, 670},
        Count() == 1 ? "ARROWS OR WASD   E PAUSE   R RESET   1 2 3 PALETTE"
        : cpu        ? "WASD VS CPU   E PAUSE   R RESET   1 2 3 PALETTE"
                     : "WASD VS ARROWS   E PAUSE   R RESET   1 2 3 PALETTE",
        3,
        p.light);
    if (scanlines)
    {
        for (int y = 0; y < 720; y += 4) c.Rect({640, static_cast<float>(y) + .5f}, {1280, 1}, {0, 0, 0, .17f});
    }
}
}  // namespace
namespace
{
class SnakeModule final : public GameModule
{
public:
    static constexpr auto ReflectType()
    {
        return refl::StaticClassTypeInfo<SnakeModule>(
            "SnakeModule",
            TypeId::Create("EF55B963-64D9-4245-9322-B2DAE1265339"));
    }
    [[nodiscard]] TypeId GetTypeId() const noexcept override { return TypeIdOf<SnakeModule>(); }
    std::unique_ptr<Game> CreateGame(const Scene& scene, SessionContext& context) override
    {
        return std::make_unique<Snake>(arcade::Settings(scene, "board"), context.Seed());
    }
};
}  // namespace
extern "C" GameModule* Make_keke_snake_example()
{
    return std::make_unique<SnakeModule>().release();
}

}  // namespace keke
