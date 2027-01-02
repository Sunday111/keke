#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>

#include <cerrno>
#include <cstdint>
#include <format>
#include <keke_storage/directory_lock.hpp>
#include <stdexcept>
#include <system_error>

namespace keke
{
namespace fs = std::filesystem;
DirectoryLock::DirectoryLock(const fs::path& directory, Access access)
    : directory_(fs::canonical(directory)),
      // NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg): POSIX open flags.
      fd_(open(directory_.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW)),
      access_(access)
{
    if (fd_ < 0) throw std::system_error(errno, std::generic_category(), directory_.string());
    if (flock(fd_, access == Access::Write ? LOCK_EX : LOCK_SH) != 0)
    {
        const auto error = errno;
        Close();
        throw std::system_error(error, std::generic_category(), directory_.string());
    }
}

void DirectoryLock::Close() noexcept
{
    close(fd_);
}

void DirectoryLock::Upgrade()
{
    if (access_ == Access::Write) return;
    if (flock(fd_, LOCK_EX) != 0) throw std::system_error(errno, std::generic_category(), directory_.string());
    access_ = Access::Write;
}
void DirectoryLock::RequireWrite(const fs::path& directory) const
{
    if (access_ != Access::Write || directory_ != fs::canonical(directory))
    {
        throw std::logic_error("Expected an exclusive lock on " + directory.string());
    }
}
void DirectoryLock::Sync() const
{
    if (fsync(fd_) != 0) throw std::system_error(errno, std::generic_category(), directory_.string());
}
std::string Fingerprint(std::string_view bytes)
{
    std::uint64_t value = 14695981039346656037ULL;
    for (char c : bytes) value = (value ^ static_cast<unsigned char>(c)) * 1099511628211ULL;
    return std::format("{:016x}", value);
}
}  // namespace keke
