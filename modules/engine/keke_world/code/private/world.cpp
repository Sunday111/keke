#include <algorithm>
#include <atomic>
#include <exception>
#include <format>
#include <keke_world/world.hpp>
#include <limits>

namespace keke
{
namespace detail
{
std::uint64_t ReserveHandleId()
{
    static std::atomic<std::uint64_t> next{1};
    auto value = next.load(std::memory_order_relaxed);
    while (value && !next.compare_exchange_weak(value, value + 1, std::memory_order_relaxed))
    {
    }
    if (!value) throw std::overflow_error("Handle IDs exhausted");
    return value;
}

template <>
const void* ComponentKey<Component>()
{
    static constexpr char token{};
    return &token;
}
template <>
const void* ComponentKey<SpatialTransform>()
{
    static constexpr char token{};
    return &token;
}
template <>
const void* ComponentKey<Transform2D>()
{
    static constexpr char token{};
    return &token;
}
template <>
const void* ComponentKey<Transform3D>()
{
    static constexpr char token{};
    return &token;
}
}  // namespace detail

namespace
{
constexpr std::size_t kMaxDepth = 512;

class ScopeFlag
{
public:
    explicit ScopeFlag(bool& flag) : flag_(flag)
    {
        if (std::exchange(flag_, true)) throw std::logic_error("Recursive world dispatch");
    }
    ~ScopeFlag() { flag_ = false; }
    ScopeFlag(const ScopeFlag&) = delete;
    ScopeFlag& operator=(const ScopeFlag&) = delete;

private:
    bool& flag_;
};

template <class Function>
void Dispatch(Component& component, Function&& function)
{
    try
    {
        function();
    }
    catch (const std::exception& e)
    {
        const auto& object = component.Owner();
        std::string path = object.Name();
        for (auto* parent = object.Parent(); parent; parent = parent->Parent())
        {
            path = std::format("{}/{}", parent->Name(), path);
        }
        throw std::runtime_error(
            path + " [" + std::string(component.TypeName()) + "] at tick " +
            std::to_string(object.GetWorld().TickIndex()) + ": " + e.what());
    }
}

class Cleanup
{
public:
    void Attempt(auto&& action)
    {
        try
        {
            action();
        }
        catch (...)
        {
            if (!failure_) failure_ = std::current_exception();
        }
    }
    void Finish() const
    {
        if (failure_) std::rethrow_exception(failure_);
    }

private:
    std::exception_ptr failure_;
};

const SpatialTransform* NearestTransform(const GameObject* node)
{
    for (; node; node = node->Parent())
    {
        if (auto* pose = node->FindComponent<SpatialTransform>()) return pose;
    }
    return nullptr;
}

template <class Function>
void VisitSpatialRoots(GameObject& object, const Function& visit)
{
    if (auto* pose = object.FindComponent<SpatialTransform>())
    {
        visit(*pose);
    }
    else
    {
        for (auto* child : object.Children()) VisitSpatialRoots(*child, visit);
    }
}

void CheckDimension(const SpatialTransform* parent, const SpatialTransform& child)
{
    if (parent && parent->GetTypeId() != child.GetTypeId())
    {
        throw std::invalid_argument("Cannot mix 2D and 3D transform ancestry");
    }
}

using Frame = SpatialTransform::Frame;
using edt::Vec3f;

}  // namespace

const SpatialTransform::Frame& SpatialTransform::WorldFrame() const
{
    if (dirty_)
    {
        cache_ = Frame::From(local_.position, local_.Axes().Scaled(scale_));
        if (auto* ancestor = NearestTransform(Owner().Parent())) cache_ = ancestor->WorldFrame().Compose(cache_);
        dirty_ = false;
    }
    return cache_;
}

void SpatialTransform::Invalidate()
{
    if (dirty_) return;
    dirty_ = true;
    for (auto* child : Owner().Children()) child->InvalidatePose();
}

void GameObject::InvalidatePose()
{
    VisitSpatialRoots(*this, [](SpatialTransform& transform) { transform.Invalidate(); });
}

void Transform2D::SetLocalPose(Vec3f position, Quaternion rotation, Vec3f scale)
{
    const auto q = rotation.Normalized();
    if (std::abs(q.xyz.x()) > 1.e-6f || std::abs(q.xyz.y()) > 1.e-6f)
    {
        throw std::invalid_argument("2D rotation must be about Z");
    }
    local_ = Frame::From({position.x(), position.y(), 0}, Basis::Planar(2.f * std::atan2(q.xyz.z(), q.w)));
    scale_ = {scale.x(), scale.y(), 1};
    Invalidate();
}

void Transform2D::TranslateWorld(edt::Vec2f delta)
{
    if (const auto* parent = NearestTransform(Owner().Parent()))
    {
        const auto local = parent->WorldFrame().Axes().Inverse().Vector({delta, 0});
        delta = {local.x(), local.y()};
    }
    TranslateLocal(delta);
}

void Transform2D::SetLocalRotation(float radians)
{
    local_ = Frame::From(local_.position, Basis::Planar(radians));
    Invalidate();
}

void Transform3D::SetLocalRotation(Quaternion rotation)
{
    local_ = Frame::From(local_.position, Basis::Rotation(rotation));
    Invalidate();
}

World::World() : id_(detail::ReserveHandleId()) {}

World::~World()
{
    Abort();
}

void World::Abort() noexcept
{
    try
    {
        Stop();
    }
    catch (...)
    {
    }
}

void World::CheckEdit() const
{
    if (dispatch_) throw std::logic_error("Use World::Defer during a callback");
    if (stopped_) throw std::logic_error("World already stopped");
}

GameObject::GameObject(World& world, GameObject* parent, std::string name)
    : world_(world),
      parent_(parent),
      name_(std::move(name)),
      active_(!parent || parent->IsActive())
{
}

void GameObject::CheckEdit() const
{
    world_.CheckEdit();
    if (pending_) throw std::logic_error(name_ + ": object is pending destruction");
}

void GameObject::CheckComponentEdit() const
{
    CheckEdit();
    if (world_.running_ && !world_.committing_)
    {
        throw std::logic_error("Use World::Defer to add or remove components after Start");
    }
}

std::size_t GameObject::Depth() const
{
    std::size_t result = 1;
    for (auto* node = parent_; node; node = node->parent_) ++result;
    return result;
}

std::size_t GameObject::Height() const
{
    std::size_t result = 1;
    for (auto& child : children_) result = std::max(result, 1 + child->Height());
    return result;
}

GameObject& World::Spawn(GameObject* parent, std::string name)
{
    CheckEdit();
    if (parent && parent->Depth() >= kMaxDepth) throw std::length_error("Hierarchy depth exceeded");
    auto object = std::unique_ptr<GameObject>(new GameObject(*this, parent, std::move(name)));
    auto& target = parent ? parent->children_ : roots_;
    const bool reuse = !free_.empty();
    if (!reuse) slots_.emplace_back();
    const auto index = reuse ? free_.back() : slots_.size() - 1;
    auto& slot = slots_[index];
    object->handle_ = {.world = id_, .slot = index, .generation = slot.generation};
    target.push_back(std::move(object));
    if (reuse) free_.pop_back();
    slot.object = target.back().get();
    return *slot.object;
}

GameObject& World::CreateObject(std::string name)
{
    return Spawn(nullptr, std::move(name));
}
GameObject& GameObject::CreateChild(std::string name)
{
    CheckEdit();
    return world_.Spawn(this, std::move(name));
}

GameObject* World::Resolve(GameObjectHandle handle) const
{
    if (handle.world != id_ || handle.slot >= slots_.size()) return nullptr;
    auto& slot = slots_[handle.slot];
    return slot.generation == handle.generation && slot.object && !slot.object->pending_ ? slot.object : nullptr;
}

void GameObject::Reparent(GameObject* parent, ReparentPolicy policy)
{
    CheckEdit();
    if (parent == parent_) return;
    if (parent)
    {
        if (&parent->world_ != &world_) throw std::invalid_argument("Cannot move between worlds");
        parent->CheckEdit();
        for (auto* ancestor = parent; ancestor; ancestor = ancestor->parent_)
        {
            if (ancestor == this) throw std::invalid_argument("Hierarchy cycle");
        }
        if (parent->Depth() + Height() > kMaxDepth) throw std::length_error("Hierarchy depth exceeded");
    }
    const auto* target_pose = NearestTransform(parent);
    std::vector<std::pair<SpatialTransform*, LocalPose>> edits;
    VisitSpatialRoots(
        *this,
        [&](SpatialTransform& pose)
        {
            CheckDimension(target_pose, pose);
            if (policy == ReparentPolicy::KeepWorld && target_pose != NearestTransform(parent_))
            {
                edits.emplace_back(
                    &pose,
                    RelativePose(target_pose ? target_pose->WorldFrame() : Frame{}, pose.WorldFrame()));
            }
        });
    auto& source = parent_ ? parent_->children_ : world_.roots_;
    auto& dest = parent ? parent->children_ : world_.roots_;
    auto it = std::ranges::find(source, this, &std::unique_ptr<GameObject>::get);
    dest.push_back(std::move(*it));
    source.erase(it);
    parent_ = parent;
    for (auto& [pose, value] : edits)
    {
        pose->local_ = TransformFrame::From(value.basis.position, Basis::Rotation(value.Rotation()));
        pose->scale_ = value.scale;
    }
    InvalidatePose();
    world_.Synchronise(*this);
}

void GameObject::Attach(std::unique_ptr<Component> item, bool multiple)
{
    for (const auto& view : item->views_)
    {
        const auto existing = world_.component_types_.find(view.id);
        if (existing != world_.component_types_.end() && existing->second != view.key)
        {
            throw std::invalid_argument("Conflicting component GUID");
        }
    }
    if (!multiple)
    {
        for (auto& existing : components_)
        {
            if (existing->GetTypeId() == item->GetTypeId())
            {
                throw std::invalid_argument(name_ + ": duplicate component");
            }
        }
    }
    if (last_attachment_ == std::numeric_limits<std::uint64_t>::max())
    {
        throw std::overflow_error("Attachment IDs exhausted");
    }
    auto* pose = item->As<SpatialTransform>();
    if (pose)
    {
        if (FindComponent<SpatialTransform>()) throw std::invalid_argument(name_ + ": multiple transforms");
        CheckDimension(NearestTransform(parent_), *pose);
        for (auto& child : children_)
        {
            VisitSpatialRoots(*child, [&](SpatialTransform& desc) { CheckDimension(pose, desc); });
        }
    }
    for (const auto& view : item->views_) world_.component_types_.try_emplace(view.id, view.key);
    item->attachment_ = ++last_attachment_;
    item->owner_ = this;
    components_.push_back(std::move(item));
    if (pose)
    {
        for (auto& child : children_) child->InvalidatePose();
    }
}

void GameObject::RemoveComponent(Component& component)
{
    CheckComponentEdit();
    if (&component.Owner() != this) throw std::invalid_argument("Wrong component owner");
    {
        ScopeFlag dispatch(world_.dispatch_);
        if (std::exchange(component.active_, false)) Dispatch(component, [&] { component.OnDisable(); });
        if (std::exchange(component.started_, false)) Dispatch(component, [&] { component.OnStop(); });
    }
    const bool spatial = component.As<SpatialTransform>() != nullptr;
    components_.erase(std::ranges::find(components_, &component, &std::unique_ptr<Component>::get));
    if (spatial) InvalidatePose();
}

void Component::SetEnabled(bool enabled)
{
    Owner().CheckEdit();
    if (enabled_ == enabled) return;
    enabled_ = enabled;
    Owner().world_.Synchronise(Owner());
}

bool Component::IsActive() const
{
    return Owner().IsActive() && (active_ || (enabled_ && Owner().GetWorld().preview_));
}

void GameObject::SetEnabled(bool enabled)
{
    CheckEdit();
    if (enabled_ == enabled) return;
    enabled_ = enabled;
    world_.Synchronise(*this);
}

void GameObject::RefreshActive(bool inherited)
{
    active_ = inherited && enabled_ && !pending_;
    for (auto& child : children_) child->RefreshActive(active_);
}

void GameObject::Validate() const
{
    if (pending_) return;
    for (auto& item : components_) Dispatch(*item, [&] { item->Validate(); });
    for (auto& child : children_) child->Validate();
}

void GameObject::Activate()
{
    if (!IsActive()) return;
    for (auto& item : components_)
    {
        if (!item->enabled_ || item->active_) continue;
        if (!std::exchange(item->started_, true)) Dispatch(*item, [&] { item->OnStart(); });
        if (pending_) return;
        item->active_ = true;
        Dispatch(*item, [&] { item->OnEnable(); });
        if (pending_) return;
    }
    for (auto& child : children_) child->Activate();
}

void GameObject::Deactivate(bool stop)
{
    if (pending_ && !stop) return;
    Cleanup cleanup;
    for (auto& child : children_ | std::views::reverse) cleanup.Attempt([&] { child->Deactivate(stop); });
    for (auto& item : components_ | std::views::reverse)
    {
        if ((stop || !IsActive() || !item->enabled_) && std::exchange(item->active_, false))
        {
            cleanup.Attempt([&] { Dispatch(*item, [&] { item->OnDisable(); }); });
        }
        if (stop && std::exchange(item->started_, false))
        {
            cleanup.Attempt([&] { Dispatch(*item, [&] { item->OnStop(); }); });
        }
    }
    cleanup.Finish();
}

void World::Synchronise(GameObject& root)
{
    root.RefreshActive(!root.parent_ || root.parent_->IsActive());
    if (!running_ || committing_) return;
    ScopeFlag guard(dispatch_);
    root.Deactivate(false);
    root.Activate();
}

void GameObject::Update(const FixedStep& step)
{
    if (!IsActive()) return;
    for (auto& item : components_)
    {
        if (item->active_) Dispatch(*item, [&] { item->OnFixedUpdate(step); });
        if (pending_) return;
    }
    for (auto& child : children_) child->Update(step);
}

void GameObject::MarkPending()
{
    pending_ = true;
    for (auto& child : children_) child->MarkPending();
}

void GameObject::Destroy()
{
    if (pending_ || world_.stopped_) return;
    MarkPending();
    world_.removal_pending_ = true;
    if (!world_.dispatch_ && !world_.committing_) world_.FlushRemovals();
}

void World::Retire(GameObject& object)
{
    for (auto& child : object.children_) Retire(*child);
    auto& slot = slots_[object.handle_.slot];
    slot.object = nullptr;
    if (++slot.generation) free_.push_back(object.handle_.slot);
}

void World::FlushRemovals()
{
    if (!removal_pending_) return;
    ScopeFlag guard(dispatch_);
    // Stop callbacks can mark an earlier sibling or ancestor for destruction.
    Cleanup cleanup;
    while (std::exchange(removal_pending_, false)) cleanup.Attempt([&] { Sweep(roots_); });
    cleanup.Finish();
}

void World::Sweep(Objects& objects)
{
    Cleanup cleanup;
    bool removed = false;
    for (auto& object : objects)
    {
        if (object->pending_)
        {
            cleanup.Attempt([&] { object->Deactivate(true); });
            Retire(*object);
            removed = true;
        }
        else if (!object->children_.empty())
        {
            cleanup.Attempt([&] { Sweep(object->children_); });
        }
    }
    // Compact only retired slots. A newly pending sibling still needs its callbacks.
    if (removed) std::erase_if(objects, [this](const auto& object) { return !slots_[object->handle_.slot].object; });
    cleanup.Finish();
}

void World::PreparePreview()
{
    CheckEdit();
    if (running_ || committing_) throw std::logic_error("Cannot preview a running world");
    ScopeFlag guard(dispatch_);
    for (auto& root : roots_) root->Validate();
    preview_ = true;
}

void World::Start()
{
    CheckEdit();
    if (committing_ || running_) throw std::logic_error("World already started");
    preview_ = false;
    running_ = true;
    try
    {
        ScopeFlag guard(dispatch_);
        for (auto& root : roots_) root->Validate();
        for (auto& root : roots_) root->Activate();
    }
    catch (...)
    {
        Abort();
        throw;
    }
}

void World::Defer(std::move_only_function<void(World&)> edit)
{
    if (!edit) throw std::invalid_argument("Empty edit");
    if (!stopped_) deferred_.push_back(std::move(edit));
}

void World::Tick()
{
    CheckEdit();
    if (committing_) throw std::logic_error("Cannot tick at the edit boundary");
    if (!running_) Start();
    try
    {
        {
            ScopeFlag guard(dispatch_);
            const FixedStep step(++tick_);
            for (auto& root : roots_) root->Update(step);
        }
        if (!deferred_.empty())
        {
            auto commands = std::move(deferred_);
            deferred_.clear();
            {
                ScopeFlag commit(committing_);
                for (auto& edit : commands) edit(*this);
            }
            {
                ScopeFlag guard(dispatch_);
                for (auto& root : roots_) root->Validate();
            }
            for (auto& root : roots_) Synchronise(*root);
        }
        FlushRemovals();
    }
    catch (...)
    {
        Abort();
        throw;
    }
}

void World::Stop()
{
    if (stopped_) return;
    CheckEdit();
    if (committing_) throw std::logic_error("Cannot stop at the edit boundary");
    preview_ = false;
    stopped_ = true;
    running_ = false;
    ScopeFlag guard(dispatch_);
    Cleanup cleanup;
    for (auto& root : roots_ | std::views::reverse) cleanup.Attempt([&] { root->Deactivate(true); });
    deferred_.clear();
    slots_.clear();
    roots_.clear();
    cleanup.Finish();
}
}  // namespace keke
