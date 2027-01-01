#include <cstdint>
#include <iostream>
#include <keke_module/module.hpp>
#include <source_location>
#include <string>

namespace keke::tests
{
namespace
{
void Check(bool condition, std::source_location at = std::source_location::current())
{
    if (!condition) throw std::runtime_error("Unexpected module state at line " + std::to_string(at.line()));
}

void Reject(auto action)
{
    try
    {
        action();
    }
    catch (const std::logic_error&)
    {
        return;
    }
    throw std::runtime_error("Expected module failure");
}

struct Audio
{
    static constexpr auto ReflectType()
    {
        return refl::StaticClassTypeInfo<Audio>("Audio", TypeId::Create("7050AA0B-7163-4F07-8727-415D4A62AA50"));
    }
    virtual ~Audio() = default;
    virtual void Play() = 0;
};

struct Counter
{
    static constexpr auto ReflectType()
    {
        return refl::StaticClassTypeInfo<Counter>("Counter", TypeId::Create("87F4144A-B31E-45F7-8117-E00D398E6AF8"));
    }
    virtual ~Counter() = default;
    [[nodiscard]] virtual int Count() const = 0;
};

struct Volume
{
    int level = 1;
};
enum class Failure : std::uint8_t
{
    None,
    Register,
    Start,
    Duplicate,
    Self
};

struct Trace
{
    std::string events;
    SceneContext scenes;
    int plays{};
    bool stopped_with_audio{};
    std::weak_ptr<int> schema_state;
    bool released_before_destruction{};
    std::string cleanup;
};

struct Lifetime
{
    Lifetime(Trace& trace, char tag) : trace(trace), tag(tag) {}
    ~Lifetime() { trace.cleanup += tag; }
    Trace& trace;
    char tag;
};

class Provider final : public Module, public Audio, public Counter
{
public:
    explicit Provider(Trace& trace) : trace_(trace) { trace_.events += 'P'; }
    ~Provider() override
    {
        trace_.released_before_destruction = trace_.schema_state.expired();
        trace_.events += 'p';
        trace_.cleanup += 'p';
    }
    static constexpr auto ReflectType()
    {
        return refl::StaticClassTypeInfo<Provider>("Provider", TypeId::Create("A0F196E0-2F3E-41D2-9E17-03B485F10E6C"));
    }
    [[nodiscard]] TypeId GetTypeId() const noexcept override { return TypeIdOf<Provider>(); }
    void Register(ModuleRegistration& registration) override
    {
        trace_.events += 'R';
        registration.Provide<Audio>(*this);
        registration.Provide<Counter>(*this);
        auto limit = std::make_shared<int>(10);
        trace_.schema_state = limit;
        ComponentSchema<Volume> schema("volume");
        schema.Field<&Volume::level>("level", "Level")
            .Check(
                [limit, lifetime = std::make_shared<Lifetime>(trace_, 'P')](const Volume& volume)
                {
                    if (volume.level > *limit) throw std::invalid_argument("Invalid volume");
                });
        registration.RegisterSchema(std::move(schema));
    }
    void Start(ModuleContext&) override { trace_.events += 'A'; }
    void Stop() noexcept override { trace_.events += 'a'; }
    void Play() override { ++trace_.plays; }
    [[nodiscard]] int Count() const override { return trace_.plays; }

private:
    Trace& trace_;
};

class Consumer final : public GameModule, public Audio
{
public:
    Consumer(Trace& trace, Failure failure) : trace_(trace), failure_(failure) { trace_.events += 'C'; }
    ~Consumer() override
    {
        trace_.events += 'c';
        trace_.cleanup += 'c';
    }
    static constexpr auto ReflectType()
    {
        return refl::StaticClassTypeInfo<Consumer>("Consumer", TypeId::Create("50D40922-15EE-4702-B564-191CE1BFDD12"));
    }
    [[nodiscard]] TypeId GetTypeId() const noexcept override { return TypeIdOf<Consumer>(); }
    void Register(ModuleRegistration& registration) override
    {
        trace_.events += 'S';
        ComponentSchema<Volume> schema("zone");
        schema.Field<&Volume::level>("level", "Level")
            .Check([lifetime = std::make_shared<Lifetime>(trace_, 'C')](const Volume&) {});
        registration.RegisterSchema(std::move(schema));
        if (failure_ == Failure::Register) throw std::logic_error("Registration failed");
        if (failure_ == Failure::Duplicate || failure_ == Failure::Self) registration.Provide<Audio>(*this);
    }
    void Start(ModuleContext& context) override
    {
        trace_.events += 'B';
        trace_.scenes = context.Scenes();
        audio_ = &context.Require<Audio>();
        Check(failure_ != Failure::Self);
        if (failure_ == Failure::Start) throw std::logic_error("Startup failed");
        auto& counter = context.Require<Counter>();
        Object object;
        AttachComponent(object, "volume", context.Scenes());
        Check(ComponentFields(object).at("volume").at("level") == 1);
        audio_->Play();
        Check(counter.Count() == 1);
    }
    void Stop() noexcept override
    {
        trace_.events += 'b';
        audio_->Play();
        trace_.stopped_with_audio = trace_.plays == 2;
        audio_ = nullptr;
    }
    std::unique_ptr<Game> CreateGame(const Scene&, SessionContext&) override { throw std::logic_error("No game"); }
    void Play() override { throw std::runtime_error("Self lookup succeeded"); }

private:
    Trace& trace_;
    Failure failure_;
    Audio* audio_{};
};

Interfaces Services()
{
    return {Interface<Audio>("Audio"), Interface<Counter>("Counter")};
}

Resident Provide(Trace& trace)
{
    return {.factory = [&trace] { return std::make_unique<Provider>(trace); }, .provides = Services()};
}

Resident Consume(Trace& trace, Failure failure = Failure::None)
{
    Resident spec{
        .factory = [&trace, failure] { return std::make_unique<Consumer>(trace, failure); },
        .needs = Services()};
    if (failure == Failure::Duplicate || failure == Failure::Self) spec.provides = {Interface<Audio>("Audio")};
    return spec;
}

class TestGame final : public Game
{
public:
    explicit TestGame(Audio& audio) : audio_(audio) {}
    void Tick(const Input&) override
    {
        audio_.Play();
        ++score_;
    }
    void Draw(Frame&) const override {}
    [[nodiscard]] Status Inspect() const override
    {
        return {.outcome = Outcome::Running, .score = score_, .message = {}};
    }

private:
    Audio& audio_;
    int score_{};
};

class TestModule final : public GameModule
{
public:
    static constexpr auto ReflectType()
    {
        return refl::StaticClassTypeInfo<TestModule>(
            "TestModule",
            TypeId::Create("ED06BF0C-DE3E-4BF0-B55D-B33716D09117"));
    }
    [[nodiscard]] TypeId GetTypeId() const noexcept override { return TypeIdOf<TestModule>(); }
    std::unique_ptr<Game> CreateGame(const Scene&, SessionContext& context) override
    {
        Check(context.Mode() == GameMode::Play && context.Seed() == 42);
        Reject([&] { (void)context.Require<Counter>(); });
        return std::make_unique<TestGame>(context.Require<Audio>());
    }
};

class Silent final : public Module, public Audio
{
public:
    static constexpr auto ReflectType()
    {
        return refl::StaticClassTypeInfo<Silent>("Silent", TypeId::Create("FBDA233B-2194-4977-ABD5-763208295844"));
    }
    [[nodiscard]] TypeId GetTypeId() const noexcept override { return TypeIdOf<Silent>(); }
    void Register(ModuleRegistration& registration) override { registration.Provide<Audio>(*this); }
    void Play() override {}
};

int Play(Resident provider)
{
    Engine engine(
        {.residents = {std::move(provider)},
         .gameplay = [] { return std::make_unique<TestModule>(); },
         .needs = {Interface<Audio>("Audio")}});
    auto game = engine.Host().factory({}, 42, GameMode::Play);
    game->Tick({});
    return game->Inspect().score;
}

void Test()
{
    Trace desktop;
    const auto score = Play(Provide(desktop));
    Check(score == 1 && desktop.plays == 1);
    Check(
        Play({.factory = [] { return std::make_unique<Silent>(); }, .provides = {Interface<Audio>("Audio")}}) == score);
    Reject([] { (void)Interface<Audio>("Other"); });
    auto incomplete = Provide(desktop);
    incomplete.provides.clear();
    Reject([&] { Engine engine({.residents = {incomplete}}); });
    auto wrong = Consume(desktop);
    wrong.needs.front().id = TypeId{};
    Reject([&] { Engine engine({.residents = {Provide(desktop), wrong}}); });
    GameHost expired;
    std::unique_ptr<Game> stale;
    {
        Engine temporary(
            {.residents = {Provide(desktop)},
             .gameplay = [] { return std::make_unique<TestModule>(); },
             .needs = {Interface<Audio>("Audio")}});
        expired = temporary.Host();
        stale = expired.factory({}, 42, GameMode::Play);
    }
    Reject([&] { stale->Tick({}); });
    Reject([&] { expired.factory({}, 42, GameMode::Play); });
    Engine empty;
    Check(ObjectSchema(empty.Scenes()).at("components").empty());
    Trace first, second;
    {
        Engine one({.residents = {Provide(first), Consume(first)}});
        Check(first.events == "PCRSAB");
        {
            Engine two(
                {.residents = {Provide(second)},
                 .gameplay = [&second] { return std::make_unique<Consumer>(second, Failure::None); },
                 .needs = Services()});
            Check(second.events == "PCRAB");
            Check(first.scenes != second.scenes);
        }
        Check(second.events == "PCRABbacp" && second.stopped_with_audio);
        Check(ObjectSchema(second.scenes).at("components").empty());
        Check(first.plays == 1 && ObjectSchema(first.scenes).at("components").contains("volume"));
    }
    Check(first.events == "PCRSABbacp" && first.stopped_with_audio);
    Check(first.cleanup == "CcPp" && second.cleanup == "cPp");
    Check(first.released_before_destruction && second.released_before_destruction);
    Check(ObjectSchema(first.scenes).at("components").empty());
    for (auto failure : {Failure::Duplicate, Failure::Register, Failure::Start})
    {
        Trace trace;
        Reject([&] { Engine engine({.residents = {Provide(trace), Consume(trace, failure)}}); });
        Check(trace.events == (failure == Failure::Start ? "PCRSABacp" : "PCRScp"));
        Check(trace.released_before_destruction && trace.cleanup == "CcPp");
        Check(ObjectSchema(trace.scenes).at("components").empty());
    }
    Trace missing, late, self, duplicate;
    Reject([&] { Engine engine({.residents = {Consume(missing)}}); });
    Check(missing.events == "CSc");
    Reject([&] { Engine engine({.residents = {Consume(late), Provide(late)}}); });
    Check(late.events == "CPSRpc");
    Reject([&] { Engine engine({.residents = {Consume(self, Failure::Self)}}); });
    Check(self.events == "CSc");
    Reject([&] { Engine engine({.residents = {Provide(duplicate), Provide(duplicate)}}); });
    Check(duplicate.events == "PPpp");
    Reject([] { Engine engine({.residents = {Resident{}}}); });
    Reject([] { Engine engine({.residents = {{.factory = [] { return std::unique_ptr<Module>{}; }}}}); });
}
}  // namespace
}  // namespace keke::tests

int main()
{
    keke::tests::Test();
    std::cout << "Module tests passed\n";
}
