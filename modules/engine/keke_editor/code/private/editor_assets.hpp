#pragma once

#include <algorithm>
#include <keke_scene_assets/resolver.hpp>
#include <utility>

namespace keke
{
class EditorAssets
{
    using Path = std::filesystem::path;

public:
    enum class Trigger
    {
        Refresh,
        Launch
    };

    [[nodiscard]] bool Refresh(const Scene& scene, const Path& directory, Trigger trigger)
    {
        const bool switched = directory != directory_;
        if (switched)
        {
            *this = {};
            directory_ = directory;
        }
        bool changed = trigger == Trigger::Refresh || !issue_.empty();
        try
        {
            auto entries = ScopedAssets(directory);
            changed =
                changed ||
                !std::ranges::equal(
                    entries,
                    catalogue_.Entries(),
                    [](const Asset& a, const Asset& b)
                    { return a.id == b.id && a.path == b.path && a.generation == b.generation && a.stale == b.stale; });
            VisualAssetIndex next(std::move(entries));
            if (issue_.empty()) preview_ = std::move(catalogue_);
            catalogue_ = std::move(next);
            scan_error_.clear();
        }
        catch (const std::exception& error)
        {
            scan_error_ = error.what();
        }
        Rebuild(scene, trigger);
        return switched || (changed && issue_.empty());
    }

    void Rebuild(const Scene& scene, Trigger trigger = Trigger::Refresh)
    {
        try
        {
            paths_ = trigger == Trigger::Launch ? catalogue_.CheckFiles(scene, directory_) : catalogue_.Resolve(scene);
            issue_ = scan_error_;
            preview_ = {};
        }
        catch (const std::exception& error)
        {
            issue_ = error.what();
            // Keep the last good paths for cached GPU resources while the browser offers repairs.
            try
            {
                paths_ = preview_.Resolve(scene);
            }
            catch (const std::exception&)
            {
                paths_.clear();
            }
        }
    }

    [[nodiscard]] std::span<const Path> Paths() const { return paths_; }
    [[nodiscard]] const std::string& Issue() const { return issue_; }

    [[nodiscard]] std::string Label(const Visual& visual) const
    {
        if (!visual.asset_id)
            return visual.asset.empty() ? (visual.kind == VisualKind::Sprite ? "Rectangle" : "Box")
                                        : visual.asset.string();
        if (const auto* entry = catalogue_.Find(*visual.asset_id)) return entry->path.string();
        return "Missing asset " + visual.asset_id->value;
    }

    [[nodiscard]] const Asset* Find(const Path& absolute) const
    {
        return catalogue_.Find(absolute.lexically_relative(directory_));
    }

    [[nodiscard]] Visual Assign(const Path& absolute, Visual visual) const
    {
        if (!scan_error_.empty()) throw std::invalid_argument(scan_error_);
        if (const auto* entry = Find(absolute))
        {
            if (entry->stale) throw std::invalid_argument("Reimport required for " + entry->path.string());
            visual.kind = entry->kind == "mesh" ? VisualKind::Mesh : VisualKind::Sprite;
            visual.asset.clear();
            visual.asset_id = AssetId{entry->id};
        }
        else
        {
            visual.kind = absolute.extension() == ".obj" ? VisualKind::Mesh : VisualKind::Sprite;
            visual.asset_id.reset();
            visual.asset = absolute.lexically_relative(directory_);
        }
        ValidateVisual(visual);
        return visual;
    }

private:
    Path directory_;
    VisualAssetIndex catalogue_, preview_;
    std::vector<Path> paths_;
    std::string issue_, scan_error_;
};
}  // namespace keke
