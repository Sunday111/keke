#pragma once
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cerrno>
#include <keke_scene/scene.hpp>
#include <system_error>

namespace keke
{
class PlayerProcess
{
public:
    PlayerProcess() = default;
    PlayerProcess(const PlayerProcess&) = delete;
    PlayerProcess& operator=(const PlayerProcess&) = delete;
    ~PlayerProcess() { Stop(); }
    void Stop() noexcept
    {
        if (child_ > 0)
        {
            kill(child_, SIGKILL);
            while (waitpid(child_, nullptr, 0) < 0 && errno == EINTR)
            {
            }
            child_ = -1;
        }
        Clean();
    }
    bool Poll()
    {
        if (child_ <= 0) return false;
        int status{};
        auto result = waitpid(child_, &status, WNOHANG);
        if (result == 0 || (result < 0 && errno == EINTR)) return true;
        child_ = -1;
        Clean();
        if (result < 0 || !WIFEXITED(status) || WEXITSTATUS(status) != 0)
            throw std::runtime_error("Standalone player exited abnormally");
        return false;
    }
    void Launch(
        const std::filesystem::path& executable,
        const Scene& draft,
        std::uint64_t seed,
        const std::filesystem::path& root)
    {
        if (Poll()) throw std::runtime_error("A standalone player is already running");
        auto path = (std::filesystem::temp_directory_path() / "keke-play-XXXXXX").string();
        if (!mkdtemp(path.data())) throw std::system_error(errno, std::generic_category(), "Create session");
        directory_ = path;
        try
        {
            auto snapshot = directory_ / "snapshot.json";
            auto copy = draft;
            copy.source.reset();
            SaveScene(snapshot, copy);
            std::array<std::string, 7> args{
                executable.string(),
                "--snapshot",
                snapshot.string(),
                "--seed",
                std::to_string(seed),
                "--asset-root",
                root.string()};
            std::array<char*, 8> pointers{};
            for (std::size_t i = 0; i < args.size(); ++i) pointers[i] = args[i].data();
            pid_t child{};
            if (int code = posix_spawn(&child, executable.c_str(), nullptr, nullptr, pointers.data(), environ))
                throw std::system_error(code, std::generic_category(), "Build the matching player before launching it");
            child_ = child;
        }
        catch (...)
        {
            Clean();
            throw;
        }
    }

private:
    void Clean() noexcept
    {
        if (directory_.empty()) return;
        std::error_code error;
        std::filesystem::remove(directory_ / "snapshot.json", error);
        std::filesystem::remove(directory_, error);
        directory_.clear();
    }
    std::filesystem::path directory_;
    pid_t child_ = -1;
};
}  // namespace keke
