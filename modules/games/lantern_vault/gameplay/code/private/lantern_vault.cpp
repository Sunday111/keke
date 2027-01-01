#include <keke_game/game.hpp>
#include <keke_lantern_vault_example/paths.hpp>
#include <keke_spatial_3d/spatial.hpp>
#include <keke_world/world.hpp>
#include <numbers>
#include <stdexcept>
#include <string_view>

#include "optics.hpp"

namespace keke::vault
{
namespace
{
constexpr Color gold{1, .63f, .17f, 1}, cyan{.12f, .95f, .95f, 1}, stone{.19f, .22f, .31f, 1},
    slate{.09f, .105f, .16f, 1}, brass{.75f, .39f, .105f, 1};
constexpr float beam_height = 1.5f;
constexpr float depth = 12;
constexpr float radius = .28f;
constexpr float quarter = std::numbers::pi_v<float> / 4;

const Object& RequireRoot(const Scene& scene, std::string_view id)
{
    for (const auto& item : scene.objects)
    {
        if (item.id != id) continue;
        if (!item.parent.empty()) throw std::invalid_argument("Lantern Vault requires a root object for " + item.id);
        if (!item.enabled) throw std::invalid_argument("Lantern Vault requires " + item.id + " to be enabled");
        return item;
    }
    throw std::invalid_argument("Lantern Vault is missing " + std::string(id));
}

V2 XY(V3 p)
{
    return {p.x(), p.y()};
}

unsigned Orientation(const Object& mirror)
{
    return static_cast<unsigned>(std::clamp(mirror.properties.at("orientation"), 0.f, 3.f));
}

std::vector<Circuit> Circuits(const Scene& scene, const Object& room, unsigned index)
{
    std::vector<Circuit> result;
    const V2 p = XY(room.position);
    for (const auto& lamp : scene.objects)
    {
        if (lamp.parent != room.id || !lamp.properties.contains("lamp")) continue;
        for (const auto& lens : scene.objects)
        {
            if (lens.parent != lamp.id || !lens.properties.contains("azure")) continue;
            const auto source = XY(room.LocalFrame().Compose(lamp.LocalFrame()).Compose(lens.LocalFrame()).position);
            const bool azure = lens.properties.at("azure") > .5f;
            const auto target = index == 2 ? V2{9, 4.7f} : V2{11.7f, azure ? 1.4f : -1.4f};
            result.push_back(
                {.source = source,
                 .direction = {0, source.y() > p.y() ? -1.f : 1.f},
                 .receiver = p + target,
                 .azure = azure,
                 .enabled = lamp.enabled && lens.enabled});
        }
    }
    if (result.empty() || result.size() > 2) throw std::invalid_argument("Expected one or two lamps in " + room.name);
    return result;
}

struct Reflector final : Component
{
    KEKE_COMPONENT(Reflector, Component, "8B9CDE4F-B8F2-4455-B52D-683B87DE58AE")
    unsigned initial{};
    unsigned orientation{};
    Transform3D* surface{};

    void Set(unsigned angle)
    {
        orientation = angle % 4;
        const float half = quarter * static_cast<float>(orientation) / 2;
        surface->SetLocalRotation({.xyz = {0, 0, std::sin(half)}, .w = std::cos(half)});
    }

    [[nodiscard]] Mirror Plane() const { return {.centre = XY(surface->WorldPosition()), .orientation = orientation}; }
};

struct Gate final : Component
{
    KEKE_COMPONENT(Gate, Component, "DCD668B7-8897-402D-AB81-599ED56F9057")
    bool powered{};
    float opening{};
    Transform3D* panel{};

    void OnFixedUpdate(const FixedStep& step) override
    {
        opening = std::clamp(opening + (powered ? 1.f : -1.f) * step.Seconds() * 2, 0.f, 1.f);
        panel->SetLocalPosition({0, 0, 1.65f + 3.25f * opening});
    }
};

struct Room final : Component
{
    KEKE_COMPONENT(Room, Component, "FFEE5A9E-C340-4432-AE48-60672F16B021")
    V2 origin;
    std::vector<Reflector*> mirrors;
    std::vector<Circuit> circuits;
    std::array<LightPath, 2> paths;
    Gate* gate{};
    bool obstructed{};
    unsigned budget{};
    unsigned used{};

