#if defined(KEKE_HOT_RELOAD) && defined(__linux__)
#include <fcntl.h>
#include <spawn.h>
#include <sys/inotify.h>
#include <sys/wait.h>
#include <unistd.h>

#include <array>
#include <cerrno>
#include <edt/functional/on_scope_leave.hpp>
#include <system_error>

#include "reload_platform.hpp"

namespace keke
{
namespace
{
class LinuxEvents final : public DirectoryEvents
{
public:
    LinuxEvents()
    {
        if (fd_ < 0) throw std::system_error(errno, std::generic_category(), "inotify_init1");
    }
    LinuxEvents(const LinuxEvents&) = delete;
    LinuxEvents& operator=(const LinuxEvents&) = delete;
    ~LinuxEvents() override { close(fd_); }

    void Add(const std::filesystem::path& directory) override
    {
        constexpr auto events = IN_MODIFY | IN_CLOSE_WRITE | IN_MOVED_TO | IN_MOVED_FROM | IN_CREATE | IN_DELETE |
                                IN_MOVE_SELF | IN_DELETE_SELF;
        if (inotify_add_watch(fd_, directory.c_str(), events) < 0 && errno != ENOENT)
        {
            throw std::system_error(errno, std::generic_category(), directory.string());
        }
    }

    Changes Poll(bool (*accept)(const std::filesystem::path&)) override
    {
        Changes changes;
        alignas(inotify_event) std::array<char, 4096> buffer{};
        for (;;)
        {
            const auto count = read(fd_, buffer.data(), buffer.size());
            if (count < 0 && errno == EINTR) continue;
            if (count < 0 && errno == EAGAIN) return changes;
            if (count < 0) throw std::system_error(errno, std::generic_category(), "inotify read");
            if (!count) return changes;
            for (auto* pos = buffer.data(); pos < buffer.data() + count;)
            {
                const auto& event = *reinterpret_cast<const inotify_event*>(pos);
                pos += sizeof(event) + event.len;
                if (event.mask & IN_Q_OVERFLOW) return {.files = true, .directories = true};
                if (event.mask & (IN_ISDIR | IN_IGNORED | IN_MOVE_SELF | IN_DELETE_SELF))
                {
                    changes.directories = true;
                }
                else if (event.len && accept(event.name))
                {
                    changes.files = true;
                }
            }
        }
    }

private:
    int fd_ = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
};
}  // namespace

std::unique_ptr<DirectoryEvents> DirectoryEvents::Create()
{
    return std::make_unique<LinuxEvents>();
}

std::string RunGameplayBuild(std::string_view slug, bool check_only)
{
    std::array<std::string, 4> tokens{"python3", KEKE_RELOAD_SCRIPT, std::string(slug), std::to_string(getpid())};
    std::string check = "--check-only";
    std::array<char*, 6> args{
        tokens[0].data(),
        tokens[1].data(),
        tokens[2].data(),
        tokens[3].data(),
        check_only ? check.data() : nullptr,
        nullptr};
    std::array<int, 2> channel{};
    if (pipe2(channel.data(), O_CLOEXEC) != 0) throw std::system_error(errno, std::generic_category(), "Build pipe");
    posix_spawn_file_actions_t actions;
    pid_t child{};
    int error = posix_spawn_file_actions_init(&actions);
    if (!error)
    {
        error = posix_spawn_file_actions_addchdir_np(&actions, KEKE_RELOAD_BUILD);
        if (!error) error = posix_spawn_file_actions_adddup2(&actions, channel[1], STDOUT_FILENO);
        if (!error) error = posix_spawn_file_actions_adddup2(&actions, channel[1], STDERR_FILENO);
        if (!error) error = posix_spawnp(&child, args.front(), &actions, nullptr, args.data(), environ);
        posix_spawn_file_actions_destroy(&actions);
    }
    close(channel[1]);
    if (error)
    {
        close(channel[0]);
        throw std::system_error(error, std::generic_category(), "Cannot start gameplay build");
    }
    std::string output;
    int status{};
    {
        auto cleanup = edt::OnScopeLeave(
            [&]
            {
                close(channel[0]);
                while (waitpid(child, &status, 0) < 0)
                {
                    if (errno == EINTR) continue;
                    error = errno;
                    break;
                }
            });
        std::array<char, 4096> buffer{};
        for (;;)
        {
            auto count = read(channel[0], buffer.data(), buffer.size());
            if (count < 0 && errno == EINTR) continue;
            if (count < 0) error = errno;
            if (count <= 0) break;
            output.append(buffer.data(), static_cast<std::size_t>(count));
        }
    }
    if (error) throw std::system_error(error, std::generic_category(), "Collect gameplay build result");
    if (!WIFEXITED(status) || WEXITSTATUS(status)) throw std::runtime_error(output);
    return (std::filesystem::path(KEKE_RELOAD_BUILD) / ("gameplay-" + std::to_string(getpid()) + ".o")).string();
}
}  // namespace keke
#endif
