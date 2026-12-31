#include "scene_file.hpp"

#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <cstdint>
#include <format>
#include <keke_scene/scene.hpp>
#include <stdexcept>
#include <system_error>

namespace keke::scene_file
{
namespace
{
[[noreturn]] void Fail(const std::filesystem::path& file)
{
    throw std::system_error(errno, std::generic_category(), file.string());
}

struct Descriptor
{
    int fd;
    Descriptor(const std::filesystem::path& path, int descriptor) : fd(descriptor)
    {
        if (fd < 0) Fail(path);
    }
    Descriptor(const Descriptor&) = delete;
    Descriptor& operator=(const Descriptor&) = delete;
    ~Descriptor() { close(fd); }
};
}  // namespace

std::string Read(const std::filesystem::path& path)
{
    Descriptor source(path, open(path.c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK));
    struct stat info{};
    if (fstat(source.fd, &info) != 0) Fail(path);
    if (!S_ISREG(info.st_mode) || info.st_size < 0 || static_cast<std::uintmax_t>(info.st_size) > max_bytes)
        throw std::runtime_error("Expected a regular scene file of at most 16 MiB");
    std::string result(static_cast<std::size_t>(info.st_size), '\0');
    std::size_t offset = 0;
    while (offset < result.size())
    {
        const auto count = read(source.fd, result.data() + offset, result.size() - offset);
        if (count < 0)
        {
            if (errno == EINTR) continue;
            Fail(path);
        }
        if (count == 0) throw std::runtime_error("Scene changed during read");
        offset += static_cast<std::size_t>(count);
    }
    char extra;
    if (read(source.fd, &extra, 1) != 0) throw std::runtime_error("Scene changed during read");
    return result;
}

std::string Revision(std::string_view source)
{
    std::uint64_t hash = 14695981039346656037ULL;
    for (char c : source)
    {
        hash ^= static_cast<unsigned char>(c);
        hash *= 1099511628211ULL;
    }
    return std::format("{:016x}", hash);
}

void Write(const std::filesystem::path& path, std::string_view bytes, std::string_view expected_revision)
{
    if (bytes.size() > max_bytes) throw std::invalid_argument("Scene exceeds 16 MiB");
    const auto parent = path.has_parent_path() ? path.parent_path() : std::filesystem::path(".");
    Descriptor directory(parent, open(parent.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC));
    if (flock(directory.fd, LOCK_EX) != 0) Fail(parent);

    const auto status = std::filesystem::symlink_status(path);
    if (std::filesystem::exists(status) && !std::filesystem::is_regular_file(status))
        throw std::invalid_argument("Scene must be a regular file");
    if (!expected_revision.empty() && (!std::filesystem::exists(status) || Revision(Read(path)) != expected_revision))
        throw StaleRevision("Scene changed on disk. Reload and review changes before saving.");

    auto temporary = (parent / ".keke-save-XXXXXX").string();
    Descriptor target(path, mkstemp(temporary.data()));
    try
    {
        if (std::filesystem::exists(status) && fchmod(target.fd, static_cast<mode_t>(status.permissions()) & 0777) != 0)
            Fail(path);
        while (!bytes.empty())
        {
            const auto count = write(target.fd, bytes.data(), bytes.size());
            if (count < 0 && errno == EINTR) continue;
            if (count <= 0) Fail(path);
            bytes.remove_prefix(static_cast<std::size_t>(count));
        }
        if (fsync(target.fd) != 0) Fail(path);
        std::filesystem::rename(temporary, path);
    }
    catch (...)
    {
        unlink(temporary.c_str());
        throw;
    }
    if (fsync(directory.fd) != 0) Fail(parent);
}
}  // namespace keke::scene_file