    Spatial3D spatial{};
    ShapeKey door_shape{};
    ShapeKey threshold{};

    void BuildCollision()
    {
        if (!IsActive()) return;
        const auto wall = Owner().Handle();
        const V3 centre{origin, beam_height};
        spatial.AddBox(wall, centre + V3{-.5f, 0, 0}, {.5f, 5, 2});
        for (float sign : {-1.f, 1.f})
        {
            spatial.AddBox(wall, centre + V3{depth / 2, 5.5f * sign, 0}, {depth / 2, .5f, 2});
            spatial.AddBox(wall, centre + V3{depth, 3.1f * sign, 0}, {.25f, 1.9f, 2});
        }
        door_shape = spatial.AddBox(
            gate->Owner().Handle(),
            gate->panel->WorldPosition(),
            {.25f, 1.2f, 1.65f},
            ColliderOptions{.dynamic = true});
        threshold = spatial.AddBox(
            gate->Owner().Handle(),
            centre + V3{depth + .31f, 0, 0},
            {.30f, 1.2f, 2},
            ColliderOptions{.trigger = true});
        if (obstructed)
        {
            for (auto pillar : pillars) spatial.AddSphere(wall, centre + V3{pillar, 0}, pillar_radius);
        }
        for (auto* mirror : mirrors)
        {
            if (mirror->IsActive()) spatial.AddSphere(mirror->Owner().Handle(), mirror->surface->WorldPosition(), .57f);
        }
    }

    void Solve()
    {
        std::array<Mirror, 2> planes{};
        std::size_t count = 0;
        for (auto* mirror : mirrors)
        {
            if (mirror->IsActive()) planes[count++] = mirror->Plane();
        }

        gate->powered = true;
        for (std::size_t i = 0; i < circuits.size(); ++i)
        {
            if (!circuits[i].enabled)
            {
                paths[i] = {};
                gate->powered = false;
                continue;
            }
            paths[i] = Trace(
                circuits[i],
                std::span{planes}.first(count),
                origin + V2{0, -5},
                origin + V2{depth, 5},
                obstructed);
            gate->powered &= paths[i].powered;
        }
    }

    void Reset()
    {
        used = 0;
        for (auto* mirror : mirrors) mirror->Set(mirror->initial);
        gate->opening = 0;
        gate->panel->SetLocalPosition({0, 0, 1.65f});
        Solve();
    }

