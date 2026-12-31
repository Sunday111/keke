#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstdint>
#include <format>
#include <fstream>
#include <keke_assets/catalogue.hpp>
#include <keke_import/obj.hpp>
#include <klvk/image/image_decoder.hpp>
#include <map>
#include <nlohmann/json.hpp>
#include <random>
#include <set>
#include <span>
#include <stdexcept>

namespace keke
{
namespace
{
namespace fs = std::filesystem;
using Json = nlohmann::json;
constexpr std::string_view suffix = ".meta.json";

class WriteLock
{
public:
    explicit WriteLock(const fs::path& root) : fd_(open(root.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC))
    {
        if (fd_ < 0) throw std::system_error(errno, std::generic_category(), root.string());
        if (flock(fd_, LOCK_EX) != 0)
        {
            auto code = errno;
            close(fd_);
            throw std::system_error(code, std::generic_category(), root.string());
        }
    }
    WriteLock(const WriteLock&) = delete;
    WriteLock& operator=(const WriteLock&) = delete;
    ~WriteLock() { close(fd_); }

private:
    int fd_;
};

std::string Kind(const fs::path& path)
{
    auto ext = path.extension().string();
    for (char& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (ext == ".obj") return "mesh";
    if (ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".ppm") return "texture";
    return {};
}

std::string Hash(std::string_view data)
{
    std::uint64_t value = 14695981039346656037ULL;
    for (char c : data) value = (value ^ static_cast<unsigned char>(c)) * 1099511628211ULL;
    return std::format("{:016x}", value);
}

std::string NewId()
{
    std::random_device random;
    std::string id = "00000000-0000-4000-8000-000000000000";
    for (std::size_t i = 0; i < id.size(); ++i)
        if (id[i] == '0') id[i] = "0123456789abcdef"[random() & 15u];
    return id;
}

void CheckId(std::string_view id)
{
    constexpr std::string_view pattern = "00000000-0000-0000-0000-000000000000";
    if (id.size() != pattern.size() || id == pattern) throw std::invalid_argument("Invalid asset ID");
    for (std::size_t i = 0; i < id.size(); ++i)
        if (pattern[i] == '-' ? id[i] != '-' : !std::string_view("0123456789abcdef").contains(id[i]))
            throw std::invalid_argument("Invalid asset ID");
}

fs::path Checked(const fs::path& root, const fs::path& path)
{
    if (path.empty() || path.is_absolute() || Kind(path).empty() || path.string().contains('\0'))
        throw std::invalid_argument("Expected a content-relative mesh or texture path");
    auto current = root;
    for (const auto& part : path)
    {
        if (part == ".." || part == "." || part == ".keke")
            throw std::invalid_argument("Invalid asset path " + path.string());
        current /= part;
        if (fs::is_symlink(fs::symlink_status(current)))
            throw std::invalid_argument("Asset symlink: " + current.string());
    }
    return current;
}

fs::path Sidecar(const fs::path& path)
{
    return path.string() + std::string(suffix);
}

std::string Read(const fs::path& path)
{
    if (!fs::is_regular_file(fs::symlink_status(path)))
        throw std::invalid_argument("Missing or non-regular asset: " + path.string());
    auto size = fs::file_size(path);
    if (size > 32 * 1024 * 1024) throw std::invalid_argument("Asset exceeds 32 MiB: " + path.string());
    std::ifstream file(path, std::ios::binary);
    std::string result(static_cast<std::size_t>(size), '\0');
    if (!file.read(result.data(), static_cast<std::streamsize>(size)))
        throw std::runtime_error("Cannot read " + path.string());
    return result;
}

void Publish(const fs::path& path, std::string_view data)
{
    fs::create_directories(path.parent_path());
    const auto tmp = path.parent_path() / (".import-" + NewId());
    try
    {
        std::ofstream output(tmp, std::ios::binary);
        output.write(data.data(), static_cast<std::streamsize>(data.size()));
        output.close();
        if (!output) throw std::runtime_error("Cannot write " + path.string());
        fs::rename(tmp, path);
    }
    catch (...)
    {
        std::error_code ignored;
        fs::remove(tmp, ignored);
        throw;
    }
}

std::vector<fs::path> Files(const fs::path& root)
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
        if (it->is_regular_file() && (!Kind(path).empty() || path.string().ends_with(suffix)))
            files.push_back(path.lexically_relative(root));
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
        throw std::invalid_argument("Unsupported asset metadata: " + relative.string());
    asset.dependencies = meta.at("dependencies").get<std::vector<std::string>>();
    for (const auto& dep : asset.dependencies) CheckId(dep);
    asset.generation = meta.value("generation", std::string{});
    return asset;
}

std::string Generation(std::string_view data, Json meta, const std::vector<Asset>& assets)
{
    meta.erase("generation");
    std::string key = Hash(data) + meta.dump();
    for (const auto& dependency : meta.at("dependencies"))
    {
        auto found = std::ranges::find(assets, dependency.get<std::string>(), &Asset::id);
        if (found == assets.end()) throw std::invalid_argument("Missing dependency " + dependency.dump());
        key += found->generation;
    }
    return Hash(key);
}

void CheckRevision(const Catalogue& catalogue, std::string_view expected)
{
    if (!expected.empty() && catalogue.Revision() != expected) throw AssetConflict("Stale asset revision");
}

std::string Cook(const fs::path& path, std::string_view source)
{
    if (Kind(path) == "mesh")
    {
        auto mesh = ParseObj(source);
        if (!mesh)
            throw std::invalid_argument(
                std::format("{}:{}: {}", path.string(), mesh.error().line, mesh.error().message));
        Json data = {{"indices", mesh->indices}, {"vertices", Json::array()}, {"materials", Json::array()}};
        auto& vertices = data["vertices"];
        for (const auto& [p, n, uv] : mesh->vertices)
            vertices.push_back({p.x(), p.y(), p.z(), n.x(), n.y(), n.z(), uv.x(), uv.y()});
        for (const auto& range : mesh->materials)
            data["materials"].push_back({range.name, range.first_index, range.index_count});
        const auto bytes = Json::to_cbor(data);
        return std::string(bytes.begin(), bytes.end());
    }
    auto ext = path.extension().string();
    for (char& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    const bool matching = (ext == ".ppm" && source.starts_with("P6")) ||
                          (ext == ".png" && source.starts_with("\x89PNG\r\n\x1a\n")) ||
                          ((ext == ".jpg" || ext == ".jpeg") && source.starts_with("\xff\xd8"));
    std::span<const edt::u8> bytes(reinterpret_cast<const edt::u8*>(source.data()), source.size());
    if (!matching || !klvk::DecodeImage(bytes, klvk::PixelFormat::RGBA8, {.max_pixels = 16ULL * 1024 * 1024}))
        throw std::invalid_argument("Invalid or oversized texture " + path.string());
    return std::string(source);
}
}  // namespace

Catalogue::Catalogue(const fs::path& content_root, fs::path cache_root) : root_(fs::canonical(content_root))
{
    auto project = root_.parent_path().filename() == "content" ? root_.parent_path().parent_path() : root_;
    cache_ = cache_root.empty() ? project / ".keke" / "imported" : std::move(cache_root);
}

std::string Catalogue::Revision() const
{
    std::string bytes;
    for (const auto& path : Files(root_)) bytes += Hash(path.string()) + Hash(Read(root_ / path));
    return Hash(bytes);
}

std::vector<Asset> Catalogue::List() const
{
    std::vector<Asset> assets;
    std::map<std::string, std::size_t> index;
    std::vector<Json> metadata;
    for (const auto& path : Files(root_))
    {
        if (!path.string().ends_with(suffix)) continue;
        const fs::path source = path.string().substr(0, path.string().size() - suffix.size());
        Checked(root_, source);
        metadata.push_back(Json::parse(Read(root_ / path)));
        Asset asset = Describe(source, metadata.back());
        auto [it, inserted] = index.emplace(asset.id, assets.size());
        if (!inserted)
            throw std::invalid_argument(
                "Duplicate asset ID: " + assets[it->second].path.string() + " and " + source.string());
        assets.push_back(std::move(asset));
    }
    std::vector<bool> done(assets.size());
    std::set<std::string> visiting;
    auto visit = [&](this auto& self, std::size_t i) -> void
    {
        if (done[i]) return;
        auto& asset = assets[i];
        if (!visiting.insert(asset.id).second || visiting.size() > 128)
            throw std::invalid_argument("Cyclic or too deep asset dependency at " + asset.path.string());
        for (const auto& dep : asset.dependencies)
        {
            if (!index.contains(dep)) throw std::invalid_argument(asset.path.string() + ": missing dependency " + dep);
            auto j = index.at(dep);
            self(j);
            if (assets[j].stale) asset.stale = true;
        }
        if (asset.generation != Generation(Read(root_ / asset.path), metadata[i], assets)) asset.stale = true;
        visiting.erase(asset.id);
        done[i] = true;
    };
    for (std::size_t i = 0; i < assets.size(); ++i) visit(i);
    return assets;
}

std::vector<std::string> Catalogue::Dependencies(std::string_view id, bool reverse) const
{
    auto assets = List();
    auto found = std::ranges::find(assets, id, &Asset::id);
    if (found == assets.end()) throw std::invalid_argument("Unknown asset ID");
    if (!reverse) return found->dependencies;
    std::vector<std::string> dependants;
    for (const auto& asset : assets)
        if (std::ranges::find(asset.dependencies, id) != asset.dependencies.end()) dependants.push_back(asset.id);
    return dependants;
}

std::vector<std::string> Catalogue::Validate() const
{
    std::vector<std::string> issues;
    try
    {
        auto assets = List();
        if (fs::exists(root_ / "required-assets.json"))
        {
            auto required = Json::parse(Read(root_ / "required-assets.json")).get<std::vector<std::string>>();
            for (const auto& path : required)
                if (!fs::is_regular_file(Checked(root_, path))) issues.push_back("Missing game asset: " + path);
        }
        for (const auto& path : Files(root_))
            if (!Kind(path).empty() && !fs::exists(Sidecar(root_ / path)))
                issues.push_back("Unimported: " + path.string());
        for (const auto& asset : assets)
        {
            if (asset.stale) issues.push_back("Reimport required: " + asset.path.string());
            try
            {
                Cook(asset.path, Read(root_ / asset.path));
            }
            catch (const std::exception& error)
            {
                issues.emplace_back(error.what());
            }
        }
    }
    catch (const std::exception& error)
    {
        issues.emplace_back(error.what());
    }
    return issues;
}

fs::path Catalogue::Artifact(const Asset& asset) const
{
    CheckId(asset.id);
    if (asset.generation.size() != 16 || asset.generation.find_first_not_of("0123456789abcdef") != std::string::npos)
        throw std::invalid_argument("Invalid artifact generation");
    return cache_ / asset.id / asset.generation;
}

Asset Catalogue::Import(const fs::path& relative_path, std::string_view expected_revision)
{
    WriteLock lock(root_);
    const auto path = Checked(root_, relative_path);
    const auto sidecar = Sidecar(path);
    auto revision = Revision();
    if (!expected_revision.empty() && expected_revision != revision) throw AssetConflict("Stale asset revision");
    auto assets = List();
    const auto data = Read(path);
    Json meta;
    if (fs::exists(sidecar))
        meta = Json::parse(Read(sidecar));
    else
    {
        std::string id;
        do
        {
            id = NewId();
        } while (std::ranges::find(assets, id, &Asset::id) != assets.end());
        meta = {
            {"id", id},
            {"kind", Kind(path)},
            {"version", 1},
            {"settings", Json::object()},
            {"dependencies", Json::array()}};
    }
    auto asset = Describe(relative_path, meta);
    for (const auto& dep : asset.dependencies)
        if (auto related = std::ranges::find(assets, dep, &Asset::id); related == assets.end() || related->stale)
            throw std::invalid_argument("Reimport dependency first: " + dep);
    asset.generation = Generation(data, meta, assets);
    const auto artifact = Artifact(asset);
    for (auto curr = artifact; !curr.empty() && curr != curr.root_path(); curr = curr.parent_path())
        if (fs::is_symlink(fs::symlink_status(curr))) throw std::invalid_argument("Cache symlink: " + curr.string());
    const auto payload = Cook(path, data);
    if (!fs::exists(artifact) || Read(artifact) != payload) Publish(artifact, payload);
    CheckRevision(*this, revision);
    if (meta.value("generation", std::string{}) != asset.generation)
    {
        meta["generation"] = asset.generation;
        Publish(sidecar, meta.dump(2) + "\n");
    }
    return asset;
}

Asset Catalogue::Move(std::string_view id, const fs::path& destination, std::string_view expected_revision)
{
    WriteLock lock(root_);
    auto assets = List();
    auto found = std::ranges::find(assets, id, &Asset::id);
    if (found == assets.end()) throw std::invalid_argument("Unknown asset ID");
    const auto reference = found->path.generic_string();
    for (const auto& entry : fs::recursive_directory_iterator(root_))
    {
        const auto& path = entry.path();
        if (path.extension() != ".json" || path.string().ends_with(suffix) || !entry.is_regular_file()) continue;
        auto data = Json::parse(Read(path), nullptr, false);
        if (path.filename() == "required-assets.json" && data.is_array() &&
            std::find(data.begin(), data.end(), reference) != data.end())
            throw std::invalid_argument("Asset required by game code: " + reference);
        if (data.is_discarded() || !data.is_object() || !data.contains("objects")) continue;
        auto uses = [&](this auto& self, const Json& node) -> bool
        {
            if (node.is_string()) return node.get_ref<const std::string&>() == reference;
            if (node.is_structured())
                for (const auto& value : node)
                    if (self(value)) return true;
            return false;
        };
        if (uses(data)) throw std::invalid_argument("Asset still referenced by " + path.string());
    }
    auto from = root_ / found->path;
    auto to = Checked(root_, destination);
    if (from.extension() != to.extension() || fs::exists(to) || fs::exists(fs::symlink_status(Sidecar(to))))
        throw std::invalid_argument("Conflicting asset destination: " + destination.string());
    CheckRevision(*this, expected_revision);
    fs::create_directories(to.parent_path());
    fs::rename(from, to);
    try
    {
        fs::rename(Sidecar(from), Sidecar(to));
    }
    catch (...)
    {
        fs::rename(to, from);
        throw;
    }
    found->path = destination;
    return *found;
}
}  // namespace keke
