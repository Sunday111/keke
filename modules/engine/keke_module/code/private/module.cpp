#include <iostream>
#include <keke_module/module.hpp>
#include <unordered_set>

namespace keke
{
struct Engine::Generation
{
    std::shared_ptr<void> code;
    std::unique_ptr<GameModule> module;
    bool started{};

    // Copy exception text and destroy the original exception before ORC can unload it.
    [[nodiscard]] decltype(auto) Invoke(auto call) const
    {
        if (!code) return call();
        try
        {
            return call();
        }
        catch (const std::exception& error)
        {
            throw std::runtime_error(error.what());
        }
        catch (...)
        {
            throw std::runtime_error("Unknown gameplay failure");
        }
    }

    ~Generation() { Stop(); }
    void Stop() noexcept
    {
        if (started) module->Stop();
        started = false;
    }
};

struct Engine::Sessions
{
    struct Session
    {
        std::shared_ptr<Generation> generation;
        std::vector<SessionContext> residents;
        SessionContext context;
        std::unique_ptr<Game> game;
        bool retired{};
        bool validated{};
    };

    explicit Sessions(Engine& engine) : engine(engine) {}
    Engine& engine;
    Session* active{};
    std::uint64_t activation{};

    void Deactivate() noexcept
    {
        if (!active) return;
        active->generation->module->OnSessionDeactivating(active->context);
        for (auto i = engine.started_; i > 0; --i)
        {
            engine.modules_[i - 1]->OnSessionDeactivating(active->residents[i - 1]);
        }
        active->retired = true;
        active = nullptr;
    }

    struct Handle final : Game
    {
        explicit Handle(const std::shared_ptr<Sessions>& owner) : sessions(owner) {}
        ~Handle() override
        {
            if (auto owner = sessions.lock())
            {
                auto it = owner->entries.find(this);
                if (it == owner->entries.end()) return;
                if (owner->active == &it->second) owner->Deactivate();
                owner->entries.erase(it);
            }
        }
        [[nodiscard]] decltype(auto) Call(auto operation, bool needs_active = false) const
        {
            auto owner = sessions.lock();
            if (!owner) throw std::logic_error("Session expired");
            auto& session = owner->entries.at(this);
            if (session.retired) throw std::logic_error("Session retired");
            if (needs_active && owner->active != &session) throw std::logic_error("Session inactive");
            return session.generation->Invoke([&] { return operation(*session.game); });
        }
        void Tick(const Input& input) override
        {
            Call([&](Game& game) { game.Tick(input); }, true);
        }
        void Draw(Frame& frame) const override
        {
            Call([&](const Game& game) { game.Draw(frame); });
        }
        [[nodiscard]] std::optional<V3> PositionOf(std::string_view id) const override
        {
            return Call([&](const Game& game) { return game.PositionOf(id); });
        }
        [[nodiscard]] Status Inspect() const override
        {
            return Call([](const Game& game) { return game.Inspect(); });
        }
        std::weak_ptr<Sessions> sessions;
    };

