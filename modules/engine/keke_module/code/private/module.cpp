#include <iostream>
#include <keke_module/module.hpp>
#include <unordered_set>

namespace keke
{
struct Engine::Sessions
{
    struct Session
    {
        Session(GameModule& module, const Scene& scene, SessionContext view)
            : context(std::move(view)),
              game(module.CreateGame(scene, context))
        {
            if (!game) throw std::runtime_error("Game module returned null");
        }
        SessionContext context;
        std::unique_ptr<Game> game;
    };

    struct Handle final : Game
    {
        explicit Handle(const std::shared_ptr<Sessions>& owner) : sessions(owner) {}
        ~Handle() override
        {
            if (auto owner = sessions.lock()) owner->entries.erase(this);
        }
        [[nodiscard]] Game& Resolve() const
        {
            auto owner = sessions.lock();
            if (!owner) throw std::logic_error("Session expired");
            return *owner->entries.at(this).game;
        }
        void Tick(const Input& input) override { Resolve().Tick(input); }
        void Draw(Frame& frame) const override { Resolve().Draw(frame); }
        [[nodiscard]] std::optional<V3> PositionOf(std::string_view id) const override
        {
            return Resolve().PositionOf(id);
        }
        [[nodiscard]] Status Inspect() const override { return Resolve().Inspect(); }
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
            auto handle = std::make_unique<Sessions::Handle>(owner);
            owner->entries.try_emplace(handle.get(), *gameplay_, scene, SessionContext(game_view_, mode, seed));
            return handle;
        },
        .context = scenes_};
}

int RunProject(int argc, char** argv, Composition (*project)(), const std::function<int(Engine&)>& run)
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

Engine::Engine(const Composition& project) : sessions_(std::make_shared<Sessions>())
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
            gameplay_ = project.gameplay();
            check(gameplay_.get());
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
        std::vector<ModuleContext> views;
        views.reserve(residents.size());
        for (const auto& spec : residents) views.push_back(View(spec.needs, views.size()));
        game_view_ = View(project.needs, residents.size());
        for (auto& view : views)
        {
            modules_[started_]->Start(view);
            ++started_;
        }
        if (gameplay_)
        {
            gameplay_->Start(game_view_);
            gameplay_started_ = true;
        }
    }
    catch (...)
    {
        Shutdown();
        throw;
    }
}

Engine::~Engine()
{
    Shutdown();
}

void Engine::Shutdown() noexcept
{
    sessions_.reset();
    if (gameplay_started_) gameplay_->Stop();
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
