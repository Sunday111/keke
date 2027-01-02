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
    void OnSessionActivated(const SessionContext&) noexcept override { trace_.events += 'V'; }
    void OnSessionDeactivating(const SessionContext&) noexcept override { trace_.events += 'v'; }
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

class TestModule : public GameModule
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
        Check(context.Seed() == 42);
        Reject([&] { (void)context.Require<Counter>(); });
        return std::make_unique<TestGame>(context.Require<Audio>());
    }
};

class Observed final : public TestModule
{
public:
    explicit Observed(Trace& trace) : trace_(trace) {}
    ~Observed() override { trace_.events += 'd'; }
    void Start(ModuleContext&) override { trace_.events += 'S'; }
    void Stop() noexcept override { trace_.events += 's'; }
    void OnSessionActivated(const SessionContext& view) noexcept override
    {
        view.Require<Audio>().Play();
        trace_.events += 'G';
    }
    void OnSessionDeactivating(const SessionContext&) noexcept override { trace_.events += 'g'; }

private:
    Trace& trace_;
};

enum class Fault : std::uint8_t
{
    Start,
    Create,
    Draw,
    Inspect,
    Tick
};
struct GameplayError final : std::exception
{
    explicit GameplayError(Trace& state) : trace(state) {}
    ~GameplayError() override { trace.events += 'e'; }
    [[nodiscard]] const char* what() const noexcept override { return "gameplay fault"; }
    Trace& trace;
};
class BrokenGame final : public Game
{
public:
    BrokenGame(Trace& trace, Fault fault) : trace_(trace), fault_(fault) {}
    ~BrokenGame() override { trace_.events += 'x'; }
    void Tick(const Input&) override { throw GameplayError(trace_); }
    void Draw(Frame&) const override
    {
        if (fault_ == Fault::Draw) throw GameplayError(trace_);
    }
    [[nodiscard]] Status Inspect() const override { throw GameplayError(trace_); }

private:
    Trace& trace_;
    Fault fault_;
};
class BrokenModule final : public TestModule
{
public:
    BrokenModule(Trace& trace, Fault fault) : trace_(trace), fault_(fault) {}
    ~BrokenModule() override
    {
        trace_.events += 'd';
        trace_.cleanup += 'd';
    }
    void Start(ModuleContext& view) override
    {
        auto own = std::move(view);
        (void)own.Require<Audio>();
        if (fault_ == Fault::Start) throw GameplayError(trace_);
    }
    void Stop() noexcept override { trace_.events += 's'; }
    std::unique_ptr<Game> CreateGame(const Scene&, SessionContext&) override
    {
        if (fault_ == Fault::Create) throw GameplayError(trace_);
        return std::make_unique<BrokenGame>(trace_, fault_);
    }

private:
    Trace& trace_;
    Fault fault_;
};

class ReplayModule final : public TestModule
{
    struct Simulation final : Game
    {
        Simulation(Trace& trace, int rule, int initial, char fault)
            : trace(trace),
              rule(rule),
              score(initial),
              fault(fault)
        {
        }
        ~Simulation() override { trace.cleanup += 'x'; }
        void Tick(const Input& input) override
        {
            trace.events += 't';
            if (fault == 't') throw GameplayError(trace);
            score = 2 * score + rule * (input.Down(Key::D) ? 1 : -1);
        }
        void Draw(Frame& frame) const override
        {
            trace.events += 'D';
            if (fault == 'D') throw GameplayError(trace);
            frame.labels.push_back({.position = {}, .text = std::to_string(score)});
        }
        [[nodiscard]] Status Inspect() const override
        {
            trace.events += 'I';
            if (fault == 'I') throw GameplayError(trace);
            return {.outcome = score > 128 ? Outcome::Won : Outcome::Running, .score = score, .message = {}};
        }
        [[nodiscard]] std::optional<V3> PositionOf(std::string_view) const override
        {
            if (fault == 'P') throw GameplayError(trace);
            return V3{static_cast<float>(score), 0, 0};
        }
        Trace& trace;
        int rule;
        int score;
        char fault;
    };

public:
    ReplayModule(Trace& trace, int rule, char fault = 0) : trace_(trace), rule_(rule), fault_(fault) {}
    ~ReplayModule() override { trace_.cleanup += 'd'; }
    void Start(ModuleContext&) override { trace_.events += 'S'; }
    void Stop() noexcept override { trace_.cleanup += 's'; }
    void OnSessionActivated(const SessionContext&) noexcept override { trace_.events += 'A'; }
    void OnSessionDeactivating(const SessionContext&) noexcept override { trace_.events += 'a'; }
    std::unique_ptr<Game> CreateGame(const Scene& scene, SessionContext& session) override
    {
        return std::make_unique<Simulation>(
            trace_,
            rule_,
            static_cast<int>(session.Seed() + scene.name.size()),
            fault_);
    }

private:
    Trace& trace_;
    int rule_;
    char fault_;
};

