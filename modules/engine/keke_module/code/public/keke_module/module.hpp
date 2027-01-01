#pragma once

#include <functional>
#include <keke_core/type_id.hpp>
#include <keke_scene/schema.hpp>
#include <memory>
#include <unordered_map>
#include <vector>

namespace keke
{
class ModuleRegistration;
class ModuleContext;

class Module
{
public:
    virtual ~Module() = default;
    [[nodiscard]] virtual TypeId GetTypeId() const noexcept = 0;
    virtual void Register(ModuleRegistration&) {}
    virtual void Start(ModuleContext&) {}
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
    const void* token{};
    std::size_t owner{};
};
using Services = std::unordered_map<TypeId, Service>;
}  // namespace detail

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
            .token = &detail::service_token<T>,
            .owner = owner_};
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
    ModuleRegistration(detail::Services& services, SceneRegistration& schemas, std::size_t owner)
        : services_(services),
          schemas_(schemas),
          owner_(owner)
    {
    }
    detail::Services& services_;
    SceneRegistration& schemas_;
    std::size_t owner_;
};

class ModuleContext
{
public:
    ModuleContext(const ModuleContext&) = delete;
    ModuleContext& operator=(const ModuleContext&) = delete;

    [[nodiscard]] const SceneContext& Scenes() const noexcept { return scenes_; }

    template <class T>
    [[nodiscard]] T& Require() const
    {
        auto it = services_.find(TypeIdOf<T>());
        if (it == services_.end() || it->second.token != &detail::service_token<T> || it->second.owner >= started_)
        {
            throw std::logic_error("Unavailable service " + std::string(refl::GetStaticTypeInfo<T>().type_name));
        }
        return *static_cast<T*>(it->second.address);
    }

private:
    friend class Engine;
    ModuleContext(const detail::Services& services, const SceneContext& scenes, std::size_t started)
        : services_(services),
          scenes_(scenes),
          started_(started)
    {
    }
    const detail::Services& services_;
    const SceneContext& scenes_;
    std::size_t started_;
};

class Engine
{
public:
    explicit Engine(const std::vector<ModuleFactory>& residents = {}, const ModuleFactory& gameplay = {});
    ~Engine();
    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;

    [[nodiscard]] const SceneContext& Scenes() const noexcept { return scenes_; }

private:
    void Shutdown() noexcept;
    std::vector<std::unique_ptr<Module>> modules_;
    std::vector<std::size_t> schema_offsets_;
    detail::Services services_;
    SceneRegistration registration_;
    SceneContext scenes_;
    std::size_t started_{};
};
}  // namespace keke
