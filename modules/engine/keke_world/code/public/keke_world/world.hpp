#pragma once

#include <cmath>
#include <concepts>
#include <cstdint>
#include <edt/math/matrix.hpp>
#include <functional>
#include <keke_core/type_id.hpp>
#include <keke_transform/transform.hpp>
#include <memory>
#include <ranges>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

namespace keke
{
class World;
class GameObject;
class Component;
class SpatialTransform;
class Transform2D;
class Transform3D;

namespace detail
{
std::uint64_t ReserveHandleId();
// A second check before casting a view catches GUID reuse within a live world.
// Only GUIDs are stable across reloads. The engine supplies the tokens for
// resident types so that LLVM and the host see the same addresses.
template <class T>
const void* ComponentKey()
{
    static constexpr char token{};
    return &token;
}
template <>
const void* ComponentKey<Component>();
template <>
const void* ComponentKey<SpatialTransform>();
template <>
const void* ComponentKey<Transform2D>();
template <>
const void* ComponentKey<Transform3D>();
}  // namespace detail

struct GameObjectHandle
{
    std::uint64_t world{};
    std::size_t slot{};
    std::uint64_t generation{};
    bool operator==(const GameObjectHandle&) const = default;
};

template <class T>
struct ComponentHandle
{
    GameObjectHandle owner;
    std::uint64_t attachment{};
    bool operator==(const ComponentHandle&) const = default;
};

class FixedStep
{
public:
    explicit FixedStep(std::uint64_t index) : index_(index) {}
    [[nodiscard]] std::uint64_t Index() const { return index_; }
    [[nodiscard]] static constexpr float Seconds() { return 1.f / 60.f; }

private:
    std::uint64_t index_;
};

#define KEKE_COMPONENT(Type, Parent, Id)                                                                  \
    static constexpr auto ReflectType()                                                                   \
    {                                                                                                     \
        return ::refl::StaticClassTypeInfo<Type>(#Type, ::edt::GUID::Create(Id)).template Base<Parent>(); \
    }                                                                                                     \
    [[nodiscard]] std::string_view TypeName() const override                                              \
    {                                                                                                     \
        return ReflectType().type_name;                                                                   \
    }                                                                                                     \
    [[nodiscard]] ::keke::TypeId GetTypeId() const noexcept override                                      \
    {                                                                                                     \
        return ReflectType().guid;                                                                        \
    }

class Component
{
public:
    static constexpr auto ReflectType()
    {
        return refl::StaticClassTypeInfo<Component>(
            "Component",
            TypeId::Create("687F822B-E50E-4A81-8DDA-789DCAB9625D"));
    }
    [[nodiscard]] virtual TypeId GetTypeId() const noexcept { return ReflectType().guid; }
    [[nodiscard]] virtual std::string_view TypeName() const { return ReflectType().type_name; }

    Component() = default;
    Component(const Component&) = delete;
    Component& operator=(const Component&) = delete;
    virtual ~Component() = default;
    [[nodiscard]] GameObject& Owner() { return AttachedObject(); }
    [[nodiscard]] const GameObject& Owner() const { return AttachedObject(); }
    [[nodiscard]] bool IsEnabled() const { return enabled_; }
    [[nodiscard]] bool IsActive() const;
    void SetEnabled(bool enabled);

    template <class Self>
    [[nodiscard]] auto Handle(this const Self& self);

protected:
    virtual void Validate() const {}
    virtual void OnStart() {}
    virtual void OnEnable() {}
    virtual void OnFixedUpdate(const FixedStep&) {}
    virtual void OnDisable() {}
    virtual void OnStop() {}

private:
    [[nodiscard]] GameObject& AttachedObject() const
    {
        if (!owner_) throw std::logic_error("Component not attached");
        return *owner_;
    }
    friend class World;
    friend class GameObject;
    struct View
    {
        TypeId id;
        const void* key{};
        void* address{};
    };
    template <class T>
    void Record(T& value)
    {
        for (const auto& view : views_)
        {
            if (view.id == TypeIdOf<T>()) throw std::invalid_argument("Conflicting component GUID");
        }
        views_.push_back({TypeIdOf<T>(), detail::ComponentKey<T>(), std::addressof(value)});
    }
    template <class T>
    [[nodiscard]] T* As() const
    {
        for (const auto& view : views_)
        {
            if (view.id != TypeIdOf<T>()) continue;
            if (view.key != detail::ComponentKey<std::remove_cv_t<T>>())
            {
                throw std::logic_error("Conflicting component GUID");
            }
            return static_cast<T*>(view.address);
        }
        return nullptr;
    }
    std::vector<View> views_;
    GameObject* owner_{};
    std::uint64_t attachment_{};
    bool enabled_ = true;
    bool started_{};
    bool active_{};
};

enum class ReparentPolicy : std::uint8_t
{
    KeepLocal,
    KeepWorld
};

class GameObject final
{
public:
    GameObject(const GameObject&) = delete;
    GameObject& operator=(const GameObject&) = delete;
    [[nodiscard]] const std::string& Name() const { return name_; }
    [[nodiscard]] GameObjectHandle Handle() const { return handle_; }
    [[nodiscard]] World& GetWorld() { return world_; }
    [[nodiscard]] const World& GetWorld() const { return world_; }
    [[nodiscard]] GameObject* Parent() { return parent_; }
    [[nodiscard]] const GameObject* Parent() const { return parent_; }
    template <class Self>
    [[nodiscard]] auto Children(this Self& self)
    {
        using Object = std::conditional_t<std::is_const_v<Self>, const GameObject, GameObject>;
        return self.children_ | std::views::transform([](auto& item) -> Object* { return item.get(); });
    }
    [[nodiscard]] bool IsEnabled() const { return enabled_; }
    [[nodiscard]] bool IsActive() const { return active_ && !pending_; }
    void SetEnabled(bool enabled);
    GameObject& CreateChild(std::string name);
    void Reparent(GameObject* parent, ReparentPolicy policy);
    void Destroy();

    template <std::derived_from<Component> T, class... Args>
    T& AddComponent(Args&&... args)
    {
        CheckComponentEdit();
        auto item = std::make_unique<T>(std::forward<Args>(args)...);
        auto& result = *item;
        Component& component = result;
        if (component.GetTypeId() != TypeIdOf<T>()) throw std::invalid_argument("Incorrect reflected component ID");
        component.Record(result);
        refl::ForEachBaseView(result, [&](auto& base) { component.Record(base); });
        bool multiple = false;
        if constexpr (requires { T::kAllowMultiple; }) multiple = T::kAllowMultiple;
        Attach(std::move(item), multiple);
        return result;
    }

    template <std::derived_from<Component> T>
    [[nodiscard]] const T* FindComponent() const
    {
        const T* found{};
        for (auto& item : components_)
        {
            if (auto* match = item->As<const T>())
            {
                if (found) throw std::logic_error(name_ + ": ambiguous component lookup");
                found = match;
            }
        }
        return found;
    }

    template <std::derived_from<Component> T>
    [[nodiscard]] T* FindComponent()
    {
        return const_cast<T*>(std::as_const(*this).FindComponent<T>());
    }

    template <std::derived_from<Component> T>
    [[nodiscard]] const T& GetComponent() const
    {
        if (auto* value = FindComponent<T>()) return *value;
        throw std::logic_error(name_ + ": missing component " + std::string(refl::GetStaticTypeInfo<T>().type_name));
    }

    template <std::derived_from<Component> T>
    [[nodiscard]] T& GetComponent()
    {
        return const_cast<T&>(std::as_const(*this).GetComponent<T>());
    }

    template <std::derived_from<Component> T, class Self>
    [[nodiscard]] auto Components(this Self& self)
    {
        using Value = std::conditional_t<std::is_const_v<Self>, const T, T>;
        return self.components_ | std::views::transform([](auto& c) { return c->template As<Value>(); }) |
               std::views::filter([](auto* p) { return p != nullptr; });
    }

    void RemoveComponent(Component& component);
    template <std::derived_from<Component> T>
    void RemoveComponent()
    {
        RemoveComponent(GetComponent<T>());
    }

private:
    friend class Component;
    friend class World;
    friend class SpatialTransform;
    GameObject(World& world, GameObject* parent, std::string name);
    void Attach(std::unique_ptr<Component> item, bool multiple);
    void CheckEdit() const;
    void CheckComponentEdit() const;
    void InvalidatePose();
    void MarkPending();
    void RefreshActive(bool inherited);
    void Validate() const;
    void Activate();
    void Deactivate(bool stop);
    void Update(const FixedStep& step);
    [[nodiscard]] std::size_t Height() const;
    [[nodiscard]] std::size_t Depth() const;

    World& world_;
    GameObject* parent_;
    std::string name_;
    GameObjectHandle handle_;
    std::vector<std::unique_ptr<GameObject>> children_;
    std::vector<std::unique_ptr<Component>> components_;
    std::uint64_t last_attachment_{};
    bool pending_{};
    bool active_{};
    bool enabled_ = true;
};

template <class Self>
auto Component::Handle(this const Self& self)
{
    return ComponentHandle<Self>{self.Owner().Handle(), self.attachment_};
}

class World final
{
public:
    World();
    World(const World&) = delete;
    World& operator=(const World&) = delete;
    ~World() { Abort(); }

    GameObject& CreateObject(std::string name);
    template <class Self>
    [[nodiscard]] auto Roots(this Self& self)
    {
        using Object = std::conditional_t<std::is_const_v<Self>, const GameObject, GameObject>;
        return self.roots_ | std::views::transform([](auto& item) -> Object* { return item.get(); });
    }
    [[nodiscard]] GameObject* Find(GameObjectHandle handle) { return Resolve(handle); }
    [[nodiscard]] const GameObject* Find(GameObjectHandle handle) const { return Resolve(handle); }

    template <std::derived_from<Component> T>
    [[nodiscard]] const T* Find(ComponentHandle<T> handle) const
    {
        if (auto* owner = Find(handle.owner))
        {
            for (auto& item : owner->components_)
            {
                if (item->attachment_ == handle.attachment) return item->template As<const T>();
            }
        }
        return nullptr;
    }

    template <std::derived_from<Component> T>
    [[nodiscard]] T* Find(ComponentHandle<T> handle)
    {
        return const_cast<T*>(std::as_const(*this).Find(handle));
    }

    [[nodiscard]] std::uint64_t TickIndex() const { return tick_; }
    void PreparePreview();
    void Start();
    void Tick();
    void Stop();
    void Defer(std::move_only_function<void(World&)> edit);

private:
    [[nodiscard]] GameObject* Resolve(GameObjectHandle handle) const;
    friend class GameObject;
    friend class Component;
    using Objects = std::vector<std::unique_ptr<GameObject>>;
    struct Slot
    {
        GameObject* object{};
        std::uint64_t generation{1};
    };
    GameObject& Spawn(GameObject* parent, std::string name);
    void Retire(GameObject& object);
    void Abort() noexcept;
    void FlushRemovals();
    void Sweep(Objects& objects);
    void CheckEdit() const;
    void Synchronise(GameObject& root);

    std::uint64_t id_;
    std::vector<Slot> slots_;
    std::vector<std::size_t> free_;
    std::unordered_map<TypeId, const void*> component_types_;
    Objects roots_;
    std::vector<std::move_only_function<void(World&)>> deferred_;
    std::uint64_t tick_{};
    bool preview_{};
    bool running_{};
    bool stopped_{};
    bool dispatch_{};
    bool committing_{};
    bool removal_pending_{};
};

class SpatialTransform : public Component
{
public:
    KEKE_COMPONENT(SpatialTransform, Component, "63853AD5-55F8-43E0-8534-7FA1AF2C3E5C")
    using Frame = TransformFrame;
    [[nodiscard]] const Frame& WorldFrame() const;

protected:
    void Invalidate();
    Frame local_;
    edt::Vec3f scale_{1, 1, 1};

private:
    friend class GameObject;
    mutable Frame cache_;
    mutable bool dirty_ = true;
};

class Transform2D final : public SpatialTransform
{
public:
    KEKE_COMPONENT(Transform2D, SpatialTransform, "FBDA98B0-4856-4809-82D8-2BD0A89A0CA5")
    void SetLocalPose(edt::Vec3f position, Quaternion rotation, edt::Vec3f scale);
    void TranslateWorld(edt::Vec2f delta);
    void SetLocalPosition(edt::Vec2f p)
    {
        local_.position = {p, 0};
        Invalidate();
    }
    void TranslateLocal(edt::Vec2f delta) { SetLocalPosition(LocalPosition() + delta); }
    void SetLocalScale(edt::Vec2f scale)
    {
        scale_ = {scale, 1};
        Invalidate();
    }
    void SetLocalRotation(float radians);
    [[nodiscard]] edt::Vec2f LocalPosition() const { return {local_.position.x(), local_.position.y()}; }
    [[nodiscard]] edt::Vec2f WorldPosition() const
    {
        auto& p = WorldFrame().position;
        return {p.x(), p.y()};
    }
    [[nodiscard]] edt::Vec2f LocalScale() const { return {scale_.x(), scale_.y()}; }
    [[nodiscard]] float LocalRotation() const { return std::atan2(local_.x.y(), local_.x.x()); }
};

class Transform3D final : public SpatialTransform
{
public:
    KEKE_COMPONENT(Transform3D, SpatialTransform, "C87CEA2D-176A-4C3A-8439-9AAEEBCC4B91")
    void SetLocalPose(edt::Vec3f position, Quaternion rotation, edt::Vec3f scale)
    {
        local_ = Frame::From(position, Basis::Rotation(rotation));
        scale_ = scale;
        Invalidate();
    }
    void SetLocalPosition(edt::Vec3f p)
    {
        local_.position = p;
        Invalidate();
    }
    void TranslateLocal(edt::Vec3f delta) { SetLocalPosition(LocalPosition() + delta); }
    void SetLocalScale(edt::Vec3f scale)
    {
        scale_ = scale;
        Invalidate();
    }
    void SetLocalRotation(Quaternion rotation);
    [[nodiscard]] edt::Vec3f LocalPosition() const { return local_.position; }
    [[nodiscard]] edt::Vec3f WorldPosition() const { return WorldFrame().position; }
    [[nodiscard]] edt::Vec3f LocalScale() const { return scale_; }
};
}  // namespace keke
