#pragma once

#include <algorithm>
#include <functional>
#include <keke_core/type_id.hpp>
#include <keke_scene/schema.hpp>
#include <memory>
#include <memory_resource>
#include <unordered_map>
#include <vector>

namespace keke
{
class ModuleRegistration;
class ModuleContext;
class SessionContext;

class Module
{
public:
    virtual ~Module() = default;
    [[nodiscard]] virtual TypeId GetTypeId() const noexcept = 0;
    virtual void Register(ModuleRegistration&) {}
    virtual void Start(ModuleContext&) {}
    virtual void OnSessionActivated(const SessionContext&) noexcept {}
    virtual void OnSessionDeactivating(const SessionContext&) noexcept {}
    virtual void Stop() noexcept {}
};

using ModuleFactory = std::function<std::unique_ptr<Module>()>;

namespace detail
{
template <class T>
inline constexpr char service_token{};

struct Service
{
    void* address{};
    std::string_view name;
    const void* token{};
    std::size_t owner{};
};
using Services = std::unordered_map<TypeId, Service>;
}  // namespace detail

struct ServiceId
{
    TypeId id;
    std::string_view name;
    const void* token{};
};

template <class T>
ServiceId Interface(std::string_view name)
{
    if (name != refl::GetStaticTypeInfo<T>().type_name)
    {
        throw std::invalid_argument("Incorrect reflected service name " + std::string(name));
    }
    return {.id = TypeIdOf<T>(), .name = refl::GetStaticTypeInfo<T>().type_name, .token = &detail::service_token<T>};
}

using Interfaces = std::vector<ServiceId>;

class ModuleRegistration
{
public:
    ModuleRegistration(const ModuleRegistration&) = delete;
    ModuleRegistration& operator=(const ModuleRegistration&) = delete;

    template <class T>
    void Provide(T& instance)
    {
        detail::Service service{
            .address = std::addressof(instance),
            .name = refl::GetStaticTypeInfo<T>().type_name,
            .token = &detail::service_token<T>,
            .owner = owner_};
        if (!std::ranges::any_of(
                declared_,
                [&](const ServiceId& id)
                { return id.id == TypeIdOf<T>() && id.token == service.token && id.name == service.name; }))
        {
            throw std::invalid_argument("Undeclared service " + std::string(service.name));
        }
        if (!services_.emplace(TypeIdOf<T>(), service).second)
        {
            throw std::invalid_argument("Duplicate service " + std::string(refl::GetStaticTypeInfo<T>().type_name));
        }
    }

    template <class T>
    void RegisterSchema(ComponentSchema<T> schema)
    {
        schemas_.Register(std::move(schema));
    }

private:
    friend class Engine;
    ModuleRegistration(
        detail::Services& services,
        SceneRegistration& schemas,
        std::size_t owner,
        const Interfaces& declared)
        : services_(services),
          schemas_(schemas),
          owner_(owner),
          declared_(declared)
    {
    }
    detail::Services& services_;
    SceneRegistration& schemas_;
    std::size_t owner_;
    const Interfaces& declared_;
};

class ModuleContext
{
public:
    [[nodiscard]] const SceneContext& Scenes() const noexcept { return scenes_; }

