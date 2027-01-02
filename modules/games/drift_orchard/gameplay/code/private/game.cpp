#include <keke_module/module.hpp>
#include <keke_spatial_2d/spatial.hpp>
#include <random>
#include <utility>

#include "art.hpp"

namespace keke::orchard
{
namespace
{
float Property(const Object& item, const std::string& name, float fallback, float low, float high)
{
    auto value = item.properties.find(name);
    if (value == item.properties.end()) return fallback;
    if (value->second < low || value->second > high)
    {
        throw std::invalid_argument(
            item.name + "." + name + " must be in [" + std::to_string(low) + ", " + std::to_string(high) + "]");
    }
    return value->second;
}

V2 Position(const GameObject& object)
{
    return object.GetComponent<Transform2D>().WorldPosition();
}

struct Session
{
    World world;
    std::map<std::string, GameObject*, std::less<>> objects;
    Round* round{};
    GameObject* basket{};
    GameObject* ring{};
    std::vector<Seed*> seeds;
    std::vector<Thorn*> thorns;

    Session(const Scene& scene, std::uint64_t seed, GameMode mode = GameMode::Play)
    {
        std::mt19937 random(static_cast<std::uint32_t>(seed ^ (seed >> 32)));
        auto jitter = [&]()
        {
            return static_cast<float>(random() % 2001) * .001f - 1.f;
        };

        for (const auto& item : scene.objects)
        {
            auto& object = world.CreateObject(item.name);
            objects.emplace(item.id, &object);
            object.SetEnabled(item.enabled);
            auto& transform = object.AddComponent<Transform2D>();
            transform.SetLocalPose(item.position, item.rotation, item.scale);
            if (item.id == "orchard")
            {
                round = &object.AddComponent<Round>();
                round->target = static_cast<int>(Property(item, "target", 12, 1, 1000));
                round->recovery_ticks = static_cast<unsigned>(Property(item, "invulnerability_ticks", 90, 1, 3600));
            }
            else if (item.id == "player")
            {
                basket = &object;
                object.AddComponent<Pilot>().speed = item.speed;
                auto& magnet = object.AddComponent<Magnet>();
                magnet.strength = Property(item, "strength", 18, 0, 100);
                magnet.radius = Property(item, "radius", 1.2f, .1f, 8);
            }
            else if (item.id == "ring")
            {
                ring = &object;
            }
            else if (item.id.starts_with("seed_"))
            {
                auto& fruit = object.AddComponent<Seed>();
                fruit.polarity = Property(item, "moon", 0, 0, 1) > .5f ? Polarity::Moon : Polarity::Sun;
                const auto scatter = Property(item, "scatter", 0, 0, 3);
                transform.TranslateLocal(V2{jitter(), jitter()} * scatter);
                fruit.drift = V2{jitter(), jitter()} * .12f;
                seeds.push_back(&fruit);
            }
            else if (item.id.starts_with("thorn_"))
            {
                auto& thorn = object.AddComponent<Thorn>();
                thorn.phase = jitter() * 3.14f;
                thorn.origin = transform.LocalPosition();
                thorns.push_back(&thorn);
            }
        }
        if (!basket || !round) throw std::invalid_argument("Drift Orchard requires 'player' and 'orchard' objects");
        for (const auto& item : scene.objects)
        {
            if (!item.parent.empty()) objects.at(item.id)->Reparent(objects.at(item.parent), ReparentPolicy::KeepLocal);
        }
        if (auto* parent = basket->Parent();
            parent && !parent->GetComponent<Transform2D>().WorldFrame().Axes().TryInverse())
        {
            throw std::invalid_argument("Player requires an invertible parent transform");
        }
        for (auto* fruit : seeds)
        {
            auto& pose = fruit->Owner().GetComponent<Transform2D>();
            fruit->anchor = ClampPosition(pose.WorldPosition());
            pose.TranslateWorld(fruit->anchor - pose.WorldPosition());
        }
        if (mode == GameMode::Preview)
        {
            world.PreparePreview();
        }
        else
        {
            world.Start();
        }
    }

