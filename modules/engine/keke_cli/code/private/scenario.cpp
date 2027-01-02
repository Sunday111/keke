#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <limits>

#include "commands.hpp"

namespace keke::cli
{
namespace
{
std::uint64_t Count(const Json& value, std::string_view name, std::uint64_t limit)
{
    if (value.is_number_unsigned() && value.get<std::uint64_t>() <= limit) return value.get<std::uint64_t>();
    if (value.is_number_integer() && !value.is_number_unsigned() && value.get<std::int64_t>() >= 0 &&
        value.get<std::uint64_t>() <= limit)
    {
        return value.get<std::uint64_t>();
    }
    throw std::invalid_argument(std::string(name) + " must be an unsigned integer up to " + std::to_string(limit));
}

V2 Point(const Json& pair)
{
    if (pair.is_array() && pair.size() == 2 && pair[0].is_number() && pair[1].is_number())
    {
        const V2 point{pair[0].get<float>(), pair[1].get<float>()};
        if (std::isfinite(point.x()) && std::isfinite(point.y())) return point;
    }
    throw std::invalid_argument("Expected two finite pointer coordinates");
}

Key ParseKey(std::string name)
{
    static constexpr std::array names{"w",     "a",     "s", "d",          "up",  "down", "left",
                                      "right", "space", "e", "r",          "one", "two",  "three",
                                      "four",  "m",     "g", "right_ctrl", "p",   "mouse"};
    static_assert(names.size() == static_cast<std::size_t>(Key::Count));
    for (auto& c : name) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    const auto found = std::ranges::find(names, name);
    if (found == names.end()) throw std::invalid_argument("Unknown key '" + name + "'");
    return static_cast<Key>(found - names.begin());
}

struct Change
{
    std::uint64_t tick;
    Input sample;
};

std::vector<Change> Inputs(const Json& inputs, std::uint64_t ticks)
{
    if (!inputs.is_array()) throw std::invalid_argument("inputs must be an array");
    std::vector<Change> result;
    Input sample;
    for (const auto& item : inputs)
    {
        CheckKeys(item, {"tick", "keys", "taps", "cursor", "delta"});
        auto tick = Count(item.at("tick"), "input tick", ticks);
        if (!tick || (!result.empty() && result.back().tick >= tick))
        {
            throw std::invalid_argument("Input ticks must strictly increase from tick 1 or later");
        }
        sample.ClearEdges();
        if (item.contains("keys"))
        {
            if (!item.at("keys").is_array()) throw std::invalid_argument("keys must be an array of key names");
            decltype(sample.held) held{};
            for (const auto& name : item.at("keys"))
            {
                held[static_cast<std::size_t>(ParseKey(name.get<std::string>()))] = true;
            }
            for (std::size_t i = 0; i < held.size(); ++i) sample.Set(static_cast<Key>(i), held[i]);
        }
        if (item.contains("taps"))
        {
            const auto& taps = item.at("taps");
            if (!taps.is_array()) throw std::invalid_argument("taps must be an array of key names");
            for (const auto& name : taps)
            {
                auto key = ParseKey(name.get<std::string>());
                if (sample.Down(key) || sample.Pressed(key) || sample.Released(key))
                {
                    throw std::invalid_argument("Tap requires a distinct idle key");
                }
                sample.Set(key, true);
                sample.Set(key, false);
            }
        }
        if (item.contains("cursor")) sample.cursor = Point(item.at("cursor"));
        sample.delta = item.contains("delta") ? Point(item.at("delta")) : V2{};
        result.push_back({.tick = tick, .sample = sample});
    }
    return result;
}

Json Observe(const Game& game, std::uint64_t tick)
{
    const auto status = game.Inspect();
    std::string_view outcome;
    switch (status.outcome)
    {
    case Outcome::Won:
        outcome = "won";
        break;
    case Outcome::Lost:
        outcome = "lost";
        break;
    case Outcome::Draw:
        outcome = "draw";
        break;
    case Outcome::Running:
        outcome = "running";
        break;
    }
    return {{"tick", tick}, {"score", status.score}, {"outcome", outcome}, {"message", status.message}};
}

void ValidateCheck(const Json& check)
{
    CheckKeys(check, {"tick", "outcome", "score", "message"});
    if (!check.contains("outcome") && !check.contains("score") && !check.contains("message"))
    {
        throw std::invalid_argument("Check requires an outcome, score or message");
    }
    if (check.contains("outcome") && check.at("outcome") != "running" && check.at("outcome") != "won" &&
        check.at("outcome") != "lost" && check.at("outcome") != "draw")
    {
        throw std::invalid_argument("Expected outcome running, won, lost or draw");
    }
    if (check.contains("score") && !check.at("score").is_number_integer())
    {
        throw std::invalid_argument("Expected integer score");
    }
    if (check.contains("message") && !check.at("message").is_string())
    {
        throw std::invalid_argument("Expected string message");
    }
}

void Check(const Game& game, std::uint64_t tick, const Json& check)
{
    const auto observed = Observe(game, tick);
    for (const auto& [key, expected] : check.items())
    {
        if (expected != observed.at(key))
        {
            throw AssertionFailed{{{"tick", tick}, {"field", key}, {"expected", expected}, {"observed", observed}}};
        }
    }
}
}  // namespace

Json Simulate(const GameHost& host, const Scene& scene, const Json& scenario)
{
    CheckKeys(scenario, {"version", "name", "ticks", "seed", "inputs", "checks", "expect"});
    if (scenario.contains("version") && Count(scenario.at("version"), "version", 1) != 1)
    {
        throw std::invalid_argument("Unsupported scenario version");
    }
    const auto ticks = Count(scenario.at("ticks"), "ticks", max_ticks);
    const auto seed =
        scenario.contains("seed") ? Count(scenario.at("seed"), "seed", std::numeric_limits<std::uint64_t>::max()) : 1;
    const auto inputs = Inputs(scenario.value("inputs", Json::array()), ticks);
    const auto checks = scenario.value("checks", Json::array());
    if (!checks.is_array()) throw std::invalid_argument("checks must be an array");
    std::vector<std::uint64_t> check_ticks;
    check_ticks.reserve(checks.size());
    for (const auto& check : checks)
    {
        ValidateCheck(check);
        const auto tick = Count(check.at("tick"), "checkpoint tick", ticks);
        if (!check_ticks.empty() && tick < check_ticks.back())
        {
            throw std::invalid_argument("Checks must be in chronological order");
        }
        check_ticks.push_back(tick);
    }
    if (scenario.contains("expect"))
    {
        const auto& expect = scenario.at("expect");
        CheckKeys(expect, {"outcome", "score", "message"});
        ValidateCheck(expect);
    }

    auto game = InstantiateGame(host.factory, scene, seed, GameMode::Play);
    if (host.activate) host.activate(*game);
    auto change = inputs.begin();
    std::size_t checkpoint = 0;
    Input input;
    for (std::uint64_t tick = 0; tick <= ticks; ++tick)
    {
        if (tick)
        {
            if (change != inputs.end() && change->tick == tick) input = (change++)->sample;
            game->Tick(input);
            input.ClearEdges();
        }
        while (checkpoint != check_ticks.size() && check_ticks[checkpoint] == tick)
        {
            Check(*game, tick, checks[checkpoint++]);
        }
    }
    if (scenario.contains("expect")) Check(*game, ticks, scenario.at("expect"));
    auto result = Observe(*game, ticks);
    result["seed"] = seed;
    result["checks"] = checks.size() + scenario.count("expect");
    return result;
}
}  // namespace keke::cli
