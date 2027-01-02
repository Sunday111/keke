#pragma once

#include <chrono>
#include <keke_game/game.hpp>
#include <map>
#include <optional>

#include "reload_platform.hpp"

namespace keke
{
class GameplayWatcher
{
public:
    using Time = std::chrono::steady_clock::time_point;
    explicit GameplayWatcher(std::filesystem::path root);
    ~GameplayWatcher() = default;
    GameplayWatcher(const GameplayWatcher&) = delete;
    GameplayWatcher& operator=(const GameplayWatcher&) = delete;

    static std::filesystem::path SourceRoot(std::string_view slug);
    void Poll(Time now);
    bool Pending() const { return deadline_.has_value(); }
    bool Due(Time now) const { return deadline_ && now >= *deadline_; }
    void Started() { deadline_.reset(); }

private:
    bool Refresh(bool directories_changed);
    std::filesystem::path root_;
    std::unique_ptr<DirectoryEvents> events_;
    std::map<std::filesystem::path, std::filesystem::file_time_type> sources_;
    std::optional<Time> deadline_;
    bool rescan_{};
};

class GameModule;
class GameplayCode
{
public:
    explicit GameplayCode(std::string_view slug, std::string_view target);
    GameModule* (*module)(){};
    ~GameplayCode();
    GameplayCode(const GameplayCode&) = delete;
    GameplayCode& operator=(const GameplayCode&) = delete;

private:
    struct Linker;
    std::unique_ptr<Linker> linker_;
};
}  // namespace keke