    Reflector* Focus(V2 eye, V2 forward)
    {
        if (gate->powered) return nullptr;
        Reflector* result = nullptr;
        float best = 4.25f;
        for (auto* mirror : mirrors)
        {
            if (!mirror->IsActive()) continue;
            const auto displacement = mirror->Plane().centre - eye;
            const auto distance = displacement.Length();
            if (distance < best && displacement.Dot(forward) > distance * .35f)
            {
                auto hit = spatial.Raycast(
                    {eye, beam_height},
                    {displacement, 0},
                    distance,
                    QueryFilter{.include_triggers = false});
                if (!hit || hit->object != mirror->Owner().Handle()) continue;
                result = mirror;
                best = distance;
            }
        }
        return result;
    }
};

void AddRoomGeometry(Frame& frame, const Room& room, const Reflector* focus, unsigned index);

class Vault final : public Game
{
public:
    explicit Vault(const Scene& scene, GameMode mode)
    {
        const auto& player = RequireRoot(scene, "player");
        spawn_ = player.position;
        speed_ = std::clamp(player.speed, 0.f, 12.f);
        eye_ = &world_.CreateObject(player.name).AddComponent<Transform3D>();
        for (unsigned i = 0; i < rooms_.size(); ++i)
        {
            const auto& source = RequireRoot(scene, "room" + std::to_string(i));
            auto& root = world_.CreateObject(source.name);
            if (std::abs(source.position.z()) > 1.e-5f)
            {
                throw std::invalid_argument("Lantern Vault requires " + source.id + " on the ground plane");
            }
            if (source.rotation.xyz.SquaredLength() > 1.e-10f || (source.scale - V3{1, 1, 1}).SquaredLength() > 1.e-10f)
            {
                throw std::invalid_argument("Lantern Vault chambers require axis-aligned walls and unit scale");
            }
            root.AddComponent<Transform3D>().SetLocalPose(source.position, source.rotation, source.scale);
            auto& room = root.AddComponent<Room>();
            rooms_[i] = &room;
            room.origin = XY(source.position);
            room.obstructed = i == 1;

            auto& door = root.CreateChild("Door");
            door.AddComponent<Transform3D>().SetLocalPosition({depth, 0, 0});
            room.gate = &door.AddComponent<Gate>();
            room.gate->panel = &door.CreateChild("Sliding panel").AddComponent<Transform3D>();

            for (const auto& item : scene.objects)
            {
                if (item.parent != source.id || !item.properties.contains("orientation")) continue;
                if (room.mirrors.size() >= 2) throw std::invalid_argument("At most two mirrors per chamber");
                auto& stand = root.CreateChild(item.name);
                stand.AddComponent<Transform3D>().SetLocalPose(item.position, item.rotation, item.scale);
                stand.SetEnabled(item.enabled);
                auto& mirror = stand.AddComponent<Reflector>();
                mirror.surface = &stand.CreateChild("Silvered surface").AddComponent<Transform3D>();
                mirror.initial = Orientation(item);
                room.mirrors.push_back(&mirror);
            }
            room.circuits = Circuits(scene, source, i);
            if (source.properties.contains("turns"))
            {
                room.budget = static_cast<unsigned>(std::clamp(source.properties.at("turns"), 1.f, 99.f));
            }
        }
        if (mode == GameMode::Preview)
        {
            world_.PreparePreview();
        }
        else
        {
            world_.Start();
        }
        Restart();
        for (auto* room : rooms_) room->BuildCollision();
    }

    void Restart()
    {
        current_ = 0;
        for (auto* room : rooms_) room->Reset();
        ResetPlayer();
    }

    void ResetPlayer()
    {
        outcome_ = Outcome::Running;
        yaw_ = 0;
        pitch_ = -.12f;
        eye_->SetLocalPosition(current_ == 0 ? spawn_ : V3{rooms_[current_]->origin + V2{1.5f, 0}, spawn_.z()});
    }

    [[nodiscard]] V2 Forward() const { return {std::cos(yaw_), std::sin(yaw_)}; }

    void Tick(const Input& input) override
    {
        auto& room = *rooms_[current_];
        if (input.Pressed(Key::R))
        {
            if (outcome_ == Outcome::Won)
            {
                Restart();
            }
            else
            {
                room.Reset();
                ResetPlayer();
            }
            return;
        }
        if (outcome_ != Outcome::Running) return;
        yaw_ += static_cast<float>(static_cast<int>(input.Down(Key::Left)) - static_cast<int>(input.Down(Key::Right))) *
                .035f;
        if (input.Down(Key::Mouse))
        {
            yaw_ -= input.delta.x() * .004f;
            pitch_ = std::clamp(pitch_ - input.delta.y() * .004f, -1.1f, 1.1f);
        }
        const auto forward = Forward();
        const V2 right{forward.y(), -forward.x()};
        auto direction =
            forward * static_cast<float>(
                          static_cast<int>(input.Down(Key::W) || input.Down(Key::Up)) -
                          static_cast<int>(input.Down(Key::S) || input.Down(Key::Down))) +
            right * static_cast<float>(static_cast<int>(input.Down(Key::D)) - static_cast<int>(input.Down(Key::A)));
        if (direction.SquaredLength() > 1) direction.Normalize();
        auto pos = XY(eye_->WorldPosition());
        if (input.Pressed(Key::E) || input.Pressed(Key::Space))
        {
            if (auto* mirror = room.Focus(pos, forward))
            {
                mirror->Set(mirror->orientation + 1);
                ++room.used;
                room.Solve();
                if (room.budget && room.used >= room.budget && !room.gate->powered) outcome_ = Outcome::Lost;
            }
        }
        world_.Tick();
        const auto delta = direction * (speed_ * FixedStep::Seconds());
        if (room.IsActive()) room.spatial.Update(room.door_shape, room.gate->panel->WorldPosition());
        pos = XY(room.spatial.MoveAndSlide({pos, beam_height}, radius, {delta, 0}).position);
        std::array<Spatial3D::Hit, 6> hits;
        const auto contacts = room.spatial.Overlap({pos, beam_height}, .01f, hits);
        if (std::ranges::any_of(
                std::span{hits}.first(contacts.written),
                [&](const auto& hit) { return hit.key == room.threshold; }))
        {
            if (current_ + 1 == rooms_.size())
            {
                outcome_ = Outcome::Won;
            }
            else
            {
                ++current_;
                pos = rooms_[current_]->origin + V2{radius, pos.y() - room.origin.y()};
            }
        }
        eye_->SetLocalPosition({pos, spawn_.z()});
    }

