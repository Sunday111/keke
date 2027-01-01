#include <algorithm>
#include <format>
#include <keke_assets/catalogue.hpp>
#include <keke_import/obj.hpp>
#include <keke_storage/json.hpp>
#include <klvk/image/image_decoder.hpp>
#include <map>
#include <nlohmann/json.hpp>
#include <set>
#include <span>
#include <stdexcept>

#include "asset_files.hpp"

namespace keke
{
namespace
{
namespace fs = std::filesystem;
using asset_files::CatalogueLock;
using asset_files::Checked;
using asset_files::CheckId;
using asset_files::Describe;
using asset_files::Files;
using asset_files::FileSet;
using asset_files::Kind;
using asset_files::MovePair;
using asset_files::NewId;
using asset_files::Present;
using asset_files::Publish;
using asset_files::Read;
using asset_files::ReadJson;
using asset_files::RecoverIfNeeded;
using asset_files::Sidecar;
using asset_files::suffix;
using Json = nlohmann::json;
std::string Generation(std::string_view data, Json meta, const std::vector<Asset>& assets)
{
    meta.erase("generation");
    std::string key = Fingerprint(data) + meta.dump();
    for (const auto& dependency : meta.at("dependencies"))
    {
        auto found = std::ranges::find(assets, dependency.get<std::string>(), &Asset::id);
        if (found == assets.end()) throw std::invalid_argument("Missing dependency " + dependency.dump());
        key += found->generation;
    }
    return Fingerprint(key);
}

std::string Cook(const fs::path& path, std::string_view source)
{
    if (Kind(path) == "mesh")
    {
        auto mesh = ParseObj(source);
        if (!mesh)
        {
            throw std::invalid_argument(
                std::format("{}:{}: {}", path.string(), mesh.error().line, mesh.error().message));
        }
        Json data = {{"indices", mesh->indices}, {"vertices", Json::array()}, {"materials", Json::array()}};
        auto& vertices = data["vertices"];
        for (const auto& [p, n, uv] : mesh->vertices)
        {
            vertices.push_back({p.x(), p.y(), p.z(), n.x(), n.y(), n.z(), uv.x(), uv.y()});
        }
        for (const auto& range : mesh->materials)
        {
            data["materials"].push_back({range.name, range.first_index, range.index_count});
        }
        const auto bytes = Json::to_cbor(data);
        return {bytes.begin(), bytes.end()};
    }
    auto ext = path.extension().string();
    for (char& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    const bool matching = (ext == ".ppm" && source.starts_with("P6")) ||
                          (ext == ".png" && source.starts_with("\x89PNG\r\n\x1a\n")) ||
                          ((ext == ".jpg" || ext == ".jpeg") && source.starts_with("\xff\xd8"));
    std::span<const edt::u8> bytes(reinterpret_cast<const edt::u8*>(source.data()), source.size());
    if (!matching || !klvk::DecodeImage(bytes, klvk::PixelFormat::RGBA8, {.max_pixels = 16ULL * 1024 * 1024}))
    {
        throw std::invalid_argument("Invalid or oversized texture " + path.string());
    }
    return std::string(source);
}
std::string ReadRevision(const fs::path& root)
{
    std::string bytes;
    for (const auto& path : Files(root)) bytes += Fingerprint(path.string()) + Fingerprint(Read(root / path));
    return Fingerprint(bytes);
}

std::vector<Asset> ReadAssets(const fs::path& root)
{
    std::vector<Asset> assets;
    std::map<std::string, std::size_t> index;
    std::vector<Json> metadata;
    for (const auto& path : Files(root))
    {
        if (!path.string().ends_with(suffix)) continue;
        const fs::path source = path.string().substr(0, path.string().size() - suffix.size());
        Checked(root, source);
        metadata.push_back(ReadJson(root / path));
        Asset asset = Describe(source, metadata.back());
        auto [it, inserted] = index.emplace(asset.id, assets.size());
        if (!inserted)
        {
            throw std::invalid_argument(
                "Duplicate asset ID: " + assets[it->second].path.string() + " and " + source.string());
        }
        assets.push_back(std::move(asset));
    }
    std::vector<bool> done(assets.size());
    std::set<std::string> visiting;
    auto visit = [&](this auto& self, std::size_t i) -> void
    {
        if (done[i]) return;
        auto& asset = assets[i];
        if (!visiting.insert(asset.id).second || visiting.size() > 128)
        {
            throw std::invalid_argument("Cyclic or too deep asset dependency at " + asset.path.string());
        }
        for (const auto& dep : asset.dependencies)
        {
            if (!index.contains(dep)) throw std::invalid_argument(asset.path.string() + ": missing dependency " + dep);
            auto j = index.at(dep);
            self(j);
            if (assets[j].stale) asset.stale = true;
        }
        if (asset.generation != Generation(Read(root / asset.path), metadata[i], assets)) asset.stale = true;
        visiting.erase(asset.id);
        done[i] = true;
    };
    for (std::size_t i = 0; i < assets.size(); ++i) visit(i);
    return assets;
}

std::set<std::string_view> AffectedAssets(const std::vector<Asset>& assets, std::string_view id)
{
    std::map<std::string_view, std::vector<std::string_view>> dependants;
    for (const auto& asset : assets)
    {
        for (const auto& dependency : asset.dependencies) dependants[dependency].push_back(asset.id);
    }
    std::set<std::string_view> affected{id};
    std::vector<std::string_view> work{id};
    while (!work.empty())
    {
        const auto current = work.back();
        work.pop_back();
        const auto found = dependants.find(current);
        if (found == dependants.end()) continue;
        for (auto dependant : found->second)
        {
            if (affected.insert(dependant).second) work.push_back(dependant);
        }
    }
    return affected;
}

void CheckReferences(
    const fs::path& root,
    const fs::path& from,
    const fs::path& to,
    const std::set<std::string_view>& affected)
{
    for (const auto& document : Files(root, FileSet::Documents))
    {
        const auto path = root / document;
        const auto scope = path.parent_path();
        const auto data = ReadJson(path);
        if (path.filename() == "required-assets.json")
        {
            if (!data.is_array()) throw std::invalid_argument("Invalid required assets: " + path.string());
            for (const auto& required : data)
            {
                if (Checked(scope, required.get<std::string>()) == from)
                {
                    throw std::invalid_argument("Asset required by game code: " + path.string());
                }
            }
            continue;
        }

        const auto local = [&](const fs::path& file)
        {
            const auto relative = file.lexically_relative(scope);
            return !relative.empty() && *relative.begin() != "..";
        };
        const bool leaves_scope = local(from) && !local(to);
        const auto matches = [&](const Json& visual)
        {
            const auto asset = visual.find("asset");
            if (asset != visual.end() && asset->is_string() &&
                (scope / asset->get_ref<const std::string&>()).lexically_normal() == from)
            {
                return true;
            }
            const auto asset_id = visual.find("asset_id");
            return leaves_scope && asset_id != visual.end() && asset_id->is_string() &&
                   affected.contains(asset_id->get_ref<const std::string&>());
        };
        const auto uses = [&](this auto& self, const Json& node) -> bool
        {
            if (!node.is_structured()) return false;
            if (node.contains("visual"))
            {
                const auto& visual = node.at("visual");
                if (matches(visual) || (visual.contains("base") && matches(visual.at("base"))) ||
                    (visual.contains("value") && matches(visual.at("value"))))
                {
                    return true;
                }
            }
            for (const auto& child : node)
            {
                if (self(child)) return true;
            }
            return false;
        };
        if (uses(data)) throw std::invalid_argument("Asset still referenced by " + path.string());
    }
}

void CheckRevision(const fs::path& root, std::string_view expected)
{
    if (!expected.empty() && ReadRevision(root) != expected) throw AssetConflict("Stale asset revision");
}

}  // namespace

Catalogue::Catalogue(const fs::path& content_root, fs::path cache_root)
{
    fs::path current;
    for (const auto& part : fs::absolute(content_root))
    {
        current /= part;
        if (fs::is_symlink(fs::symlink_status(current)))
        {
            throw std::invalid_argument("Asset root symlink: " + current.string());
        }
    }
    root_ = fs::canonical(content_root);
    CatalogueLock lock(root_);
    auto project = root_.parent_path().filename() == "content" ? root_.parent_path().parent_path() : root_;
    cache_ = cache_root.empty() ? project / ".keke" / "imported" : std::move(cache_root);
}

std::string Catalogue::Revision() const
{
    CatalogueLock lock(root_);
    return ReadRevision(root_);
}

std::vector<Asset> Catalogue::List() const
{
    CatalogueLock lock(root_);
    return ReadAssets(root_);
}

std::vector<Asset> Catalogue::List(const DirectoryLock& writer, std::string_view expected_revision) const
{
    RecoverIfNeeded(root_, writer);
    CheckRevision(root_, expected_revision);
    return ReadAssets(root_);
}

std::vector<std::string> Catalogue::Dependencies(std::string_view id, bool reverse) const
{
    auto assets = List();
    auto found = std::ranges::find(assets, id, &Asset::id);
    if (found == assets.end()) throw std::invalid_argument("Unknown asset ID");
    if (!reverse) return found->dependencies;
    std::vector<std::string> dependants;
    for (const auto& asset : assets)
    {
        if (std::ranges::find(asset.dependencies, id) != asset.dependencies.end()) dependants.push_back(asset.id);
    }
    return dependants;
}

std::vector<std::string> Catalogue::Validate() const
{
    std::vector<std::string> issues;
    try
    {
        CatalogueLock lock(root_);
        auto assets = ReadAssets(root_);
        for (const auto& document : Files(root_, FileSet::Documents))
        {
            if (document.filename() != "required-assets.json") continue;
            const auto path = root_ / document;
            const auto required = ReadJson(path).get<std::vector<std::string>>();
            for (const auto& entry : required)
            {
                if (!fs::is_regular_file(Checked(path.parent_path(), entry)))
                {
                    issues.push_back("Missing game asset: " + (document.parent_path() / entry).generic_string());
                }
            }
        }
        for (const auto& path : Files(root_))
        {
            if (!Kind(path).empty() && !fs::exists(Sidecar(root_ / path)))
            {
                issues.push_back("Unimported: " + path.string());
            }
        }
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
    {
        throw std::invalid_argument("Invalid artifact generation");
    }
    return cache_ / asset.id / asset.generation;
}

Asset Catalogue::Import(const fs::path& relative_path, std::string_view expected_revision)
{
    CatalogueLock lock(root_, DirectoryLock::Access::Write);
    const auto path = Checked(root_, relative_path);
    const auto sidecar = Sidecar(path);
    auto revision = ReadRevision(root_);
    if (!expected_revision.empty() && expected_revision != revision) throw AssetConflict("Stale asset revision");
    auto assets = ReadAssets(root_);
    const auto data = Read(path);
    Json meta;
    const bool had_sidecar = Present(sidecar);
    if (had_sidecar)
    {
        meta = ReadJson(sidecar);
    }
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
    {
        if (auto related = std::ranges::find(assets, dep, &Asset::id); related == assets.end() || related->stale)
        {
            throw std::invalid_argument("Reimport dependency first: " + dep);
        }
    }
    asset.generation = Generation(data, meta, assets);
    const auto artifact = Artifact(asset);
    for (auto curr = artifact; !curr.empty() && curr != curr.root_path(); curr = curr.parent_path())
    {
        if (fs::is_symlink(fs::symlink_status(curr))) throw std::invalid_argument("Cache symlink: " + curr.string());
    }
    const auto payload = Cook(path, data);
    if (!fs::exists(artifact) || Read(artifact) != payload) Publish(artifact, {payload}, Present(artifact));
    CheckRevision(root_, revision);
    if (meta.value("generation", std::string{}) != asset.generation)
    {
        meta["generation"] = asset.generation;
        Publish(sidecar, {meta.dump(2) + "\n"}, had_sidecar);
    }
    return asset;
}

Asset Catalogue::Move(std::string_view id, const fs::path& destination, std::string_view expected_revision)
{
    CatalogueLock lock(root_, DirectoryLock::Access::Write);
    auto assets = ReadAssets(root_);
    auto found = std::ranges::find(assets, id, &Asset::id);
    if (found == assets.end()) throw std::invalid_argument("Unknown asset ID");
    const auto from = Checked(root_, found->path);
    const auto to = Checked(root_, destination);
    if (from.extension() != to.extension() || Present(to) || Present(Sidecar(to)))
    {
        throw std::invalid_argument("Conflicting asset destination: " + destination.string());
    }
    CheckReferences(root_, from, to, AffectedAssets(assets, id));
    const auto source = Read(from);
    const auto metadata = Read(Sidecar(from));
    if (Describe(found->path, ParseDocument(Sidecar(from), metadata)).id != id)
    {
        throw AssetConflict("Asset identity changed");
    }
    CheckRevision(root_, expected_revision);
    MovePair(root_, *found, destination, source, metadata);
    found->path = destination;
    return *found;
}
}  // namespace keke