void ReplaySessions()
{
    using Inputs = Engine::Replay::Inputs;
    Trace live, first, second, attempt;
    Engine engine({.gameplay = [&] { return std::make_unique<ReplayModule>(live, 1); }});
    auto host = engine.Host();
    Scene scene;
    scene.name = "abc";
    auto current = host.factory(scene, 2, GameMode::Play);
    Check(!engine.ReplayUnavailable().empty());
    host.activate(*current);
    Check(engine.ReplayUnavailable().empty());
    auto inputs = std::make_shared<Inputs>(5);
    (*inputs)[1].Set(Key::D, true);
    (*inputs)[4].Set(Key::D, true);
    auto begin = [&](Trace& trace, int rule, char fault = 0)
    {
        return engine.BeginReplay(
            std::make_shared<Lifetime>(trace, 'L'),
            [&] { return std::make_unique<ReplayModule>(trace, rule, fault); },
            scene,
            2,
            inputs);
    };
    auto zero = engine.BeginReplay(
        std::make_shared<Lifetime>(attempt, 'L'),
        [&] { return std::make_unique<ReplayModule>(attempt, 1); },
        scene,
        2,
        std::make_shared<Inputs>());
    Check(zero->Advance(0) && zero->PreparedFrame().labels.front().text == "5" && attempt.events == "SDI");
    zero.reset();
    Check(attempt.cleanup == "xsdL");
    for (char fault : std::string("tDIP"))
    {
        attempt.events.clear();
        attempt.cleanup.clear();
        auto trial = begin(attempt, 2, fault);
        try
        {
            (void)trial->Advance(9);
            (void)trial->PositionOf("actor");
            Check(false);
        }
        catch (const std::runtime_error& error)
        {
            Check(std::string_view(error.what()) == "gameplay fault");
        }
        Reject([&] { (void)trial->Commit(); });
        Check(attempt.events.ends_with('e') && !attempt.events.contains('A') && attempt.cleanup == "xsdL");
        current->Tick({});
    }
    attempt.cleanup.clear();
    attempt.events.clear();
    auto cancelled = begin(attempt, 2);
    Check(!cancelled->Advance(2) && cancelled->Cursor() == 2);
    cancelled.reset();
    Check(attempt.cleanup == "xsdL");
    Check(attempt.events == "Stt" && live.events == "SDIAtttt");
    attempt.events.clear();
    attempt.cleanup.clear();
    auto stale = begin(attempt, 2);
    Check(stale->Advance(5));
    auto next = host.factory(scene, 2, GameMode::Play);
    host.activate(*next);
    current = std::move(next);
    Reject([&] { (void)stale->Commit(); });
    Check(attempt.events == "StttttDI" && attempt.cleanup == "xsdL");
    Check(live.events == "SDIAttttDIaA");
    current->Tick({});
    Check(current->Inspect().score == 9);
    for (auto rule : {2, 3})
    {
        auto& trace = rule == 2 ? first : second;
        auto trial = begin(trace, rule);
        Reject([&] { (void)trial->Commit(); });
        Reject([&] { (void)trial->PreparedFrame(); });
        Check(!trial->Advance(1) && !trial->Advance(3) && trial->Cursor() == 4 && trace.events == "Stttt");
        Check(trial->Advance(8) && trial->Advance(1) && trial->Cursor() == 5 && trace.events == "StttttDI");
        Trace reference;
        Engine fresh({.gameplay = [&] { return std::make_unique<ReplayModule>(reference, rule); }});
        auto expected = fresh.Host().factory(scene, 2, GameMode::Play);
        fresh.Host().activate(*expected);
        for (const auto& sample : *inputs) expected->Tick(sample);
        Check(trial->PositionOf("actor") == expected->PositionOf("actor"));
        Check(trial->PreparedFrame().labels.front().text == std::to_string(expected->Inspect().score));
        auto replacement = trial->Commit();
        Check(trace.events == "StttttDIA");
        Reject([&] { (void)trial->Commit(); });
        Reject([&] { current->Tick({}); });
        current = std::move(replacement);
        Check(current->Inspect().outcome == expected->Inspect().outcome);
    }
    Check(live.events == "SDIAttttDIaAtIa");
    Check(first.events.ends_with('a') && first.cleanup == "xsdL");
}

void ReplayServices()
{
    Trace trace;
    Engine engine(
        {.residents = {Provide(trace)},
         .gameplay = [&] { return std::make_unique<Observed>(trace); },
         .needs = {Interface<Audio>("Audio")}});
    auto current = engine.Host().factory({}, 42, GameMode::Play);
    engine.Host().activate(*current);
    auto events = trace.events;
    Check(engine.ReplayUnavailable().contains("services"));
    Reject(
        [&]
        {
            (void)engine.BeginReplay(
                std::make_shared<int>(1),
                [&]
                {
                    trace.events += '!';
                    return std::make_unique<Observed>(trace);
                },
                {},
                42,
                std::make_shared<Engine::Replay::Inputs>());
        });
    Check(trace.events == events && trace.plays == 1);
    current->Tick({});
    Check(trace.plays == 2);
}