    template <class T>
    [[nodiscard]] T& Require() const
    {
        auto it = services_.find(TypeIdOf<T>());
        if (it == services_.end() || it->second.name != refl::GetStaticTypeInfo<T>().type_name)
        {
            throw std::logic_error("Unavailable service " + std::string(refl::GetStaticTypeInfo<T>().type_name));
        }
        return *static_cast<T*>(it->second.address);
    }

private:
    friend class Engine;
    ModuleContext() = default;
    detail::Services services_;
    SceneContext scenes_;
};

class SessionContext
{
public:
    // CreateGame borrows the same view later supplied to the session hooks.
    SessionContext(const SessionContext&) = default;
    SessionContext& operator=(const SessionContext&) = delete;
    [[nodiscard]] GameMode Mode() const noexcept { return mode_; }
    [[nodiscard]] std::uint64_t Seed() const noexcept { return seed_; }
    template <class T>
    [[nodiscard]] T& Require() const
    {
        return view_.Require<T>();
    }

private:
    friend class Engine;
    SessionContext(ModuleContext view, GameMode mode, std::uint64_t seed)
        : view_(std::move(view)),
          mode_(mode),
          seed_(seed)
    {
    }
    ModuleContext view_;
    GameMode mode_;
    std::uint64_t seed_;
};

class GameModule : public Module
{
public:
    virtual std::unique_ptr<Game> CreateGame(const Scene&, SessionContext&) = 0;
};

using GameplayFactory = std::function<std::unique_ptr<GameModule>()>;

struct Resident
{
    ModuleFactory factory;
    Interfaces provides{};
    Interfaces needs{};
};

struct Composition
{
    std::vector<Resident> residents{};
    GameplayFactory gameplay{};
    Interfaces needs{};
};

class Engine
{
    struct Sessions;

public:
    // Destroy the operation without committing to abandon a candidate.
    class Replay
    {
    public:
        using Inputs = std::pmr::vector<Input>;
        [[nodiscard]] std::size_t Cursor() const noexcept { return cursor_; }
        // Returns true once the final draw and inspection have both succeeded.
        [[nodiscard]] bool Advance(std::size_t count);
        [[nodiscard]] Frame& PreparedFrame();
        [[nodiscard]] std::optional<V3> PositionOf(std::string_view id);
        [[nodiscard]] std::unique_ptr<Game> Commit();

    private:
        friend class Engine;
        Replay(const std::shared_ptr<Sessions>& owner, std::shared_ptr<const Inputs> inputs);
        [[nodiscard]] std::shared_ptr<Sessions> Current();
        std::weak_ptr<Sessions> owner_;
        std::uint64_t activation_;
        std::shared_ptr<const Inputs> inputs_;
        std::size_t cursor_{};
        Frame frame_;
        std::unique_ptr<Game> candidate_;
        bool ready_{};
    };
    [[nodiscard]] std::string_view ReplayUnavailable() const noexcept;
    // The caller freezes the recording until the operation is released.
    [[nodiscard]] std::unique_ptr<Replay> BeginReplay(
        std::shared_ptr<void> code,
        const GameplayFactory& factory,
        const Scene& scene,
        std::uint64_t seed,
        std::shared_ptr<const Replay::Inputs> inputs);

    explicit Engine(const Composition& project = {});
    ~Engine() { Shutdown(); }
    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;
    [[nodiscard]] const SceneContext& Scenes() const noexcept { return scenes_; }
    [[nodiscard]] GameHost Host();
    [[nodiscard]] std::unique_ptr<Game> PrepareReplacement(
        std::shared_ptr<void> code,
        const GameplayFactory& factory,
        Frame& frame,
        const Scene& scene,
        std::uint64_t seed,
        GameMode mode);

private:
    void Activate(Game& game) noexcept;
    struct Generation;
    std::unique_ptr<Game> ConstructReplacement(
        std::shared_ptr<void> code,
        const GameplayFactory& factory,
        const Scene& scene,
        std::uint64_t seed,
        GameMode mode);
    std::unique_ptr<Game>
    Prepare(const std::shared_ptr<Generation>& generation, const Scene& scene, std::uint64_t seed, GameMode mode);
    std::vector<ModuleContext> views_;
    std::shared_ptr<Sessions> sessions_;
    void Shutdown() noexcept;
    ModuleContext View(const Interfaces& needs, std::size_t index) const;
    std::vector<std::unique_ptr<Module>> modules_;
    std::vector<std::size_t> schema_offsets_;
    detail::Services services_;
    SceneRegistration registration_;
    SceneContext scenes_;
    std::size_t started_{};
    ModuleContext game_view_;
    std::shared_ptr<Generation> gameplay_;
};
int RunProject(
    int argc,
    char** argv,
    const std::function<Composition()>& project,
    const std::function<int(Engine&)>& run);
}  // namespace keke
