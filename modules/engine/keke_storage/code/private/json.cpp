#include <keke_storage/json.hpp>
#include <nlohmann/json.hpp>
#include <set>
#include <stdexcept>
#include <vector>

namespace keke
{
using Json = nlohmann::json;
Json ParseDocument(const std::filesystem::path& path, std::string_view bytes)
{
    std::vector<std::set<std::string>> keys;
    const auto check = [&](int depth, Json::parse_event_t event, Json& value)
    {
        if (depth > 64) throw std::invalid_argument("JSON nesting exceeds 64 levels in " + path.string());
        if (event == Json::parse_event_t::object_start) keys.emplace_back();
        if (event == Json::parse_event_t::object_end) keys.pop_back();
        if (event == Json::parse_event_t::key && !keys.back().insert(value.get<std::string>()).second)
        {
            throw std::invalid_argument("Duplicate JSON key " + value.dump() + " in " + path.string());
        }
        return true;
    };
    auto result = Json::parse(bytes, check, false);
    if (result.is_discarded()) throw std::invalid_argument("Invalid JSON in " + path.string());
    return result;
}

}  // namespace keke