    std::unordered_map<const Game*, Session> entries;
};

GameHost Engine::Host()
{
    if (!gameplay_) throw std::logic_error("No gameplay module");
    return {
        .factory =
            [this, sessions = std::weak_ptr(sessions_)](const Scene& scene, std::uint64_t seed, GameMode mode)
        {
            auto owner = sessions.lock();
            if (!owner) throw std::logic_error("Host expired");
            return Prepare(gameplay_, scene, seed, mode);
        },
        .context = scenes_,
        .activate =
            [this, sessions = std::weak_ptr(sessions_)](Game& game)
        {
            if (sessions.expired()) throw std::logic_error("Host expired");
            auto it = sessions_->entries.find(&game);
            if (it == sessions_->entries.end() || it->second.retired) throw std::logic_error("Invalid session");
            if (!it->second.validated)
            {
                Frame test;
                game.Draw(test);
                if (it->second.context.Mode() == GameMode::Play) (void)game.Inspect();
                it->second.validated = true;
            }
            Activate(game);
        }};
}

std::unique_ptr<Game>
Engine::Prepare(const std::shared_ptr<Generation>& generation, const Scene& scene, std::uint64_t seed, GameMode mode)
{
    auto handle = std::make_unique<Sessions::Handle>(sessions_);
    auto& session = sessions_->entries
                        .try_emplace(
                            handle.get(),
                            generation,
                            std::vector<SessionContext>{},
                            SessionContext(game_view_, mode, seed),
                            nullptr)
                        .first->second;
    session.residents.reserve(views_.size());
    for (const auto& view : views_) session.residents.push_back(SessionContext(view, mode, seed));
    session.game = generation->Invoke([&] { return generation->module->CreateGame(scene, session.context); });
    if (!session.game) throw std::runtime_error("Game module returned null");
    return handle;
}

std::unique_ptr<Game> Engine::ConstructReplacement(
    std::shared_ptr<void> code,
    const GameplayFactory& factory,
    const Scene& scene,
    std::uint64_t seed,
    GameMode mode)
{
    if (!code || !gameplay_ || !factory) throw std::invalid_argument("Missing gameplay replacement");
    auto candidate = std::make_shared<Generation>();
    candidate->code = std::move(code);
    candidate->Invoke(
        [&]
        {
            candidate->module = factory();
            if (!candidate->module || candidate->module->GetTypeId() != gameplay_->module->GetTypeId())
            {
                throw std::invalid_argument("Unexpected gameplay module");
            }
            auto view = game_view_;
            candidate->module->Start(view);
            candidate->started = true;
        });
    return Prepare(candidate, scene, seed, mode);
}

std::unique_ptr<Game> Engine::PrepareReplacement(
    std::shared_ptr<void> code,
    const GameplayFactory& factory,
    Frame& frame,
    const Scene& scene,
    std::uint64_t seed,
    GameMode mode)
{
    auto game = ConstructReplacement(std::move(code), factory, scene, seed, mode);
    Frame prepared;
    game->Draw(prepared);
    if (mode == GameMode::Play) (void)game->Inspect();
    sessions_->entries.at(game.get()).validated = true;
    frame = std::move(prepared);
    return game;
}

std::string_view Engine::ReplayUnavailable() const noexcept
{
    if (!game_view_.services_.empty()) return "Gameplay requires shared services";
    if (!sessions_->active || sessions_->active->context.Mode() != GameMode::Play) return "No active Play session";
    return {};
}

std::unique_ptr<Engine::Replay> Engine::BeginReplay(
    std::shared_ptr<void> code,
    const GameplayFactory& factory,
    const Scene& scene,
    std::uint64_t seed,
    std::shared_ptr<const Replay::Inputs> inputs)
{
    if (auto reason = ReplayUnavailable(); !reason.empty()) throw std::logic_error(std::string(reason));
    if (!inputs) throw std::invalid_argument("Missing replay inputs");
    auto replay = std::unique_ptr<Replay>(new Replay(sessions_, std::move(inputs)));
    replay->candidate_ = ConstructReplacement(std::move(code), factory, scene, seed, GameMode::Play);
    return replay;
}

Engine::Replay::Replay(const std::shared_ptr<Sessions>& owner, std::shared_ptr<const Inputs> inputs)
    : owner_(owner),
      activation_(owner->activation),
      inputs_(std::move(inputs))
{
}

std::shared_ptr<Engine::Sessions> Engine::Replay::Current()
{
    auto owner = owner_.lock();
    if (!candidate_ || !owner || !owner->active || owner->activation != activation_)
    {
        candidate_.reset();
        throw std::logic_error("Replay session expired");
    }
    return owner;
}

bool Engine::Replay::Advance(std::size_t count)
{
    auto owner = Current();
    if (ready_) return true;
    try
    {
        auto& session = owner->entries.at(candidate_.get());
        while (count && cursor_ < inputs_->size())
        {
            session.generation->Invoke([&] { session.game->Tick((*inputs_)[cursor_]); });
            ++cursor_;
            --count;
        }
        if (cursor_ != inputs_->size()) return false;
        candidate_->Draw(frame_);
        (void)candidate_->Inspect();
        session.validated = ready_ = true;
        return true;
    }
    catch (...)
    {
        candidate_.reset();
        throw;
    }
}

Frame& Engine::Replay::PreparedFrame()
{
    (void)Current();
    if (!ready_) throw std::logic_error("Replay incomplete");
    return frame_;
}

std::optional<V3> Engine::Replay::PositionOf(std::string_view id)
{
    (void)PreparedFrame();
    try
    {
        return candidate_->PositionOf(id);
    }
    catch (...)
    {
        candidate_.reset();
        throw;
    }
}

std::unique_ptr<Game> Engine::Replay::Commit()
{
    auto owner = Current();
    if (!ready_) throw std::logic_error("Replay incomplete");
    owner->engine.Activate(*candidate_);
    return std::move(candidate_);
}

void Engine::Activate(Game& game) noexcept
{
    auto it = sessions_->entries.find(&game);
    auto& next = it->second;
    if (sessions_->active == &next) return;
    sessions_->Deactivate();
    if (gameplay_ != next.generation)
    {
        for (auto& entry : sessions_->entries)
        {
            if (entry.second.generation == gameplay_) entry.second.retired = true;
        }
        gameplay_ = next.generation;
    }
    sessions_->active = &next;
    ++sessions_->activation;
    for (std::size_t i = 0; i < started_; ++i) modules_[i]->OnSessionActivated(next.residents[i]);
    gameplay_->module->OnSessionActivated(next.context);
}

int RunProject(
    int argc,
    char** argv,
    const std::function<Composition()>& project,
    const std::function<int(Engine&)>& run)
{
    try
    {
        Engine engine(project());
        return run(engine);
    }
    catch (const std::exception& error)
    {
        if (std::find(argv, argv + argc, std::string_view("--json")) != argv + argc)
        {
            using Json = nlohmann::json;
            const Json diagnostic = {{"code", "module.failure"}, {"message", error.what()}};
            const Json result = {
                {"version", 1},
                {"success", false},
                {"data", nullptr},
                {"diagnostics", Json::array({diagnostic})}};
            std::cout << result.dump(-1, ' ', false, Json::error_handler_t::replace) << '\n';
        }
        else
        {
            std::cerr << error.what() << '\n';
        }
        return 1;
    }
}

ModuleContext Engine::View(const Interfaces& needs, std::size_t index) const
{
    ModuleContext view;
    view.scenes_ = scenes_;
    for (const auto& id : needs)
    {
        auto it = services_.find(id.id);
        if (it == services_.end() || it->second.owner >= index || it->second.token != id.token ||
            it->second.name != id.name)
        {
            throw std::logic_error("Unavailable service " + std::string(id.name));
        }
        view.services_.emplace(*it);
    }
    return view;
}

Engine::Engine(const Composition& project) : sessions_(std::make_shared<Sessions>(*this))
{
    const auto& residents = project.residents;
    try
    {
        modules_.reserve(residents.size());
        std::unordered_set<TypeId> ids;
        const auto check = [&](const Module* instance)
        {
            if (!instance) throw std::invalid_argument("Null module");
            const auto id = instance->GetTypeId();
            if (id == TypeId{} || !ids.insert(id).second) throw std::invalid_argument("Empty or duplicate module GUID");
        };
        for (const auto& spec : residents)
        {
            if (!spec.factory) throw std::invalid_argument("Missing module factory");
            check(modules_.emplace_back(spec.factory()).get());
        }
        if (project.gameplay)
        {
            gameplay_ = std::make_shared<Generation>();
            gameplay_->module = project.gameplay();
            check(gameplay_->module.get());
        }
        for (std::size_t i = 0; i < residents.size(); ++i)
        {
            schema_offsets_.push_back(registration_.Count());
            ModuleRegistration registration(services_, registration_, i, residents[i].provides);
            modules_[i]->Register(registration);
            for (const auto& service : residents[i].provides)
            {
                auto it = services_.find(service.id);
                if (it == services_.end() || it->second.owner != i || it->second.token != service.token ||
                    it->second.name != service.name)
                {
                    throw std::invalid_argument("Missing declared service " + std::string(service.name));
                }
            }
        }
        scenes_ = registration_.Finish();
        views_.reserve(residents.size());
        for (const auto& spec : residents) views_.push_back(View(spec.needs, views_.size()));
        game_view_ = View(project.needs, residents.size());
        for (auto& view : views_)
        {
            auto startup = view;
            modules_[started_]->Start(startup);
            ++started_;
        }
        if (gameplay_)
        {
            auto view = game_view_;
            gameplay_->module->Start(view);
            gameplay_->started = true;
        }
    }
    catch (...)
    {
        Shutdown();
        throw;
    }
}

void Engine::Shutdown() noexcept
{
    sessions_->Deactivate();
    sessions_.reset();
    if (gameplay_) gameplay_->Stop();
    while (started_) modules_[--started_]->Stop();
    gameplay_.reset();
    while (!modules_.empty())
    {
        if (modules_.size() == schema_offsets_.size())
        {
            const auto owner = modules_.size() - 1;
            std::erase_if(services_, [owner](const auto& item) { return item.second.owner == owner; });
            registration_.RemoveSince(schema_offsets_.back());
            schema_offsets_.pop_back();
        }
        modules_.pop_back();
    }
    scenes_.reset();
}
}  // namespace keke
