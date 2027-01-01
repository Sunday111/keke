#include <iostream>
#include <keke_spatial_2d/spatial.hpp>
#include <keke_spatial_3d/spatial.hpp>
#include <random>
#include <source_location>

namespace keke::tests
{
namespace
{
using V2 = edt::Vec2f;
using V3 = edt::Vec3f;

void Check(bool ok, std::source_location location = std::source_location::current())
{
    if (!ok) throw std::runtime_error("Spatial check failed at line " + std::to_string(location.line()));
}

void Near(float a, float b, std::source_location location = std::source_location::current())
{
    Check(std::abs(a - b) < .001f, location);
}

void Test2D()
{
    Spatial2D scene;
    auto key = scene.AddBox({}, {-3, -1}, {1, 1});
    auto ray = scene.Raycast({-10, -1}, {2, 0}, 50);
    Check(ray && ray->key == key);
    Near(ray->distance, 6);
    Near(ray->normal.x(), -1);
    Check(!scene.Raycast({-10, 1}, {1, 0}, 10));
    auto corner = scene.Sweep({-6, .3f}, .5f, {8, 0});
    Check(corner.has_value());
    Near(corner->distance, 1.6f);
    Near(corner->point.x(), -4);
    Near(corner->normal.y(), .6f);
    Check(!scene.Sweep({-6, .3f}, .5f, {1.55f, 0}));
    Check(!scene.Sweep({-6, .6f}, .5f, {8, 0}));
    auto inside = scene.Sweep({-3, -1}, .5f, {});
    Check(inside && std::abs(inside->distance) < 1.e-6f);
    Near(inside->penetration, 1.5f);
    auto separated = scene.MoveAndSlide({-3, -1}, .5f, {});
    Check(!separated.blocked && separated.contacts == 1);
    Near(separated.position.x(), -1.5f);
    auto fast = scene.MoveAndSlide({-10, -1}, .5f, {10000, 0});
    Near(fast.position.x(), -4.5f);
    Check(SweptContact({-1, 0}, {1, 0}, .2f));
    Check(!SweptContact({-1, .21f}, {1, .21f}, .2f));
    auto circle = scene.AddCircle({}, {-3, -1}, .5f);
    auto tangent = scene.Sweep({-3, 1}, .5f, {0, -4});
    Check(tangent && tangent->key == key);
    std::array<Spatial2D::Hit, 1> hits;
    auto count = scene.Overlap({-3, -1}, 1, hits);
    Check(count.overflow && count.written == 1 && hits[0].key == key);
    scene.Remove(key);
    auto hit = scene.Raycast({-6, -.5f}, {1, 0}, 4);
    Check(hit && hit->key == circle);
    Near(hit->distance, 3);
    bool rejected = false;
    try
    {
        scene.Raycast({}, {0, 1}, std::numeric_limits<float>::infinity());
    }
    catch (const std::invalid_argument&)
    {
        rejected = true;
    }
    Check(rejected);
}

void Test3D()
{
    Spatial3D scene;
    scene.AddBox({}, {3, 0, 0}, {1, 10, 10});
    auto wall = scene.AddBox({}, {0, 4, 0}, {10, 1, 10});
    auto floor = scene.AddBox({}, {0, 0, -1}, {20, 20, .1f});
    auto slide = scene.MoveAndSlide({}, .25f, {10, 1, 0});
    Near(slide.position.x(), 1.75f);
    Near(slide.position.y(), 1);
    auto corner = scene.MoveAndSlide({}, .25f, {10, 10, 0});
    Near(corner.position.x(), 1.75f);
    Near(corner.position.y(), 2.75f);
    Check(corner.contacts == 2 && !corner.blocked);
    auto ray = scene.Raycast({}, {0, 0, -1}, 5);
    Check(ray && ray->key == floor);
    Near(ray->distance, .9f);
    scene.Update(wall, {0, 30, 0});
    auto sphere = scene.AddSphere({}, {0, 4, 0}, .5f, {.dynamic = true});
    auto sweep = scene.Sweep({}, .5f, {0, 10, 0});
    Check(sweep && sweep->key == sphere);
    Near(sweep->distance, 3);
    const auto rebuilds = scene.Stats().rebuilds;
    scene.Update(sphere, {0, 14, 0});
    Check(!scene.Sweep({}, .5f, {0, 10, 0}));
    Check(scene.Stats().rebuilds == rebuilds);

    Spatial3D vault;
    vault.AddBox({}, {6, 5.5f, 1.5f}, {6, .5f, 2});
    vault.AddBox({}, {12, 3.1f, 1.5f}, {.25f, 1.9f, 2});
    auto release = vault.MoveAndSlide({11.47f, 4.71998f, 1.5f}, .28f, {0, -.066f, 0});
    Near(release.position.y(), 4.65398f);
    Check(!release.blocked);

    Spatial3D trapped;
    trapped.AddBox({}, {1, 0, 0}, {.9f, 1, 1});
    trapped.AddBox({}, {-1, 0, 0}, {.9f, 1, 1});
    auto blocked = trapped.MoveAndSlide({}, .3f, {});
    Check(blocked.blocked && blocked.contacts == 4);
}

void TestShapeOwnership()
{
    Spatial2D first, second;
    Spatial3D third;
    const auto a = first.AddCircle({}, {}, 1);
    const auto b = second.AddCircle({}, {}, 1);
    const auto c = third.AddSphere({}, {}, 1);
    Check(a != b && b != c && c != a);
    auto reject = [](auto action)
    {
        try
        {
            action();
        }
        catch (const std::invalid_argument&)
        {
            return;
        }
        throw std::runtime_error("Cross-space shape key accepted");
    };
    reject([&] { first.Update(b, {4, 0}); });
    reject([&] { second.Remove(c); });
    reject([&] { third.Update(a, {4, 0, 0}); });
    Check(first.Sweep({}, 0, {}).has_value());
    Check(second.Sweep({}, 0, {}).has_value());
    Check(third.Sweep({}, 0, {}).has_value());
}

void TestTriggers()
{
    World world;
    auto& root = world.CreateObject("Room");
    auto& child = root.CreateChild("Plate");
    auto& player = world.CreateObject("Player");
    Spatial2D scene(world);
    auto a = scene.AddBox(child.Handle(), {}, {1, 1}, {.filter = {.layer = 1, .mask = 2}, .trigger = true});
    auto b = scene.AddCircle(player.Handle(), {0, 1.5f}, .5f, {.filter = {.layer = 2, .mask = 1}, .dynamic = true});
    scene.AddCircle({}, {}, 1, {.filter = {.layer = 2, .mask = 2}});
    auto expect = [&](TriggerPhase phase)
    {
        auto events = scene.UpdateTriggers();
        Check(events.size() == 1 && events[0].pair == TriggerPair{.first = a, .second = b} && events[0].phase == phase);
    };
    expect(TriggerPhase::Enter);
    expect(TriggerPhase::Stay);
    Check(!scene.Sweep({}, 2, {}, {.filter = {.layer = 1, .mask = 2}, .exclude = player.Handle()}));
    root.SetEnabled(false);
    expect(TriggerPhase::Exit);
    root.SetEnabled(true);
    expect(TriggerPhase::Enter);
    scene.Update(b, {5, 5});
    expect(TriggerPhase::Exit);
    scene.Update(b, {});
    expect(TriggerPhase::Enter);
    child.Destroy();
    expect(TriggerPhase::Exit);
    Check(scene.UpdateTriggers().empty());
    auto wide = scene.AddBox({}, {}, {10000, 1}, {.filter = {.layer = 1, .mask = 2}, .trigger = true});
    auto events = scene.UpdateTriggers();
    Check(events.size() == 1 && events.front().pair == TriggerPair{.first = b, .second = wide});
    scene.Remove(wide);
    Check(events.front().phase == TriggerPhase::Enter);
    Check(scene.UpdateTriggers().front().phase == TriggerPhase::Exit);
    Check(scene.Stats().duplicate_visits > 0);
}

template <class Space, class V>
void AgainstBruteForce()
{
    Space scene;
    std::mt19937 engine(7);
    auto point = [&]
    {
        V p;
        for (std::size_t i = 0; i < V::Size(); ++i) p[i] = static_cast<float>(engine() % 10000) * .001f - 5.f;
        return p;
    };
    std::array<V, 64> centres{};
    std::array<typename Space::Hit, 64> hits;
    for (auto& p : centres)
    {
        p = point();
        if constexpr (V::Size() == 2)
        {
            scene.AddCircle({}, p, .4f);
        }
        else
        {
            scene.AddSphere({}, p, .4f);
        }
    }
    for (int i = 0; i < 100; ++i)
    {
        auto query = point();
        auto expected = std::ranges::count_if(centres, [&](V p) { return (p - query).SquaredLength() <= 1; });
        auto count = scene.Overlap(query, .6f, hits);
        Check(!count.overflow && count.written == static_cast<std::size_t>(expected));
    }
}
}  // namespace

}  // namespace keke::tests

int main()
{
    try
    {
        keke::tests::Test2D();
        keke::tests::Test3D();
        keke::tests::TestShapeOwnership();
        keke::tests::TestTriggers();
        keke::tests::AgainstBruteForce<keke::Spatial2D, keke::tests::V2>();
        keke::tests::AgainstBruteForce<keke::Spatial3D, keke::tests::V3>();
        std::cout << "Spatial tests passed\n";
        return 0;
    }
    catch (const std::exception& e)
    {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
