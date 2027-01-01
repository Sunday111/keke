#include "asset_files.hpp"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstdint>
#include <format>
#include <initializer_list>
#include <keke_assets/catalogue.hpp>
#include <keke_storage/json.hpp>
#include <map>
#include <nlohmann/json.hpp>
#include <random>
#include <set>
#include <span>
#include <stdexcept>
#include <system_error>
#include <utility>

namespace keke::asset_files
{
using Json = nlohmann::json;

constexpr std::string_view pending = ".keke-move.pending";
constexpr std::string_view committed = ".keke-move.committed";

[[noreturn]] void Fail(const fs::path& path)
{
    throw std::system_error(errno, std::generic_category(), path.string());
}

struct Descriptor
{
    int fd;
    Descriptor(const fs::path& path, int flags)
        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg): POSIX open flags.
        : fd(open(path.c_str(), flags | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK, 0600))
    {
        if (fd < 0) Fail(path);
    }
    Descriptor(const Descriptor&) = delete;
    Descriptor& operator=(const Descriptor&) = delete;
    ~Descriptor() { close(fd); }
};

void Sync(const fs::path& path)
{
    Descriptor file(path, O_RDONLY);
    if (fsync(file.fd) != 0) Fail(path);
}

bool Present(const fs::path& path)
{
    return fs::exists(fs::symlink_status(path));
}

void Rename(const fs::path& from, const fs::path& to)
{
    if (renameat2(AT_FDCWD, from.c_str(), AT_FDCWD, to.c_str(), RENAME_NOREPLACE) != 0) Fail(to);
}

