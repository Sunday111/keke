#pragma once
#include <concepts>
#include <keke_game/game.hpp>

namespace arcade
{
class Settings
{
public:
    Settings(const keke::Scene& scene, std::string_view id) : object_(Find(scene, id)) {}

    template <class T>
        requires(std::integral<T> || std::floating_point<T>)
    T Get(const std::string& key, T low, T high) const
    {
        auto it = object_.properties.find(key);
        if (it != object_.properties.end())
        {
            float value = it->second;
            if (value >= static_cast<float>(low) && value <= static_cast<float>(high) &&
                (!std::integral<T> || std::trunc(value) == value))
                return static_cast<T>(value);
        }
        throw std::invalid_argument(
            object_.name + "." + key + " must be " + (std::integral<T> ? "an integer " : "") + "in [" +
            std::to_string(low) + ", " + std::to_string(high) + "]");
    }

private:
    static const keke::Object& Find(const keke::Scene& scene, std::string_view id)
    {
        for (auto& object : scene.objects)
            if (object.id == id && object.enabled) return object;
        throw std::invalid_argument("Missing active settings object: " + std::string(id));
    }
    const keke::Object& object_;
};
}  // namespace arcade