    [[nodiscard]] std::optional<V3> PositionOf(std::string_view id) const override
    {
        if (id == "player") return eye_->WorldPosition();
        return std::nullopt;
    }

    [[nodiscard]] Status Inspect() const override
    {
        auto& room = *rooms_[current_];
        if (outcome_ == Outcome::Won)
        {
            return {.outcome = outcome_, .score = 3, .message = "Vault illuminated!  R  Play again"};
        }
        if (outcome_ == Outcome::Lost)
        {
            return {.outcome = outcome_, .score = 2, .message = "Out of turns.  R  Retry chamber"};
        }
        std::string message;
        if (room.gate->powered)
        {
            message += "Gate open   /   Walk through";
        }
        else if (auto* mirror = room.Focus(XY(eye_->WorldPosition()), Forward()))
        {
            message += "E   Rotate " + mirror->Owner().Name();
        }
        else
        {
            message += "Approach a mirror and turn towards it";
        }
        if (room.budget)
        {
            message += "   /   " + std::to_string(room.budget - room.used) +
                       (room.budget - room.used == 1 ? " turn left" : " turns left");
        }
        return {.outcome = outcome_, .score = static_cast<int>(current_), .message = message};
    }

    void Draw(Frame& frame) const override
    {
        frame.eye = eye_->WorldPosition();
        frame.target = frame.eye + V3{Forward(), std::tan(pitch_)};
        auto& room = *rooms_[current_];
        auto* focus = room.Focus(XY(frame.eye), Forward());
        if (current_ != 0)
        {
            frame.boxes.push_back({.center = V3{room.origin, 2.5f}, .size = {.1f, 10, 5}, .color = stone});
        }
        for (unsigned i = current_; i < rooms_.size(); ++i)
        {
            if (rooms_[i]->IsActive()) AddRoomGeometry(frame, *rooms_[i], focus, i);
            if (rooms_[i]->IsActive() && !rooms_[i]->gate->powered) break;
        }
        frame.labels.push_back(
            {.position = {32, 54},
             .text = "LANTERN VAULT    /    0" + std::to_string(current_ + 1) + "   " + room.Owner().Name(),
             .color = gold});
        frame.labels.push_back({.position = {32, 88}, .text = Inspect().message});
        for (std::size_t i = 0; i < room.circuits.size(); ++i)
        {
            const auto& path = room.paths[i];
            if (!room.circuits[i].enabled) continue;
            std::string text = room.circuits[i].azure ? "Azure   " : "Amber   ";
            text += std::to_string(path.count - 2) + (path.count == 3 ? " bounce   " : " bounces   ");
            text += path.powered ? "Linked" : path.exhausted ? "Loop" : "Searching";
            frame.labels.push_back(
                {.position = {32, 128 + 28.f * static_cast<float>(i)},
                 .text = text,
                 .color = room.circuits[i].azure ? cyan : gold});
        }
        frame.labels.push_back(
            {.position = {32, 672}, .text = "WASD   Walk      Drag   Look      E   Rotate      R   Reset chamber"});
    }

private:
    World world_;
    Transform3D* eye_{};
    std::array<Room*, 3> rooms_{};
    unsigned current_{};
    V3 spawn_{};
    float speed_{};
    float yaw_{}, pitch_{};
    Outcome outcome_{};
};

void AddRoomGeometry(Frame& frame, const Room& room, const Reflector* focus, unsigned index)
{
    const auto base = V3{room.origin, 0};
    auto box = [&](V3 centre, V3 size, Color color, float yaw = 0.f) -> Box&
    {
        return frame.boxes.emplace_back(centre + base, size, color, yaw);
    };
    auto stonework = [&](V3 centre, V3 size, Color tint)
    {
        box(centre, size, tint).texture = "keke_lantern_vault_example/slate.ppm";
    };
    for (int x = 0; x < 6; ++x)
    {
        for (int y = -2; y <= 2; ++y)
        {
            stonework(
                {1.f + 2.f * static_cast<float>(x), 2.f * static_cast<float>(y), -.1f},
                {2, 2, .2f},
                (x + y) % 2 ? stone : Color{.25f, .29f, .36f, 1});
        }
        for (float sign : {-1.f, 1.f})
        {
            stonework({1.f + 2.f * static_cast<float>(x), 5.15f * sign, 2.5f}, {2, .3f, 5}, stone);
        }
    }
    if (room.obstructed)
    {
        for (auto p : pillars)
        {
            for (float yaw : {0.f, quarter})
            {
                box({p, 2.5f}, {1, 1, 5}, slate, yaw);
                for (float z : {.4f, 2.4f, 4.6f}) box({p, z}, {1.08f, 1.08f, .14f}, brass, yaw);
            }
        }
    }
    box({6, 0, 5.15f}, {12, 10, .3f}, slate);
    if (index == 0) box({0, 0, 2.5f}, {.1f, 10, 5}, slate);
    for (float sign : {-1.f, 1.f})
    {
        box({6, 1.1f * sign, .008f}, {12, .04f, .016f}, brass);
        box({6, 4.92f * sign, .28f}, {12, .16f, .56f}, slate);
        for (float x : {1.f, 6.5f, 11.f})
        {
            box({x, 4.8f * sign, 2.5f}, {.44f, .4f, 5}, slate);
            for (float z : {.42f, 3.68f, 4.3f}) box({x, 4.8f * sign, z}, {.48f, .52f, .13f}, brass);
            box({x, 4.55f * sign, 3.99f}, {.22f, .17f, .5f}, gold);
        }
        box({depth, 3.15f * sign, 2.5f}, {.3f, 3.7f, 5}, stone);
        for (float y : {1.32f, 1.55f, 4.f}) box({depth - .2f, y * sign, 2.5f}, {.24f, .16f, 5}, slate);
    }
    box({depth, 0, 4.2f}, {.3f, 2.7f, 1.6f}, slate);
    box({depth - .22f, 0, 2.85f}, {.4f, 3.65f, 2.1f}, brass).mesh = "keke_lantern_vault_example/arch.obj";
    const auto gate = room.gate->panel->WorldPosition() - base;
    box(gate, {.26f, 2.7f, 3.3f}, slate);
    for (int i = -3; i <= 3; ++i) box(gate + V3{-.15f, static_cast<float>(i) * .37f, 0}, {.05f, .03f, 3.2f}, brass);
    for (unsigned i = 0; i <= index; ++i)
    {
        box({11.5f, .32f * static_cast<float>(i) - .16f * static_cast<float>(index), 3.98f},
            {.24f, .15f, .38f},
            room.gate->powered ? cyan : gold);
    }
    if (index == 2) box({18, 0, 2}, {.5f, 12, 6}, gold);
    for (const auto* mirror : room.mirrors)
    {
        if (!mirror->IsActive()) continue;
        const auto p = mirror->surface->WorldPosition() - base;
        auto n = mirror->surface->WorldFrame().x;
        const float yaw = std::atan2(n.y(), n.x());
        const auto edge = mirror == focus ? gold : brass;
        box({p.x(), p.y(), .12f}, {1.17f, 1.17f, .24f}, slate, quarter);
        box({p.x(), p.y(), .28f}, {.87f, .87f, .12f}, edge, quarter);
        box({p.x(), p.y(), .64f}, {.28f, .28f, .72f}, brass);
        box(p, {.11f, 1.38f, 1.38f}, edge, yaw).mesh = "keke_lantern_vault_example/glass.obj";
        box(p, {.14f, 1.2f, 1.2f}, {.48f, .85f, .97f, 1}, yaw).mesh = "keke_lantern_vault_example/glass.obj";
        if (mirror == focus) box(p + V3{0, 0, .98f}, {.19f, .19f, .23f}, gold, quarter);
    }
    for (std::size_t i = 0; i < room.circuits.size(); ++i)
    {
        const auto& path = room.paths[i];
        if (!room.circuits[i].enabled) continue;
        const auto tint = room.circuits[i].azure ? cyan : gold;
        auto source = V3{room.circuits[i].source, beam_height} - base;
        auto target = V3{room.circuits[i].receiver, beam_height} - base;
        box(source, {.6f, .48f, 1.12f}, brass);
        box(source, {.45f, .59f, .75f}, tint);
        box(target, {.52f, .42f, .87f}, brass);
        box(target, {.61f, .5f, .57f}, path.powered ? tint : slate);
        for (std::size_t k = 1; k < path.count; ++k)
        {
            const auto a = path.points[k - 1], b = path.points[k];
            const auto d = b - a;
            if (d.SquaredLength() < .0001f) continue;
            box(V3{(a + b) * .5f, beam_height} - base, {d.Length(), .055f, .055f}, tint, std::atan2(d.y(), d.x()));
        }
    }
}
}  // namespace
}  // namespace keke::vault

