#pragma once
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>

namespace keke
{
// One lock domain per directory, shared by document and catalogue writers.
// Hold the same exclusive lock from the final revision checks through publication.
class DirectoryLock final
{
public:
    enum class Access : std::uint8_t
    {
        Read,
        Write
    };
    explicit DirectoryLock(const std::filesystem::path& directory, Access access);
    DirectoryLock(const DirectoryLock&) = delete;
    DirectoryLock& operator=(const DirectoryLock&) = delete;
    ~DirectoryLock() { Close(); }

    // Upgrading can release the read lock. Recheck state after this call.
    void Upgrade();
    void RequireWrite(const std::filesystem::path& directory) const;
    void Sync() const;

private:
    void Close() noexcept;
    std::filesystem::path directory_;
    int fd_;
    Access access_;
};

[[nodiscard]] std::string Fingerprint(std::string_view bytes);
}  // namespace keke
