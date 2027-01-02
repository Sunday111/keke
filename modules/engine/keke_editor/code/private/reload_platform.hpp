#pragma once

#include <filesystem>
#include <memory>
#include <string>
#include <string_view>

namespace keke
{
// One non-blocking event queue for a set of directories. Report both changes
// if events are lost so the caller can rescan and rebuild.
class DirectoryEvents
{
public:
    struct Changes
    {
        bool files{};
        bool directories{};
    };

    static std::unique_ptr<DirectoryEvents> Create();
    virtual ~DirectoryEvents() = default;
    virtual void Add(const std::filesystem::path& directory) = 0;
    virtual Changes Poll(bool (*accept)(const std::filesystem::path&)) = 0;
};

std::string RunGameplayBuild(std::string_view slug, bool check_only = false);
}  // namespace keke
