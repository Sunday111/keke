#pragma once

#include <cmath>
#include <concepts>
#include <functional>
#include <keke_game/game.hpp>
#include <limits>
#include <map>
#include <nlohmann/json.hpp>
#include <stdexcept>
#include <string_view>
#include <type_traits>
#include <utility>

namespace keke
{
void AttachComponent(Object& object, std::string_view type, const SceneContext& context);
void DetachComponent(Object& object, std::string_view type);
nlohmann::json ObjectSchema(const SceneContext& context = {});
nlohmann::json ComponentFields(const Object& object);
void SetObjectField(
    Object& object,
    std::string_view key,
    const nlohmann::json& value,
    const SceneContext& context = {});

namespace schema_detail
{
using Json = nlohmann::json;
struct Binding
{
    Json description;
    Json defaults;
    std::function<Json(const Json&, const Json&)> update;
};

template <typename T>
std::string Type()
{
    if constexpr (std::same_as<T, bool>)
    {
        return "bool";
    }
    else if constexpr (std::same_as<T, std::string>)
    {
        return "string";
    }
    else if constexpr (std::same_as<T, V2>)
    {
        return "vec2";
    }
    else if constexpr (std::same_as<T, V3>)
    {
        return "vec3";
    }
    else if constexpr (std::same_as<T, Quaternion>)
    {
        return "quaternion";
    }
    else if constexpr (std::same_as<T, Color>)
    {
        return "vec4";
    }
    else if constexpr (std::same_as<T, std::map<std::string, float>>)
    {
        return "map<string,float>";
    }
    else if constexpr (std::same_as<T, float>)
    {
        return "float";
    }
    else if constexpr (std::same_as<T, double>)
    {
        return "double";
    }
    else if constexpr (std::integral<T>)
    {
        return std::string(std::is_signed_v<T> ? "i" : "u") + std::to_string(sizeof(T) * 8);
    }
    else
    {
        static_assert(false, "Field type has no schema codec");
    }
}

template <typename T>
T Read(const Json& value)
{
    if constexpr (std::same_as<T, bool> || std::same_as<T, std::string>)
    {
        return value.get<T>();
    }
    else if constexpr (std::same_as<T, Quaternion>)
    {
        const auto q = Read<edt::Vec4f>(value);
        return Quaternion{.xyz = {q.x(), q.y(), q.z()}, .w = q.w()}.Normalized();
    }
    else if constexpr (std::integral<T>)
    {
        if (value.is_number_unsigned() && std::in_range<T>(value.get<std::uint64_t>())) return value.get<T>();
        if (!value.is_number_unsigned() && value.is_number_integer() && std::in_range<T>(value.get<std::int64_t>()))
        {
            return value.get<T>();
        }
        throw std::invalid_argument("Expected an integer in range for " + Type<T>());
    }
    else if constexpr (std::floating_point<T>)
    {
        if (!value.is_number() || !std::isfinite(value.get<double>()) ||
            std::abs(value.get<double>()) > static_cast<double>(std::numeric_limits<T>::max()))
        {
            throw std::invalid_argument("Expected finite " + Type<T>());
        }
        return value.get<T>();
    }
    else if constexpr (std::same_as<T, std::map<std::string, float>>)
    {
        if (!value.is_object()) throw std::invalid_argument("Expected a property map");
        T result;
        for (const auto& [key, entry] : value.items())
        {
            if (key.empty() || key.contains('\0')) throw std::invalid_argument("Empty or invalid property key");
            result.emplace(key, Read<float>(entry));
        }
        return result;
    }
    else
    {
        constexpr std::size_t size = std::same_as<T, V2> ? 2 : std::same_as<T, V3> ? 3 : 4;
        if (!value.is_array() || value.size() != size) throw std::invalid_argument("Expected " + Type<T>());
        T result{};
        for (std::size_t i = 0; i < size; ++i) result[i] = Read<float>(value[i]);
        return result;
    }
}

template <typename T>
Json Encode(const T& value)
{
    if constexpr (std::same_as<T, Quaternion>)
    {
        const auto q = value.Normalized();
        return {q.xyz.x(), q.xyz.y(), q.xyz.z(), q.w};
    }
    else if constexpr (std::same_as<T, V2>)
    {
        return {value.x(), value.y()};
    }
    else if constexpr (std::same_as<T, V3>)
    {
        return {value.x(), value.y(), value.z()};
    }
    else if constexpr (std::same_as<T, Color>)
    {
        return {value.x(), value.y(), value.z(), value.w()};
    }
    else
    {
        return value;
    }
}
}  // namespace schema_detail

struct FieldOptions
{
    bool required = false;
    bool editable = true;
    std::string unit{};
};

template <class T>
class ComponentSchema
{
    using Json = nlohmann::json;

    struct Descriptor
    {
        std::string label;
        std::string type;
        FieldOptions options;
        Json (*read)(const T&);
        void (*assign)(T&, const Json&);
        void (*publish)(T&, T&) noexcept;
    };

    std::string key_;
    std::uint32_t version_;
    std::map<std::string, Descriptor, std::less<>> fields_;
    std::map<std::uint32_t, std::function<void(Json&)>> migrations_;
    std::function<void(const T&)> check_;