std::string_view Kind(const fs::path& path)
{
    auto ext = path.extension().string();
    for (char& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (ext == ".obj") return "mesh";
    if (ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".ppm") return "texture";
    return {};
}

std::string NewId()
{
    std::random_device random;
    std::string id = "00000000-0000-4000-8000-000000000000";
    for (char& i : id)
    {
        if (i == '0') i = "0123456789abcdef"[random() & 15u];
    }
    return id;
}

void CheckId(std::string_view id)
{
    constexpr std::string_view pattern = "00000000-0000-0000-0000-000000000000";
    if (id.size() != pattern.size() || id == pattern) throw std::invalid_argument("Invalid asset ID");
    for (std::size_t i = 0; i < id.size(); ++i)
    {
        if (pattern[i] == '-' ? id[i] != '-' : !std::string_view("0123456789abcdef").contains(id[i]))
        {
            throw std::invalid_argument("Invalid asset ID");
        }
    }
}

fs::path Checked(const fs::path& root, const fs::path& path)
{
    if (path.empty() || path.is_absolute() || Kind(path).empty() || path.native().contains('\0') ||
        path.native().contains('\\') || path.native().contains(':') || path.native().contains("//"))
    {
        throw std::invalid_argument("Expected a content-relative mesh or texture path");
    }
    auto current = root;
    for (const auto& part : path)
    {
        if (part == ".." || part == "." || part == ".keke" || part == pending || part == committed)
        {
            throw std::invalid_argument("Invalid asset path " + path.string());
        }
        current /= part;
        if (fs::is_symlink(fs::symlink_status(current)))
        {
            throw std::invalid_argument("Asset symlink: " + current.string());
        }
    }
    return current;
}

fs::path Sidecar(const fs::path& path)
{
    return path.string() + std::string(suffix);
}

std::string Read(const fs::path& path, std::size_t limit)
{
    if (!fs::is_regular_file(fs::symlink_status(path)))
    {
        throw std::invalid_argument("Missing or non-regular asset: " + path.string());
    }
    Descriptor file(path, O_RDONLY);
    struct stat info{};
    if (fstat(file.fd, &info) != 0) Fail(path);
    if (!S_ISREG(info.st_mode) || info.st_size < 0 || std::cmp_greater(info.st_size, limit))
    {
        throw std::invalid_argument("Invalid or oversized asset: " + path.string());
    }
    std::string result(static_cast<std::size_t>(info.st_size), '\0');
    std::size_t offset = 0;
    while (offset < result.size())
    {
        const auto size = read(file.fd, result.data() + offset, result.size() - offset);
        if (size < 0 && errno == EINTR) continue;
        if (size < 0) Fail(path);
        if (size == 0) throw AssetConflict("Asset changed while reading: " + path.string());
        offset += static_cast<std::size_t>(size);
    }
    char extra = 0;
    if (read(file.fd, &extra, 1) != 0) throw AssetConflict("Asset changed while reading: " + path.string());
    return result;
}

Json ReadJson(const fs::path& path)
{
    return ParseDocument(path, Read(path));
}

void Publish(const fs::path& path, std::initializer_list<std::string_view> parts, bool replace)
{
    const auto parent = path.parent_path();
    fs::create_directories(parent);
    const auto temporary = parent / (".import-" + NewId());
    Descriptor target(temporary, O_WRONLY | O_CREAT | O_EXCL);
    try
    {
        for (auto bytes : parts)
        {
            while (!bytes.empty())
            {
                const auto count = write(target.fd, bytes.data(), bytes.size());
                if (count < 0 && errno == EINTR) continue;
                if (count <= 0) Fail(temporary);
                bytes.remove_prefix(static_cast<std::size_t>(count));
            }
        }
        if (fsync(target.fd) != 0) Fail(temporary);
        if (replace)
        {
            fs::rename(temporary, path);
        }
        else
        {
            Rename(temporary, path);
        }
        Sync(parent);
    }
    catch (...)
    {
        unlink(temporary.c_str());
        throw;
    }
}

std::vector<fs::path> Files(const fs::path& root, FileSet set)
{
    std::vector<fs::path> files;
    for (auto it = fs::recursive_directory_iterator(root); it != fs::recursive_directory_iterator(); ++it)
    {
        const auto& path = it->path();
        if (path.filename() == ".keke")
        {
            it.disable_recursion_pending();
            continue;
        }
        if (it->is_symlink()) throw std::invalid_argument("Asset symlink: " + path.string());
        if (!it->is_regular_file()) continue;
        const bool sidecar = path.string().ends_with(suffix);
        if (set == FileSet::Documents ? path.extension() == ".json" && !sidecar : sidecar || !Kind(path).empty())
        {
            files.push_back(path.lexically_relative(root));
        }
    }
    std::ranges::sort(files);
    return files;
}

Asset Describe(const fs::path& relative, const Json& meta)
{
    Asset asset;
    asset.path = relative;
    asset.id = meta.at("id").get<std::string>();
    CheckId(asset.id);
    asset.kind = Kind(relative);
    if (meta.at("kind") != asset.kind || meta.at("version") != 1 || !meta.at("settings").is_object())
    {
        throw std::invalid_argument("Unsupported asset metadata: " + relative.string());
    }
    asset.dependencies = meta.at("dependencies").get<std::vector<std::string>>();
    for (const auto& dep : asset.dependencies) CheckId(dep);
    asset.generation = meta.value("generation", std::string{});
    return asset;
}

void SyncParents(const fs::path& from, const fs::path& to)
{
    Sync(from.parent_path());
    if (from.parent_path() != to.parent_path()) Sync(to.parent_path());
}

void RemoveJournal(const fs::path& root, const fs::path& journal)
{
    if (unlink(journal.c_str()) != 0) Fail(journal);
    Sync(root);
}

bool AtDestination(const fs::path& from, const fs::path& to, std::string_view original)
{
    const bool moved = Present(to);
    if (moved == Present(from) || Read(moved ? to : from) != original)
    {
        throw AssetConflict("Ambiguous asset move, inspect both paths: " + from.string() + " and " + to.string());
    }
    return moved;
}

void RecoverMove(const fs::path& root)
{
    const bool complete = Present(root / committed);
    if (complete && Present(root / pending)) throw AssetConflict("Conflicting asset move journals in " + root.string());
    const auto journal = root / (complete ? committed : pending);
    constexpr std::size_t max_header = 64 * 1024;
    const auto bytes = Read(journal, 2 * max_asset_size + max_header);
    const auto separator = bytes.find('\n');
    if (separator >= max_header) throw AssetConflict("Missing asset move header: " + journal.string());
    const std::string_view header(bytes.data(), separator);
    auto data = ParseDocument(journal, header);
    if (!data.is_object() || data.size() != 5 || data["version"] != 1 || !data["from"].is_string() ||
        !data["to"].is_string() || !data["id"].is_string() || !data["source_size"].is_number_unsigned() ||
        data.dump() != header)
    {
        throw AssetConflict("Invalid asset move journal: " + journal.string());
    }

    const auto from = Checked(root, data.at("from").get<std::string>());
    const auto to = Checked(root, data.at("to").get<std::string>());
    const auto size = data.at("source_size").get<std::size_t>();
    const auto payload = std::string_view(bytes).substr(separator + 1);
    if (from == to || from.extension() != to.extension() || size > max_asset_size || size >= payload.size() ||
        payload.size() - size > max_asset_size)
    {
        throw AssetConflict("Invalid asset move payload: " + journal.string());
    }
    const auto metadata = payload.substr(size);
    if (Describe(from, ParseDocument(journal, metadata)).id != data.at("id"))
    {
        throw AssetConflict("Wrong asset ID in " + journal.string());
    }

    const bool moved = AtDestination(from, to, payload.substr(0, size));
    const bool moved_meta = AtDestination(Sidecar(from), Sidecar(to), metadata);
    if ((!moved && moved_meta) || (complete && (!moved || !moved_meta)))
    {
        throw AssetConflict("Inconsistent asset move: " + journal.string());
    }
    if (!complete)
    {
        if (moved_meta)
        {
            Rename(Sidecar(to), Sidecar(from));
            SyncParents(from, to);
        }
        if (moved) Rename(to, from);
        SyncParents(from, to);
    }
    RemoveJournal(root, journal);
}

bool Interrupted(const fs::path& root)
{
    return Present(root / pending) || Present(root / committed);
}

void RecoverIfNeeded(const fs::path& root, const DirectoryLock& writer)
{
    writer.RequireWrite(root);
    if (Interrupted(root)) RecoverMove(root);
}

CatalogueLock::CatalogueLock(const fs::path& root, DirectoryLock::Access mode) : directory_(root, mode)
{
    if (!Interrupted(root)) return;
    directory_.Upgrade();
    RecoverIfNeeded(root, directory_);
}

void MovePair(
    const fs::path& root,
    const Asset& asset,
    const fs::path& destination,
    std::string_view source,
    std::string_view metadata)
{
    const auto from = root / asset.path;
    const auto to = root / destination;
    fs::create_directories(to.parent_path());
    for (auto parent = to.parent_path(); parent != root; parent = parent.parent_path()) Sync(parent);
    Sync(from);
    Sync(Sidecar(from));
    Sync(from.parent_path());
    const Json record = {
        {"version", 1},
        {"from", asset.path.generic_string()},
        {"to", destination.generic_string()},
        {"id", asset.id},
        {"source_size", source.size()}};
    Publish(root / pending, {record.dump() + "\n", source, metadata}, false);
    try
    {
        if (AtDestination(from, to, source) || AtDestination(Sidecar(from), Sidecar(to), metadata))
        {
            throw AssetConflict("Asset moved during preparation");
        }
        Rename(from, to);
        SyncParents(from, to);
        Rename(Sidecar(from), Sidecar(to));
        SyncParents(from, to);
        if (!AtDestination(from, to, source) || !AtDestination(Sidecar(from), Sidecar(to), metadata))
        {
            throw AssetConflict("Asset moved during publication");
        }
        Rename(root / pending, root / committed);
    }
    catch (...)
    {
        RecoverMove(root);
        throw;
    }
    Sync(root);
    RemoveJournal(root, root / committed);
}
}  // namespace keke::asset_files