    void Tick(const Input& input)
    {
        if (round->outcome != Outcome::Running || !round->IsActive()) return;
        if (round->recovery) --round->recovery;
        auto previous = Position(*basket);
        if (basket->IsActive()) basket->GetComponent<Pilot>().Read(input);
        world.Tick();
        const auto now = Position(*basket);
        const auto& field = basket->GetComponent<Magnet>();
        if (basket->IsActive())
        {
            for (auto* thorn : thorns)
            {
                if (!thorn->IsActive()) continue;
                const auto p = Position(thorn->Owner());
                if (SweptContact(previous - thorn->previous, now - p, .52f)) round->Hit();
            }
            for (auto* seed : seeds)
            {
                if (!seed->IsActive() || seed->collected || round->collected >= round->target || !round->shields)
                {
                    continue;
                }
                const auto from = Position(seed->Owner()) - previous;
                seed->Move(now, field);
                if (seed->polarity == field.polarity && SweptContact(from, Position(seed->Owner()) - now, .45f))
                {
                    seed->collected = true;
                    ++round->collected;
                }
            }
        }
        ++round->elapsed;
        if (round->collected >= round->target)
        {
            round->outcome = Outcome::Won;
        }
        else if (!round->shields || round->elapsed == kRoundTicks)
        {
            round->outcome = Outcome::Lost;
        }
    }

    void Draw(Frame& frame) const
    {
        Painter paint{.frame = frame, .time = static_cast<float>(round->elapsed) / 60.f};
        paint.Floor();
        for (auto* seed : seeds)
        {
            if (seed->IsActive() && !seed->collected) paint.Fruit(Screen(Position(seed->Owner())), *seed);
        }
        for (auto* thorn : thorns)
        {
            if (thorn->IsActive()) paint.Mine(Screen(Position(thorn->Owner())));
        }
        const auto& field = basket->GetComponent<Magnet>();
        if (basket->IsActive())
        {
            if (ring && ring->IsActive()) paint.Ring(Screen(Position(*ring)), field.polarity, field.radius);
            paint.Basket(Screen(Position(*basket)), field.polarity, round->recovery);
        }
        paint.Hud(*round, field.polarity);
    }
};

class Orchard final : public Game
{
public:
    Orchard(Scene scene, std::uint64_t seed, GameMode mode)
        : scene_(std::move(scene)),
          seed_(seed),
          session_(std::make_unique<Session>(scene_, seed_, mode))
    {
    }
    void Tick(const Input& input) override
    {
        if (input.Pressed(Key::R))
        {
            session_ = std::make_unique<Session>(scene_, seed_);
        }
        else
        {
            session_->Tick(input);
        }
    }

    void Draw(Frame& frame) const override { session_->Draw(frame); }

    [[nodiscard]] std::optional<V3> PositionOf(std::string_view id) const override
    {
        auto found = session_->objects.find(id);
        if (found == session_->objects.end()) return {};
        return V3{Position(*found->second), 0.f};
    }
    [[nodiscard]] Status Inspect() const override
    {
        const auto& round = *session_->round;
        return {
            .outcome = round.outcome,
            .score = round.collected,
            .message = "Shields " + std::to_string(round.shields) + "   " +
                       (session_->basket->GetComponent<Magnet>().polarity == Polarity::Sun ? "Sun +" : "Moon -")};
    }

private:
    Scene scene_;
    std::uint64_t seed_;
    std::unique_ptr<Session> session_;
};
}  // namespace
}  // namespace keke::orchard

namespace keke
{
namespace
{
class DriftOrchardModule final : public GameModule
{
public:
    static constexpr auto ReflectType()
    {
        return refl::StaticClassTypeInfo<DriftOrchardModule>(
            "DriftOrchardModule",
            TypeId::Create("80E05091-7520-481C-B9F4-1D3306661C56"));
    }
    [[nodiscard]] TypeId GetTypeId() const noexcept override { return TypeIdOf<DriftOrchardModule>(); }
    std::unique_ptr<Game> CreateGame(const Scene& scene, SessionContext& context) override
    {
        return std::make_unique<orchard::Orchard>(scene, context.Seed(), context.Mode());
    }
};
}  // namespace
extern "C" GameModule* Make_keke_drift_orchard_example()
{
    return std::make_unique<DriftOrchardModule>().release();
}

}  // namespace keke
