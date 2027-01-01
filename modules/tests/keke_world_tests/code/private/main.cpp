#include <cmath>
#include <iostream>
#include <keke_world/world.hpp>
#include <source_location>
#include <stdexcept>
#include <string>

namespace keke::tests
{
namespace
{
using enum keke::ReparentPolicy;

void Check(bool ok, std::source_location at = std::source_location::current())
{
    if (!ok) throw std::runtime_error("World invariant failed at line " + std::to_string(at.line()));
}

void Near(float actual, float expected, std::source_location at = std::source_location::current())
{
    Check(std::abs(actual - expected) < 0.0001f, at);
}

template <class Callable>
void Reject(Callable&& bad, std::source_location at = std::source_location::current())
{
    try
    {
        bad();
    }
    catch (const std::logic_error&)
    {
        return;
    }
    Check(false, at);
}

struct Probe final : Component
{
    KEKE_COMPONENT(Probe, Component, "3926BF2A-D2A8-4EA4-94FC-27D5086660F8")
    explicit Probe(std::string& trace) : log(trace) {}
    std::string& log;
    void OnStart() override { log += Owner().Name() + "+"; }
    void OnEnable() override { log += Owner().Name() + ">"; }
    void OnFixedUpdate(const FixedStep&) override { log += Owner().Name() + "."; }
    void OnDisable() override { log += Owner().Name() + "<"; }
    void OnStop() override { log += Owner().Name() + "-"; }
};

struct Drift final : Component
{
    KEKE_COMPONENT(Drift, Component, "63F031FD-2EE5-469A-8A05-431334324AB6")
    float speed = 3;
    void Validate() const override { (void)Owner().GetComponent<Transform2D>(); }
    void OnFixedUpdate(const FixedStep& step) override
    {
        Check(step.Index() == Owner().GetWorld().TickIndex());
        Owner().GetComponent<Transform2D>().TranslateLocal({speed * step.Seconds(), 0.f});
    }
};

static_assert(std::same_as<decltype(std::declval<const GameObject&>().FindComponent<Drift>()), const Drift*>);
static_assert(std::same_as<decltype(std::declval<const World&>().Roots().front()), const GameObject*>);
static_assert(std::same_as<decltype(std::declval<const GameObject&>().Children().front()), const GameObject*>);
static_assert(!std::convertible_to<ComponentHandle<Drift>, ComponentHandle<Transform2D>>);

void TestDrift()
{
    std::string callbacks;
    {
        World preview;
        auto& probe = preview.CreateObject("Preview").AddComponent<Probe>(callbacks);
        preview.PreparePreview();
        Check(probe.IsActive());
    }
    Check(callbacks.empty());
    World world;
    auto& parent = world.CreateObject("Orchard");
    auto& child = parent.CreateChild("Basket");
    auto& pose = child.AddComponent<Transform2D>();
    child.AddComponent<Drift>();
    world.Start();
    for (int i = 0; i < 60; ++i) world.Tick();
    Near(pose.WorldPosition().x(), 3);
    Check(world.TickIndex() == 60);
    world.Stop();
    world.Stop();
    Reject([&] { world.Tick(); });
}

void TestLantern()
{
    std::string events;
    World world;
    auto& room_a = world.CreateObject("A");
    auto& room_b = world.CreateObject("B");
    auto& lamp = room_a.CreateChild("L");
    auto& lens = lamp.CreateChild("X");
    auto& sparkle = lens.CreateChild("S");
    auto& a = room_a.AddComponent<Transform2D>();
    auto& b = room_b.AddComponent<Transform2D>();
    auto& l = lamp.AddComponent<Transform2D>();
    auto& x = lens.AddComponent<Transform2D>();
    a.SetLocalPosition({10, 0});
    b.SetLocalPosition({30, 0});
    l.SetLocalPosition({2, 0});
    x.SetLocalPosition({1, 0});
    for (auto* node : {&room_a, &lamp, &lens}) node->AddComponent<Probe>(events);
    auto& disabled = sparkle.AddComponent<Probe>(events);
    disabled.SetEnabled(false);
    world.Start();
    Check(events == "A+A>L+L>X+X>");
    events.clear();
    Near(x.WorldPosition().x(), 13);
    a.SetLocalPosition({11, 0});
    Near(x.WorldPosition().x(), 14);
    a.SetLocalPosition({10, 0});
    const auto lens_id = lens.Handle();
    const auto pose_id = x.Handle();
    lamp.Reparent(&room_b, KeepWorld);
    Near(l.LocalPosition().x(), -18);
    Near(x.WorldPosition().x(), 13);
    Check(world.Find(lens_id) == &lens && world.Find(pose_id) == &x);
    lamp.Reparent(&room_a, KeepWorld);
    lamp.Reparent(&room_b, KeepLocal);
    Near(x.WorldPosition().x(), 33);
    lamp.Reparent(&room_a, KeepLocal);
    Reject([&] { room_a.Reparent(&lens, KeepLocal); });
    Check(room_a.Parent() == nullptr && lamp.Parent() == &room_a);
    b.SetLocalScale({1, 0});
    Reject([&] { lamp.Reparent(&room_b, KeepWorld); });
    b.SetLocalScale({1, 2});
    l.SetLocalRotation(0.7f);
    Reject([&] { lamp.Reparent(&room_b, KeepWorld); });
    l.SetLocalRotation(0);
    lamp.Reparent(&room_b, KeepWorld);
    Near(x.WorldPosition().x(), 13);
    lamp.Reparent(&room_a, KeepWorld);
    Check(events.empty());
    room_a.SetEnabled(false);
    Check(!lamp.IsActive() && lens.IsEnabled());
    Check(events == "X<L<A<");
    events.clear();
    room_a.SetEnabled(true);
    Check(events == "A>L>X>" && !disabled.IsEnabled());
    events.clear();
    room_a.SetEnabled(false);
    lamp.Reparent(&room_b, KeepWorld);
    Check(events == "X<L<A<L>X>");
    events.clear();
    world.Stop();
    Check(events == "X<X-L<L-A-");
    Check(!world.Find(lens_id) && !world.Find(pose_id));
}

void TestWorldMovement()
{
    World world;
    auto& parent = world.CreateObject("Parent");
    auto& pose = parent.AddComponent<Transform2D>();
    pose.SetLocalPose({2, 1, 0}, {.xyz = {0, 0, 1}, .w = 1}, {2, 3, 1});
    auto& child = parent.CreateChild("Child").AddComponent<Transform2D>();
    child.SetLocalPosition({1, 0});
    Near(child.WorldPosition().y(), 3);
    child.TranslateWorld({3, 2});
    Near(child.WorldPosition().x(), 5);
    Near(child.WorldPosition().y(), 5);
    Reject([&] { child.SetLocalPose({}, {.xyz = {1, 0, 0}, .w = 1}, {1, 1, 1}); });
}

void TestSpatialGroups()
{
    World world;
    auto& root = world.CreateObject("Room");
    auto& group = root.CreateChild("Group");
    auto& lamp = group.CreateChild("Light");
    auto& point = lamp.AddComponent<Transform3D>();
    point.SetLocalPosition({5, 0, 0});
    Near(point.WorldPosition().x(), 5);
    auto& parent = root.AddComponent<Transform3D>();
    parent.SetLocalRotation({.xyz = {0, 0, 1}, .w = 1});
    Near(point.WorldPosition().x(), 0);
    Near(point.WorldPosition().y(), 5);
    group.Reparent(nullptr, KeepWorld);
    Near(point.WorldPosition().y(), 5);
    Reject([&] { group.AddComponent<Transform2D>(); });
    auto& flat = world.CreateObject("Flat");
    flat.AddComponent<Transform2D>();
    Reject([&] { group.Reparent(&flat, KeepLocal); });
    Check(group.Parent() == nullptr);
    group.Reparent(&root, KeepWorld);
    root.RemoveComponent<Transform3D>();
    Near(point.WorldPosition().x(), 5);
}

struct Repeat final : Component
{
    KEKE_COMPONENT(Repeat, Component, "761048FA-C05A-4311-B20C-031D604AD908")
    static constexpr bool kAllowMultiple = true;
};

void TestHandles()
{
    ComponentHandle<Drift> stale;
    {
        World first;
        stale = first.CreateObject("Before").AddComponent<Drift>().Handle();
    }
    World second;
    second.CreateObject("After").AddComponent<Drift>();
    Check(!second.Find(stale.owner) && !second.Find(stale));

    World world, other;
    auto& node = world.CreateObject("Object");
    auto old = node.AddComponent<Drift>().Handle();
    Reject([&] { node.AddComponent<Drift>(); });
    node.RemoveComponent<Drift>();
    node.AddComponent<Drift>();
    Check(!world.Find(old));
    const auto multiple = node.AddComponent<Repeat>().Handle();
    node.AddComponent<Repeat>();
    Reject([&] { (void)node.FindComponent<Repeat>(); });
    Check(std::ranges::distance(node.Components<Repeat>()) == 2);
    node.RemoveComponent(*world.Find(multiple));
    Check(!world.Find(multiple) && node.FindComponent<Repeat>());
    auto& foreign = other.CreateObject("Foreign");
    Reject([&] { node.Reparent(&foreign, KeepLocal); });
    auto handle = node.Handle();
    Check(!other.Find(handle));
    node.Destroy();
    auto& replacement = world.CreateObject("Replacement");
    Check(replacement.Handle().slot == handle.slot && !world.Find(handle));
}

struct Destroyer final : Component
{
    KEKE_COMPONENT(Destroyer, Component, "C183E613-5F74-4748-94E2-FB7F69A20421")
    void OnFixedUpdate(const FixedStep&) override
    {
        auto& world = Owner().GetWorld();
        auto handle = Owner().Handle();
        world.Defer(
            [handle](World& w)
            {
                Check(!w.Find(handle));
                auto& child = w.CreateObject("Replacement");
                child.AddComponent<Transform2D>();
                child.AddComponent<Drift>();
            });
        Reject([&] { Owner().CreateChild("Unsafe"); });
        Owner().Destroy();
        Owner().Destroy();
        Check(!world.Find(handle));
    }
};

void TestDeferred()
{
    std::string events;
    World world;
    auto& node = world.CreateObject("A");
    node.AddComponent<Destroyer>();
    node.AddComponent<Probe>(events);
    auto& child = node.CreateChild("B");
    child.AddComponent<Probe>(events);
    const auto old = child.Handle();
    world.Tick();
    Check(events == "A+A>B+B>B<B-A<A-");
    Check(!world.Find(old));
    Check(world.Roots().size() == 1);
    auto& pose = world.Roots().front()->GetComponent<Transform2D>();
    Near(pose.WorldPosition().x(), 0);
    world.Tick();
    Near(pose.WorldPosition().x(), .05f);
}

struct OtherBase
{
    virtual ~OtherBase() = default;
    int value{};
};

struct Behaviour : Component
{
    KEKE_COMPONENT(Behaviour, Component, "7F042D57-E13A-42C2-9F89-79D0924A33DF")
};

struct Adjusted final : OtherBase, Behaviour
{
    KEKE_COMPONENT(Adjusted, Behaviour, "82E71BA4-27ED-4E40-8AA7-892CE9631B03")
};

struct Conflicting final : Component
{
    KEKE_COMPONENT(Conflicting, Component, "82E71BA4-27ED-4E40-8AA7-892CE9631B03")
};

template <class T>
auto LocalType()
{
    struct Local final : Component
    {
        KEKE_COMPONENT(Local, Component, "C978DB3B-7D92-43DE-B3FF-B06583AAE722")
    };
    return std::type_identity<Local>{};
}

void TestReflectedViews()
{
    World world;
    auto& node = world.CreateObject("Adjusted");
    struct FalseTransform final : Component
    {
        KEKE_COMPONENT(FalseTransform, Component, "63853AD5-55F8-43E0-8534-7FA1AF2C3E5C")
    };
    Reject([&] { node.AddComponent<FalseTransform>(); });
    auto& other = world.CreateObject("Other");
    other.AddComponent<Transform2D>();
    other.AddComponent<decltype(LocalType<int>())::type>();
    Reject([&] { (void)other.FindComponent<decltype(LocalType<float>())::type>(); });
    struct Local final : Component
    {
        KEKE_COMPONENT(Local, Component, "C978DB3B-7D92-43DE-B3FF-B06583AAE722")
    };
    Reject([&] { (void)other.FindComponent<Local>(); });
    Reject([&] { node.AddComponent<Local>(); });
    auto& item = node.AddComponent<Adjusted>();
    Behaviour& behaviour = item;
    Component& component = behaviour;
    Check(component.GetTypeId() == TypeIdOf<Adjusted>());
    Check(node.FindComponent<Adjusted>() == &item);
    Check(node.FindComponent<Behaviour>() == &behaviour);
    Check(std::as_const(node).FindComponent<Component>() == &component);
    Check(std::as_const(node).Components<Behaviour>().front() == &behaviour);
    const auto handle = behaviour.Handle();
    Check(world.Find(handle) == &behaviour);
    Reject([&] { node.AddComponent<Conflicting>(); });
    Reject([&] { (void)node.FindComponent<Conflicting>(); });
    node.RemoveComponent(component);
    Check(!world.Find(handle) && !node.FindComponent<Behaviour>());
}

void TestLiveComponentChanges()
{
    World world;
    auto& node = world.CreateObject("Basket");
    const auto basket = node.Handle();
    world.Start();
    Reject([&] { node.AddComponent<Drift>(); });
    Check(!node.FindComponent<Drift>());

    world.Defer(
        [basket](World& current)
        {
            auto* object = current.Find(basket);
            object->AddComponent<Drift>();
            object->AddComponent<Transform2D>();
        });
    world.Tick();
    Check(node.GetComponent<Drift>().IsActive());
    Reject([&] { node.RemoveComponent<Transform2D>(); });
    Check(node.FindComponent<Transform2D>());
    world.Defer([basket](World& current) { current.Find(basket)->RemoveComponent<Transform2D>(); });
    std::string error;
    try
    {
        world.Tick();
    }
    catch (const std::runtime_error& e)
    {
        error = e.what();
    }
    Check(error.contains("Basket") && error.contains("tick 2") && world.Roots().empty());
}

struct Fault final : Component
{
    KEKE_COMPONENT(Fault, Component, "0419CA81-5BBE-491F-B01D-B4B129959623")
    void OnFixedUpdate(const FixedStep&) override { throw std::runtime_error("unavailable"); }
    void OnDisable() override { throw std::runtime_error("teardown error"); }
};

void TestBatchedRemoval()
{
    struct RetireSibling final : Component
    {
        KEKE_COMPONENT(RetireSibling, Component, "68C7D624-08A0-4527-AFC8-1885E37A3C7F")
        GameObjectHandle target;
        void OnStop() override
        {
            if (auto* sibling = Owner().GetWorld().Find(target)) sibling->Destroy();
        }
    };
    std::string events;
    World world;
    auto& root = world.CreateObject("Root");
    std::vector<GameObjectHandle> handles;
    for (auto name : {"A", "B", "C", "D", "E", "F"})
    {
        auto& child = root.CreateChild(name);
        handles.push_back(child.Handle());
        child.AddComponent<Probe>(events);
        if (child.Name() == "D") child.AddComponent<RetireSibling>().target = handles.front();
    }
    world.Start();
    events.clear();
    world.Defer(
        [&](World& current)
        {
            for (auto index : {1u, 3u, 5u}) current.Find(handles[index])->Destroy();
        });
    world.Tick();
    Check(events.ends_with("B<B-D<D-F<F-A<A-"));
    Check(
        root.Children().size() == 2 && root.Children().front()->Name() == "C" && root.Children().back()->Name() == "E");
    for (auto index : {0u, 1u, 3u, 5u}) Check(!world.Find(handles[index]));
    for (auto index : {2u, 4u}) Check(world.Find(handles[index])->Parent() == &root);
}

void TestFaults()
{
    std::string events;
    World broken;
    auto& root = broken.CreateObject("Missing");
    root.AddComponent<Probe>(events);
    root.CreateChild("Child").AddComponent<Drift>();
    std::string error;
    try
    {
        broken.Start();
    }
    catch (const std::runtime_error& e)
    {
        error = e.what();
    }
    Check(error.contains("Missing/Child") && error.contains("tick 0") && events.empty());

    World world;
    world.CreateObject("A").AddComponent<Probe>(events);
    world.CreateObject("B").AddComponent<Fault>();
    try
    {
        world.Tick();
    }
    catch (const std::runtime_error& e)
    {
        error = e.what();
    }
    Check(error.contains("tick 1") && error.contains("unavailable"));

    World direct;
    auto& doomed = direct.CreateObject("Doomed");
    doomed.AddComponent<Fault>();
    const auto old = doomed.Handle();
    direct.Start();
    error.clear();
    try
    {
        doomed.Destroy();
    }
    catch (const std::runtime_error& e)
    {
        error = e.what();
    }
    Check(error.contains("teardown error") && direct.Roots().empty());
    auto& replacement = direct.CreateObject("Replacement");
    Check(!direct.Find(old) && direct.Find(replacement.Handle()) == &replacement);
    Check(world.Roots().empty() && events == "A+A>A.A<A-");
}
}  // namespace

}  // namespace keke::tests

int main()
{
    try
    {
        keke::tests::TestDrift();
        keke::tests::TestLantern();
        keke::tests::TestWorldMovement();
        keke::tests::TestSpatialGroups();
        keke::tests::TestHandles();
        keke::tests::TestDeferred();
        keke::tests::TestReflectedViews();
        keke::tests::TestLiveComponentChanges();
        keke::tests::TestBatchedRemoval();
        keke::tests::TestFaults();
        std::cout << "World tests passed\n";
        return 0;
    }
    catch (const std::exception& e)
    {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
