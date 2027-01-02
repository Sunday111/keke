#include <keke_example_support/canvas.hpp>
#include <keke_example_support/settings.hpp>
#include <keke_module/module.hpp>
#include <random>

namespace keke
{
namespace
{
constexpr float flightX = 312, floorY = 668, radius = 15, halfWidth = 42;
constexpr Color ink{.055f, .059f, .16f, 1}, cream{1, .94f, .73f, 1}, gold{1, .68f, .28f, 1};
struct Arch
{
    float x, mid;
    bool passed{};
};

class Emberwing final : public Game
{
public:
    Emberwing(const arcade::Settings& settings, std::uint64_t seed)
        : initial(static_cast<std::uint32_t>(seed ^ (seed >> 32))),
          gravity(settings.Get<float>("gravity", .15f, .65f)),
          lift(settings.Get<float>("lift", 4, 10)),
          gap(settings.Get<float>("gap", 150, 350)),
          scroll(settings.Get<float>("scroll", 2, 8)),
          target(settings.Get<int>("target", 0, 10000))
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
        if (state.outcome != Outcome::Running) return;
        if (input.Pressed(Key::E) && started) paused = !paused;
        if (paused) return;
        ++time;
        bool flap =
            input.Pressed(Key::Space) || input.Pressed(Key::Mouse) || input.Pressed(Key::Up) || input.Pressed(Key::W);
        if (flap)
        {
            started = true;
            speed = -lift;
        }
        if (!started) return;
        speed = std::min(11.f, speed + gravity);
        y += speed;
        if (y < radius || y > floorY - radius)
        {
            y = std::clamp(y, radius, floorY - radius);
            state.outcome = Outcome::Lost;
            state.message = "Out of sky";
            return;
        }
        float step = scroll + std::min(2.f, static_cast<float>(state.score) * .1f);
        distance = std::fmod(distance + step, 36000.f);
        for (auto& arch : arches)
        {
            arch.x -= step;
            const auto dx = std::max(0.f, std::abs(arch.x - flightX) - halfWidth);
            const auto dy = std::max(0.f, gap * .5f - std::abs(arch.mid - y));
            if (dx * dx + dy * dy < radius * radius)
            {
                state.outcome = Outcome::Lost;
                state.message = "Crystal hit";
                return;
            }
            if (!arch.passed && arch.x + halfWidth + radius < flightX)
            {
                arch.passed = true;
                ++state.score;
                best = std::max(best, state.score);
                if (state.score == target)
                {
                    state.outcome = Outcome::Won;
                    state.message = "Pass cleared";
                    return;
                }
            }
            if (arch.x < -60)
            {
                arch = {.x = arch.x + 4 * spacing, .mid = NextHeight()};
            }
        }
    }
    [[nodiscard]] Status Inspect() const override
    {
        if (state.outcome != Outcome::Running) return state;
        return {
            .outcome = Outcome::Running,
            .score = state.score,
            .message = paused    ? "Paused"
                       : started ? "Flying"
                                 : "Ready"};
    }
    void Draw(Frame& frame) const override;

private:
    float NextHeight()
    {
        last = std::clamp(last + static_cast<float>(random() % 241) - 120.f, 220.f, 450.f);
        return last;
    }
    void Reset()
    {
        random.seed(initial);
        y = 340;
        speed = 0;
        time = 0;
        distance = 0;
        last = 320;
        started = false;
        paused = false;
        state = {};
        float x = 790;
        for (auto& arch : arches)
        {
            arch = {.x = x, .mid = &arch == &arches.front() ? last : NextHeight()};
            x += spacing;
        }
    }
    static constexpr float spacing = 375;
    std::uint32_t initial;
    float gravity, lift, gap, scroll;
    int target, best{};
    std::mt19937 random;
    std::array<Arch, 4> arches{};
    float y{}, speed{}, distance{}, last{};
    std::uint64_t time{};
    bool started{}, paused{};
    Status state;
};

void Sky(const arcade::Canvas& c, float distance)
{
    for (int i = 0; i < 60; ++i)
    {
        float t = static_cast<float>(i) / 60;
        c.Rect(
            {640, 6 + static_cast<float>(i) * 12},
            {1280, 12},
            {.076f + .87f * t * t, .085f + .42f * t, .24f + .42f * t, 1});
    }
    for (int i = 0; i < 85; ++i)
    {
        const auto x = static_cast<float>((i * 337 + 190) % 1280);
        const auto y = static_cast<float>((i * i * 79 + 53) % 396);
        c.Rect({x, y}, {3, 3}, cream);
        if (i % 7 == 0)
        {
            c.Rect({x, y}, {10, 2}, cream);
            c.Rect({x, y}, {2, 10}, cream);
        }
    }
    for (int r : {93, 78, 66})
    {
        const auto radiusPx = static_cast<float>(r);
        for (int offset = 3; static_cast<float>(offset) < 2 * radiusPx; offset += 6)
        {
            const float h = static_cast<float>(offset) - radiusPx;
            float w = std::sqrt(radiusPx * radiusPx - h * h);
            c.Rect({1000, 183 + h}, {2 * w, 6}, r == 66 ? cream : Color{1, .78f, .48f, .1f});
        }
    }
    for (int i = 0; i < 12; ++i)
    {
        float x = std::fmod(1500 + static_cast<float>(i * 379) - std::fmod(distance * .125f, 1500.f), 1500.f) - 100;
        auto y = static_cast<float>(160 + i * 57 % 280);
        c.Rect({x, y}, {138, 8}, {1, .71f, .75f, .42f});
        c.Rect({x - 23, y - 9}, {60, 10}, {1, .71f, .75f, .42f});
    }
    for (int layer = 0; layer < 2; ++layer)
    {
        const auto shift = distance * (layer == 0 ? .25f : .5f);
        for (int i = 0; i < 180; ++i)
        {
            const auto n = static_cast<float>(i);
            float x = std::fmod(1800 + n * 10 - std::fmod(shift, 1800.f), 1800.f) - 5;
            if (x > 1285) continue;
            float peak = std::abs(std::fmod(n, 45.f) - 22.5f);
            float top = (layer == 0 ? 349.f : 447.f) + peak * 7.f + std::sin(n * .349066f) * 26.f;
            c.Rect(
                {x, (top + 700) / 2},
                {10, 700 - top},
                layer == 0 ? Color{.29f, .24f, .47f, 1} : Color{.15f, .16f, .34f, 1});
            if (layer == 0 && peak < 5) c.Rect({x, top + 8}, {10, 16}, {.96f, .69f, .73f, 1});
        }
    }
    for (int i = 0; i < 45; ++i)
    {
        float x = std::fmod(1440 + static_cast<float>(i * 32) - std::fmod(distance * .8f, 1440.f), 1440.f) - 50;
        auto y = static_cast<float>(552 + i * 59 % 83);
        for (int j = 0; j < 6; ++j)
        {
            c.Rect({x, y + static_cast<float>(j * 12)}, {static_cast<float>(8 + j * 9), 14}, ink);
        }
        c.Rect({x, (y + 728) / 2}, {10, 728 - y}, ink);
    }
}

void Crystal(const arcade::Canvas& c, float x, float end, float sign)
{
    const float edge = sign < 0 ? 0 : floorY;
    float h = std::abs(end - edge);
    float middle = (edge + end) * .5f;
    c.Rect({x, middle}, {84, h}, ink);
    c.Rect({x - 8, middle}, {54, h}, {.055f, .31f, .38f, 1});
    c.Rect({x - 20, middle}, {20, h}, {.09f, .53f, .55f, 1});
    c.Rect({x - 28, middle}, {5, h}, {.44f, .90f, .81f, 1});
    c.Rect({x + 26, middle}, {11, h}, {.09f, .20f, .31f, 1});
    for (int offset = 76; static_cast<float>(offset) < h - 12; offset += 68)
    {
        const auto d = static_cast<float>(offset);
        c.Rect({x, end + sign * d}, {81, 7}, ink);
        c.Rect({x - 18, end + sign * (d + 6)}, {34, 4}, {.24f, .79f, .72f, 1});
    }
    c.Rect({x, end + sign * 22}, {84, 44}, ink);
    c.Rect({x, end + sign * 9}, {76, 8}, gold);
    c.Rect({x, end + sign * 23}, {64, 7}, {.99f, .35f, .25f, 1});
    c.Rect({x, end + sign * 29}, {26, 26}, ink, .785f);
    c.Rect({x, end + sign * 29}, {16, 16}, cream, .785f);
}

void Emberwing::Draw(Frame& frame) const
{
    arcade::Canvas c{frame};
    Sky(c, distance);
    for (auto& arch : arches)
    {
        if (arch.x < 1330)
        {
            Crystal(c, arch.x, arch.mid - gap * .5f, -1);
            Crystal(c, arch.x, arch.mid + gap * .5f, 1);
        }
    }
    c.Rect({640, 694}, {1280, 52}, ink);
    c.Rect({640, 670}, {1280, 4}, gold);
    const float ground_offset = std::fmod(distance, 24.f);
    for (int offset = 12; static_cast<float>(offset) - ground_offset < 1292; offset += 24)
    {
        c.Rect({static_cast<float>(offset) - ground_offset, 677}, {13, 4}, {.96f, .35f, .21f, 1});
    }
    float t = static_cast<float>(time % 120) / 120.f * 6.2831853f;
    V2 bird{flightX, started ? y : y + std::sin(t) * 9};
    for (int i = 0; i < 7; ++i)
    {
        auto n = static_cast<float>(i);
        c.Rect(bird + V2{-32 - 12 * n, std::sin(4 * t + n) * 6 - speed * n * .45f}, {8 - n, 8 - n}, gold, .785f);
    }
    auto block = [&](V2 offset, V2 size, Color color)
    {
        c.Rect(bird + offset, size, color);
    };
    block({-22, -1}, {26, 9}, ink);
    block({-23, -2}, {18, 5}, gold);
    block({0, 0}, {44, 24}, ink);
    block({0, 0}, {32, 36}, ink);
    block({0, 0}, {37, 18}, {1, .29f, .12f, 1});
    block({0, -2}, {26, 26}, {1, .41f, .12f, 1});
    block({4, 9}, {20, 10}, cream);
    block({19, 2}, {14, 7}, gold);
    block({9, -5}, {8, 9}, ink);
    block({10, -7}, {3, 3}, cream);
    float wing = started ? std::clamp(speed * 1.6f, -10.f, 7.f) : std::sin(t * 4) * 8;
    block({-13, wing}, {22, 15}, ink);
    block({-13, wing - 1}, {16, 10}, gold);
    block({-16, wing - 4}, {10, 4}, cream);
    c.Rect({186, 47}, {320, 54}, ink);
    c.Text({186, 36}, "GATES " + std::to_string(state.score) + "  BEST " + std::to_string(best), 3, cream);
    if (!started || paused || state.outcome != Outcome::Running)
    {
        auto title = !started ? "EMBERWING" : paused ? "PAUSED" : state.outcome == Outcome::Won ? "CLEAR" : "GROUNDED";
        c.Text({401, 152}, title, 10, ink);
        c.Text({397, 145}, title, 10, gold);
        c.Text({397, 139}, title, 10, cream);
        c.Rect({397, 481}, {560, 72}, ink);
        c.Text({397, 468}, !started ? "SPACE OR TAP TO FLY" : paused ? "E TO RESUME" : "R TO RESTART", 4, cream);
    }
    c.Text({640, 691}, "SPACE OR CLICK TO FLAP     E PAUSE     R RESET", 3, cream);
}
}  // namespace
namespace
{
class EmberwingModule final : public GameModule
{
public:
    static constexpr auto ReflectType()
    {
        return refl::StaticClassTypeInfo<EmberwingModule>(
            "EmberwingModule",
            TypeId::Create("83701184-C598-49EB-9239-D0BAF6F2E75A"));
    }
    [[nodiscard]] TypeId GetTypeId() const noexcept override { return TypeIdOf<EmberwingModule>(); }
    std::unique_ptr<Game> CreateGame(const Scene& scene, SessionContext& context) override
    {
        return std::make_unique<Emberwing>(arcade::Settings(scene, "flight"), context.Seed());
    }
};
}  // namespace
extern "C" GameModule* Make_keke_emberwing_example()
{
    return std::make_unique<EmberwingModule>().release();
}

}  // namespace keke