namespace keke
{
std::unique_ptr<Game> CreateGame(const Scene& scene, std::uint64_t, GameMode mode)
{
    return std::make_unique<vault::Vault>(scene, mode);
}
}  // namespace keke

namespace lantern_vault
{
std::vector<Trace> TraceLights(const keke::Scene& scene)
{
    using keke::vault::Circuits;
    using keke::vault::depth;
    using keke::vault::Mirror;
    using keke::vault::Orientation;
    using keke::vault::RequireRoot;
    using keke::vault::Vec2f;
    using keke::vault::XY;
    std::vector<Trace> result;
    for (unsigned index = 0; index < 3; ++index)
    {
        const auto& room = RequireRoot(scene, "room" + std::to_string(index));
        const auto p = XY(room.position);
        std::vector<Mirror> mirrors;
        std::vector<std::string> ids;
        for (const auto& item : scene.objects)
        {
            if (item.parent != room.id || !item.enabled || !item.properties.contains("orientation")) continue;
            ids.push_back(item.id);
            mirrors.push_back({.centre = XY(item.position) + p, .orientation = Orientation(item)});
        }
        for (const auto& circuit : Circuits(scene, room, index))
        {
            if (!circuit.enabled) continue;
            const auto path = keke::vault::Trace(circuit, mirrors, p + Vec2f{0, -5}, p + Vec2f{depth, 5}, index == 1);
            auto& row = result.emplace_back();
            row.chamber = room.name;
            row.colour = circuit.azure ? "Azure" : "Amber";
            row.state = path.powered ? "Linked" : path.exhausted ? "Loop" : "Lost";
            for (std::size_t j = 0; j < path.count; ++j)
            {
                auto target = (j == 0 || j + 1 == path.count) ? std::string{} : ids[path.mirror_indices[j]];
                row.points.push_back({.target = std::move(target), .position = path.points[j]});
            }
        }
    }
    return result;
}
}  // namespace lantern_vault