void FailedReplacements()
{
    Trace trace;
    Engine engine(
        {.residents = {Provide(trace)},
         .gameplay = [&] { return std::make_unique<Observed>(trace); },
         .needs = {Interface<Audio>("Audio")}});
    auto create = engine.Host().factory;
    auto current = create({}, 42, GameMode::Play);
    engine.Host().activate(*current);
    Frame frame;
    for (auto failure : {Fault::Start, Fault::Create, Fault::Draw, Fault::Inspect, Fault::Tick})
    {
        trace.events.clear();
        trace.cleanup.clear();
        try
        {
            auto trial = engine.PrepareReplacement(
                std::make_shared<Lifetime>(trace, 'L'),
                [&] { return std::make_unique<BrokenModule>(trace, failure); },
                frame,
                {},
                42,
                failure == Fault::Tick ? GameMode::Preview : GameMode::Play);
            Check(failure == Fault::Tick);
            engine.Host().activate(*trial);
            trial->Tick({});
            Check(false);
        }
        catch (const std::runtime_error& error)
        {
            Check(std::string_view(error.what()) == "gameplay fault");
        }
        if (failure == Fault::Tick)
        {
            Check(trace.events == "gvVevx" && trace.cleanup.empty());
            break;
        }
        Check(trace.events == (failure == Fault::Start ? "ed" : failure == Fault::Create ? "esd" : "exsd"));
        Check(trace.cleanup == "dL");
        current->Tick({});
    }
}

void SessionCycle()
{
    Trace trace;
    Engine engine(
        {.residents = {Provide(trace)},
         .gameplay = [&] { return std::make_unique<Observed>(trace); },
         .needs = {Interface<Audio>("Audio")}});
    auto host = engine.Host();
    std::unique_ptr<Game> current;
    for (auto mode : {GameMode::Preview, GameMode::Play, GameMode::Preview})
    {
        auto game = host.factory({}, 42, mode);
        Frame frame;
        game->Draw(frame);
        host.activate(*game);
        current = std::move(game);
    }
    current.reset();
    Check(trace.events == "PRASVGgvVGgvVGgv");
}

void Replacement()
{
    Trace trace;
    GameplayFactory factory = [&]
    {
        return std::make_unique<Observed>(trace);
    };
    std::unique_ptr<Game> current;
    std::weak_ptr<int> retired;
    {
        Engine engine({.residents = {Provide(trace)}, .gameplay = factory, .needs = {Interface<Audio>("Audio")}});
        auto create = engine.Host().factory;
        current = create({}, 42, GameMode::Play);
        engine.Host().activate(*current);
        engine.Host().activate(*current);
        Check(trace.events == "PRASVG");
        Frame frame;
        auto code = std::make_shared<int>(0);
        retired = code;
        try
        {
            (void)engine.PrepareReplacement(
                code,
                []() -> std::unique_ptr<GameModule> { throw std::runtime_error("rejected"); },
                frame,
                {},
                42,
                GameMode::Play);
        }
        catch (const std::runtime_error& error)
        {
            Check(std::string_view(error.what()) == "rejected");
        }
        auto rejected = engine.PrepareReplacement(code, factory, frame, {}, 42, GameMode::Play);
        rejected.reset();
        Check(trace.events == "PRASVGSsd");
        current->Tick({});
        Check(current->Inspect().score == 1 && trace.plays == 2);
        auto pending = create({}, 42, GameMode::Play);
        auto next = engine.PrepareReplacement(code, factory, frame, {}, 42, GameMode::Play);
        code.reset();
        engine.Host().activate(*next);
        Reject([&] { engine.Host().activate(*current); });
        Reject([&] { engine.Host().activate(*pending); });
        pending.reset();
        Reject([&] { current->Tick({}); });
        current = std::move(next);
        Check(trace.events == "PRASVGSsdSgvVGsd" && !retired.expired());
        auto restart = create({}, 42, GameMode::Play);
        engine.Host().activate(*restart);
        current = std::move(restart);
        Check(trace.events == "PRASVGSsdSgvVGsdgvVG");
    }
    Check(trace.events == "PRASVGSsdSgvVGsdgvVGgvsadp" && retired.expired());
}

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
    Reject([&] { game->Tick({}); });
    engine.Host().activate(*game);
    game->Tick({});
    return game->Inspect().score;
}

void Test()
{
    SessionCycle();
    ReplaySessions();
    ReplayServices();
    FailedReplacements();
    Replacement();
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