    void Decode(T& candidate, const Json& fields) const
    {
        if (!fields.is_object()) throw std::invalid_argument(key_ + " fields must be an object");
        for (const auto& [key, value] : fields.items())
        {
            auto it = fields_.find(key);
            if (it == fields_.end()) throw std::invalid_argument("Unknown field " + key_ + "." + key);
            try
            {
                it->second.assign(candidate, value);
            }
            catch (const std::exception& ex)
            {
                throw std::invalid_argument(key_ + "." + key + ": " + ex.what());
            }
        }
        for (const auto& [key, field] : fields_)
        {
            if (field.options.required && !fields.contains(key))
            {
                throw std::invalid_argument("Missing field " + key_ + "." + key);
            }
        }
        if (check_) check_(candidate);
    }

public:
    explicit ComponentSchema(std::string key, std::uint32_t version = 1) : key_(std::move(key)), version_(version)
    {
        if (key_.empty() || key_.contains('.') || !version_)
        {
            throw std::invalid_argument("Invalid schema key or version");
        }
    }

    template <auto Member>
    ComponentSchema& Field(std::string key, std::string label, FieldOptions options = {})
    {
        using Value = std::remove_cvref_t<decltype(std::declval<T&>().*Member)>;
        static_assert(std::is_nothrow_move_assignable_v<Value>);
        if (key.empty() || key.contains('.') || fields_.contains(key))
        {
            throw std::invalid_argument("Invalid or duplicate field " + key);
        }
        fields_.emplace(
            std::move(key),
            Descriptor{
                std::move(label),
                schema_detail::Type<Value>(),
                std::move(options),
                [](const T& item)
                {
                    auto value = schema_detail::Encode(item.*Member);
                    if constexpr (!std::integral<Value> && !std::same_as<Value, std::string>)
                    {
                        schema_detail::Read<Value>(value);
                    }
                    return value;
                },
                [](T& item, const Json& value) { item.*Member = schema_detail::Read<Value>(value); },
                [](T& item, T& candidate) noexcept { item.*Member = std::move(candidate.*Member); }});
        return *this;
    }

    ComponentSchema& Check(std::function<void(const T&)> validate)
    {
        check_ = std::move(validate);
        return *this;
    }

    ComponentSchema& Migrate(std::uint32_t from, std::function<void(Json&)> step)
    {
        if (!from || from >= version_ || !step || !migrations_.emplace(from, std::move(step)).second)
        {
            throw std::invalid_argument("Invalid migration step for " + key_);
        }
        return *this;
    }

    [[nodiscard]] Json Describe() const
    {
        T defaults{};
        Json result = {{"name", key_}, {"version", version_}, {"fields", Json::object()}};
        for (const auto& [key, field] : fields_)
        {
            Json metadata = {
                {"label", field.label},
                {"type", field.type},
                {"editable", field.options.editable},
                {"required", field.options.required}};
            if (!field.options.required) metadata["default"] = field.read(defaults);
            if (!field.options.unit.empty()) metadata["unit"] = field.options.unit;
            result["fields"][key] = std::move(metadata);
        }
        return result;
    }

    [[nodiscard]] Json Fields(const T& item) const
    {
        if (check_) check_(item);
        auto result = Json::object();
        for (const auto& [key, field] : fields_) result[key] = field.read(item);
        return result;
    }

    void LoadFields(T& item, const Json& fields) const
    {
        T candidate{};
        Decode(candidate, fields);
        for (const auto& [key, field] : fields_) field.publish(item, candidate);
    }

    void Edit(T& item, const Json& changes) const
    {
        if (!changes.is_object()) throw std::invalid_argument("Expected an object with field changes");
        auto fields = Fields(item);
        for (const auto& [key, value] : changes.items())
        {
            auto it = fields_.find(key);
            if (it == fields_.end() || !it->second.options.editable)
            {
                throw std::invalid_argument("Unknown or read-only field " + key);
            }
            fields[key] = value;
        }
        LoadFields(item, fields);
    }

    bool Restore(T& item, const Object& object) const
    {
        auto it = object.components.find(key_);
        if (it == object.components.end()) return false;
        Load(item, Json::parse(it->second.data));
        return true;
    }

    void Store(Object& object, const T& item) const
    {
        object.components.insert_or_assign(key_, SerializedComponent{Save(item).dump()});
    }

    [[nodiscard]] Json Save(const T& item) const
    {
        return {{"type", key_}, {"version", version_}, {"fields", Fields(item)}};
    }

    void Load(T& item, const Json& record) const
    {
        if (!record.is_object() || record.size() != 3 || record.at("type") != key_)
        {
            throw std::invalid_argument("Expected component " + key_);
        }
        auto version = schema_detail::Read<std::uint32_t>(record.at("version"));
        if (!version || version > version_) throw std::invalid_argument("Unsupported version of " + key_);
        Json fields = record.at("fields");
        while (version < version_)
        {
            auto step = migrations_.find(version);
            if (step == migrations_.end()) throw std::invalid_argument("Missing migration for " + key_);
            step->second(fields);
            ++version;
        }
        LoadFields(item, fields);
    }
};

class SceneRegistration
{
public:
    SceneRegistration();
    ~SceneRegistration();
    SceneRegistration(const SceneRegistration&) = delete;
    SceneRegistration& operator=(const SceneRegistration&) = delete;

    template <class T>
    void Register(ComponentSchema<T> schema)
    {
        Add(
            {schema.Describe(),
             schema.Save(T{}),
             [schema = std::move(schema)](const nlohmann::json& record, const nlohmann::json& changes)
             {
                 T item{};
                 schema.Load(item, record);
                 if (!changes.empty()) schema.Edit(item, changes);
                 return schema.Save(item);
             }});
    }

    [[nodiscard]] SceneContext Finish();
    [[nodiscard]] std::size_t Count() const noexcept { return keys_.size(); }
    void RemoveSince(std::size_t count) noexcept;

private:
    void Add(schema_detail::Binding binding);
    std::unique_ptr<SceneBindings> pending_;
    std::weak_ptr<SceneBindings> published_;
    std::vector<std::string> keys_;
};
}  // namespace keke
