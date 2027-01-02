#include <keke_module/module.hpp>
#include <map>

#include "yard.hpp"

namespace keke
{
namespace
{
class Switchyard final : public Game
{
public:
    explicit Switchyard(const Scene& scene, GameMode mode)
    {
        std::map<std::string_view, const Object*> definitions;
        for (auto& item : scene.objects) definitions.emplace(item.id, &item);
        std::map<std::string_view, GameObject*> objects;
        auto spawn = [&](this auto&& self, const Object& data) -> GameObject&
        {
            if (auto existing = objects.find(data.id); existing != objects.end()) return *existing->second;
            GameObject& object = data.parent.empty() ? world_.CreateObject(data.name)
                                                     : self(*definitions.at(data.parent)).CreateChild(data.name);
            object.SetEnabled(data.enabled);
            object.AddComponent<Transform3D>().SetLocalPose(data.position, data.rotation, data.scale);
            objects.emplace(data.id, &object);
            return object;
        };
        for (auto& data : scene.objects) spawn(data);
        auto get = [&](std::string_view id) -> GameObject&
        {
            auto found = objects.find(id);
            if (found == objects.end()) throw std::invalid_argument("Switchyard needs object " + std::string(id));
            return *found->second;
        };
        auto& controller = get("yard").AddComponent<yard::Dispatch>();
        controller_ = controller.Handle();
        name_ = scene.name;
        controller.speed = std::clamp(definitions.at("yard")->speed, .1f, 12.f);
        for (unsigned i = 0; i < yard::kIds.size(); ++i)
        {
            controller.positions[i] = get(yard::kIds[i]).GetComponent<Transform3D>().WorldPosition();
        }

        for (auto& turnout : controller.switches)
        {
            auto id = yard::kIds[yard::Id(turnout.point)];
            auto& lever = get(id).CreateChild("Lever").AddComponent<yard::Lever>();
            auto& data = *definitions.at(id);
            turnout.lever = lever.Handle();
            lever.reversed = data.properties.contains("reversed") && data.properties.at("reversed") > .5f;
            lever.right = lever.initial = data.properties.contains("right") && data.properties.at("right") > .5f;
            auto signal = data.id.substr(0, data.id.find('/')) + "/signal";
            if (auto it = objects.find(signal); it != objects.end())
            {
                lever.signal = it->second->GetComponent<Transform3D>().Handle();
            }
        }
        if (auto it = objects.find("east/sign"); it != objects.end())
        {
            controller.sign = it->second->GetComponent<Transform3D>().Handle();
        }
        if (mode == GameMode::Preview)
        {
            world_.PreparePreview();
        }
        else
        {
            world_.Start();
        }
    }
    void Tick(const Input& input) override
    {
        world_.Find(controller_)->input = input;
        world_.Tick();
    }
    void Draw(Frame& frame) const override
    {
        const auto& yard = *world_.Find(controller_);
        if (!yard.IsActive()) return;
        yard::DrawYard(yard, frame);
        frame.labels.push_back({.position = {44, 42}, .text = name_, .color = {.2f, .93f, .72f, 1}});
        frame.labels.push_back({.position = {44, 75}, .text = "Deliver 6 loads"});
        frame.labels.push_back({.position = {44, 101}, .text = "Match the stripes"});
        frame.labels.push_back({.position = {1037, 42}, .text = "1  2  3    Switch"});
        frame.labels.push_back({.position = {1037, 75}, .text = "A / D      Pan"});
        frame.labels.push_back({.position = {1037, 101}, .text = "R           Restart"});
    }
    [[nodiscard]] Status Inspect() const override
    {
        auto& d = *world_.Find(controller_);
        if (!d.IsActive()) return {.outcome = d.result, .score = d.delivered, .message = "Yard disabled"};
        if (d.result == Outcome::Won)
        {
            return {.outcome = d.result, .score = d.delivered, .message = "All freight delivered!   R  New shift"};
        }
        if (d.result == Outcome::Lost)
        {
            return {.outcome = d.result, .score = d.delivered, .message = "Three wrong deliveries   R  Retry"};
        }
        return {
            .outcome = d.result,
            .score = d.delivered,
            .message = "Switchyard   |   Click switches or 1 / 2 / 3    A / D  Pan    R  Restart"};
    }

private:
    std::string name_;
    World world_;
    ComponentHandle<yard::Dispatch> controller_;
};
}  // namespace

std::unique_ptr<Game> CreateGame(const Scene& scene, std::uint64_t, GameMode mode)
{
    return std::make_unique<Switchyard>(scene, mode);
}
namespace
{
class SwitchyardModule final : public GameModule
{
public:
    static constexpr auto ReflectType()
    {
        return refl::StaticClassTypeInfo<SwitchyardModule>(
            "SwitchyardModule",
            TypeId::Create("C686E27A-5A46-4F26-8730-4AC353C639D7"));
    }
    [[nodiscard]] TypeId GetTypeId() const noexcept override { return TypeIdOf<SwitchyardModule>(); }
    std::unique_ptr<Game> CreateGame(const Scene& scene, SessionContext& context) override
    {
        return std::make_unique<Switchyard>(scene, context.Mode());
    }
};
}  // namespace
extern "C" GameModule* Make_keke_switchyard_example()
{
    return std::make_unique<SwitchyardModule>().release();
}
}  // namespace keke
