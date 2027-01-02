#include <chrono>
#include <deque>
#include <format>
#include <fstream>
#include <keke_assets/catalogue.hpp>
#include <keke_editor/editor.hpp>
#include <keke_klvk/projection.hpp>
#include <keke_scene/scene.hpp>
#include <keke_scene/schema.hpp>
#include <keke_scene/visuals.hpp>
#include <kiki/dock_space.hpp>
#include <kiki/ui.hpp>
#include <optional>
#include <random>
#include <ranges>
#include <unordered_map>
#include <unordered_set>

#include "editor_assets.hpp"
#include "prefab_review.hpp"
#include "viewport.hpp"

namespace keke
{
#ifdef KEKE_HOT_RELOAD
namespace
{
constexpr auto policy = "Gameplay reload";
}
#endif
namespace fs = std::filesystem;
namespace
{
using Ui = kiki::Context;
using KeyCode = kiki::Key;
using Clock = std::chrono::steady_clock;
constexpr auto discard = "Discard unsaved changes?";
constexpr auto close = "Close scene?";
constexpr auto move_asset = "Move asset";
constexpr auto remove = "Delete subtree?";

struct Snapshot
{
    Scene scene;
    std::string selection;
    std::optional<PrefabDecisions> review{};
};

struct Row
{
    size_t index;
    size_t depth;
};

struct Gesture
{
    unsigned origin;
    uint64_t window;
    bool detached;
    std::string id;
    V2 start;
    kiki::Rect canvas;
    V3 local;
    V3 world;
    Basis parent_inverse;
    bool sprite;
};

bool Button(Ui& ui, std::string_view title, bool enabled = true)
{
    ui.BeginDisabled(!enabled);
    bool pressed = ui.Button(title);
    ui.EndDisabled();
    return pressed;
}
}  // namespace

struct Editor::State
{
    Viewports views;
    kiki::Context gizmos;
    Scene& scene;
    SceneContext context;
    std::mt19937_64 random_{std::random_device{}()};
    fs::path file;
    fs::path root = ContentRoot(file.parent_path());
    fs::path next_file;
    std::string saved;
    std::string selection;
    std::deque<Snapshot> undo, redo;
    std::optional<Snapshot> pending;
    std::optional<PrefabDecisions> review;
    std::vector<Row> rows;
    std::vector<ResolvedObject> resolved;
    std::vector<size_t> visible;
    bool layout_dirty = true;
    fs::path dragging_asset;
    std::unordered_map<std::string, size_t> indices;
    std::unordered_set<std::string> collapsed;
    std::optional<Gesture> move;
    std::string dragged;
    std::string message;
    std::vector<fs::path> files;
    std::string filter;
    fs::path asset;
    EditorAssets assets;
    std::string destination, move_revision;
    AssetId moving_asset;
    std::vector<std::string> log;
    std::map<std::string, Panel, std::less<>> extensions;
    kiki::DockSpace& workspace = views.dock;
    fs::path layout_file;
    bool dirty = false;
    std::uint64_t version = 1;
    std::uint64_t asset_version = 0;
    bool restore = true;
    bool editing_text{};
    bool keep_world = true;
    bool snap = false;
    bool redraw = false;
    bool failed = false;
    Clock::time_point last_frame = Clock::now();
    float duration = 0;

    Snapshot Read(const fs::path& path)
    {
        auto loaded = ReviewPrefabs(path, {}, {}, context);
        Snapshot value{
            .scene = std::move(loaded.scene).value_or(Scene{.name = "Prefab review", .objects = {}}),
            .selection = path == file ? selection : ""};
        if (!loaded.conflicts.empty()) value.review.emplace(std::move(loaded.conflicts));
        saved = std::move(loaded.revision);
        return value;
    }

    State(Scene& source, fs::path path, SceneContext bindings)
        : scene(source),
          context(std::move(bindings)),
          file(std::move(path))
    {
        // ContentRoot has checked the original path for symlinks. Use the same spelling for relative lookups.
        file = fs::canonical(file.parent_path()) / file.filename();
        auto loaded = Read(file);
        scene = std::move(loaded.scene);
        review = std::move(loaded.review);
        workspace.Register("Hierarchy", kiki::Dock::Left);
        workspace.Register("Inspector", kiki::Dock::Right);
        workspace.Register("Content", kiki::Dock::Bottom);
        workspace.Register("Console", kiki::Dock::Bottom);
        workspace.Register("Profiler", kiki::Dock::Bottom);
        RegisterCommands();
        Notify("Opened " + file.filename().string());
        Scan();
        Rebuild();
    }

    void Notify(std::string text, bool error = false)
    {
        message = std::move(text);
        failed = error;
        if (log.size() >= 100) log.erase(log.begin());
        log.push_back(message);
    }

    void RefreshAssets(EditorAssets::Trigger trigger = EditorAssets::Trigger::Refresh)
    {
        if (assets.Refresh(scene, file.parent_path(), trigger))
        {
            ++asset_version;
            ++version;
        }
        if (!assets.Issue().empty()) Notify(assets.Issue(), true);
    }

    void Scan()
    {
        RefreshAssets();
        files.clear();
        std::error_code ec;

        for (fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec), end;
             !ec && it != end;
             it.increment(ec))
        {
            if (it->path().filename().string().starts_with('.'))
            {
                it.disable_recursion_pending();
                continue;
            }
            if (it->path().filename() != "rendering.json" && it->path().filename() != "editor.style.json" &&
                !it->is_symlink(ec) && it->is_regular_file(ec) && !it->path().string().ends_with(".meta.json"))
            {
                files.push_back(it->path().lexically_relative(root));
            }
        }
        std::ranges::sort(files);
        if (ec) Notify(ec.message(), true);
    }

    void Rebuild()
    {
        ++version;
        layout_dirty = true;
        indices.clear();
        rows.clear();
        std::unordered_map<std::string, std::vector<size_t>> children;
        for (size_t i = 0; i < scene.objects.size(); ++i)
        {
            auto& object = scene.objects[i];
            indices.emplace(object.id, i);
            children[object.parent].push_back(i);
        }
        resolved = ResolveHierarchy(scene);
        const bool stale = !assets.Issue().empty();
        assets.Rebuild(scene);
        if (stale && assets.Issue().empty()) ++asset_version;
        auto visit = [&](auto& self, const std::string& parent, size_t depth) -> void
        {
            auto found = children.find(parent);
            if (found == children.end()) return;
            for (auto index : found->second)
            {
                rows.push_back({.index = index, .depth = depth});
                self(self, scene.objects[index].id, depth + 1);
            }
        };
        visit(visit, "", 0);
        if (!indices.contains(selection)) selection = rows.empty() ? "" : scene.objects[rows.front().index].id;
    }

    void Begin()
    {
        if (!pending) pending.emplace(Snapshot{.scene = scene, .selection = selection});
    }

    void Restore(Snapshot value)
    {
        scene = std::move(value.scene);
        selection = std::move(value.selection);
        review = std::move(value.review);
        dirty = review ? review->Answered() != 0 : Revision(scene) != saved;
        Rebuild();
    }

    void Cancel()
    {
        if (pending) Restore(std::move(*pending));
        pending.reset();
        move.reset();
    }

    void Commit()
    {
        if (!pending) return;
        Validate(scene);
        auto current = Revision(scene);
        if (current != Revision(pending->scene))
        {
            if (undo.size() >= 128) undo.pop_front();
            undo.push_back(std::move(*pending));
            redo.clear();
            dirty = current != saved;
            Notify("Edited " + scene.name);
        }
        pending.reset();
        Rebuild();
    }

    void Travel(std::deque<Snapshot>& from, std::deque<Snapshot>& into)
    {
        if (from.empty()) return;
        into.push_back({.scene = std::move(scene), .selection = std::move(selection), .review = std::move(review)});
        Restore(std::move(from.back()));
        from.pop_back();
    }

    template <class F>
    bool Try(F action)
    {
        try
        {
            action();
            return true;
        }
        catch (const std::exception& e)
        {
            Cancel();
            Notify(e.what(), true);
            return false;
        }
    }

    bool Save()
    {
        return Try(
            [&]
            {
                if (review) throw std::invalid_argument("Resolve prefab conflicts before saving.");
                Commit();
                saved = SaveProjectScene(file, scene, saved);
                // The original conflicted bytes no longer exist for a fresh review.
                if (!undo.empty() && undo.front().review) undo.pop_front();
                dirty = false;
                Notify("Saved " + file.filename().string());
            });
    }

    void Reload()
    {
        Try(
            [&]
            {
                auto loaded = Read(next_file);
                if (next_file != file)
                {
                    for (auto& view : views.items) view.camera = {};
                    collapsed.clear();
                    selection.clear();
                }
                file = next_file;
                Restore(std::move(loaded));
                undo.clear();
                redo.clear();
                Notify("Opened " + file.filename().string());
                RefreshAssets();
            });
    }

    std::string NewId()
    {
        std::string id;
        do
        {
            id = std::format("object_{:016x}{:016x}", random_(), random_());
        } while (indices.contains(id));
        indices.emplace(id, scene.objects.size());
        return id;
    }

    void Add(bool child)
    {
        Begin();
        Object object;
        object.name = "New object";
        object.id = NewId();
        if (child) object.parent = selection;
        collapsed.erase(object.parent);
        selection = object.id;
        scene.objects.push_back(std::move(object));
        Commit();
    }

    void Duplicate()
    {
        Begin();
        std::unordered_map<std::string, std::string> ids;
        for (auto row : rows)
        {
            auto object = scene.objects[row.index];
            if (object.id == selection)
            {
                object.name += " copy";
            }
            else if (auto found = ids.find(object.parent); found != ids.end())
            {
                object.parent = found->second;
            }
            else
            {
                continue;
            }
            auto id = NewId();
            ids.emplace(object.id, id);
            object.id = id;
            scene.objects.push_back(std::move(object));
        }
        selection = ids.at(selection);
        Commit();
    }

    void Delete()
    {
        Begin();
        auto parent = scene.objects.at(indices.at(selection)).parent;
        DeleteSubtree(scene, selection);
        selection = std::move(parent);
        Commit();
    }

    void Hierarchy(Ui& ui, bool playing)
    {
        ui.BeginDisabled(playing);
        if (ui.Button("+ Root")) Try([&] { Add(false); });
        ui.SameLine();
        if (Button(ui, "+ Child", !selection.empty())) Try([&] { Add(true); });
        ui.EndDisabled();
        std::optional<std::string> target;
        if (ui.Selectable(scene.name + "###root", false)) selection.clear();
        if (ui.Hovered()) target = "";
        if (layout_dirty)
        {
            visible.clear();
            for (size_t i = 0; i < rows.size();)
            {
                visible.push_back(i);
                auto& row = rows[i++];
                if (collapsed.contains(scene.objects[row.index].id))
                {
                    while (i < rows.size() && rows[i].depth > row.depth) ++i;
                }
            }
            layout_dirty = false;
        }
        float height = ui.LineHeight();
        auto first =
            std::min(visible.size(), static_cast<size_t>(std::max(0.f, ui.ScrollPosition().y() / height - 2.f)));
        auto last = std::min(visible.size(), first + static_cast<size_t>(ui.Available().y() / height) + 2);
        ui.Space(static_cast<float>(first) * height);
        for (size_t index = first; index < last; ++index)
        {
            size_t i = visible[index];
            auto& row = rows[i];
            auto& object = scene.objects[row.index];
            ui.PushId(object.id);
            auto rect = ui.Reserve(ui.LineHeight() - ui.Pixels(kiki::style::RowGap));
            auto offset =
                std::min(rect.size.x() * .5f, static_cast<float>(row.depth) * ui.Pixels(kiki::style::TreeIndent));
            rect.position.x() += offset;
            rect.size.x() -= offset;
            bool parent = i + 1 < rows.size() && rows[i + 1].depth > row.depth;
            kiki::Rect indicator{.position = rect.position, .size = {ui.LineHeight(), rect.size.y()}};
            if (parent)
            {
                if (ui.Interact(ui.Id("expand"), indicator))
                {
                    if (!collapsed.erase(object.id)) collapsed.insert(object.id);
                    layout_dirty = true;
                }
                ui.Label(indicator, collapsed.contains(object.id) ? "+" : "-", ui.Get(kiki::style::Heading));
            }
            rect.position.x() += indicator.size.x();
            rect.size.x() = std::max(0.f, rect.size.x() - indicator.size.x());
            auto id = ui.Id("select");
            bool click = ui.Interact(id, rect);
            if (ui.Pressed(id) && !playing) dragged = object.id;
            if (click) selection = object.id;
            if (ui.Hovered())
            {
                target = object.id;
                ui.Fill(rect, ui.Get(kiki::style::Hover));
            }
            if (object.id == selection) ui.Fill(rect, ui.Get(kiki::style::Accent));
            ui.Label(rect, object.name, ui.Get(resolved[row.index].active ? kiki::style::Text : kiki::style::Quote));
            if (!resolved[row.index].active) ui.Border(rect, ui.Get(kiki::style::Field));
            ui.PopId();
        }
        ui.Space(static_cast<float>(visible.size() - last) * height);
        if (playing || ui.KeyPressed(KeyCode::Escape)) dragged.clear();
        if (!dragged.empty() && target && *target != dragged)
        {
            if (ui.MouseDown(kiki::ButtonId::Left))
            {
                ui.Overlay(keep_world ? "Reparent  /  keep world" : "Reparent  /  keep local");
            }
            else
            {
                Try(
                    [&]
                    {
                        Begin();
                        Reparent(scene, dragged, *target, keep_world);
                        collapsed.erase(*target);
                        selection = dragged;
                        Commit();
                    });
            }
        }
        if (!ui.MouseDown(kiki::ButtonId::Left)) dragged.clear();
        ui.Checkbox("Keep world pose", keep_world).Apply(keep_world);
    }

    template <class T>
    void Edit(T& field, const kiki::EditResult<T>& result)
    {
        if (result.changed && !result.cancelled)
        {
            Begin();
            field = result.value;
            redraw = true;
        }
        if (result.cancelled && pending) field = result.value;
        if (result.committed || result.cancelled) redraw = true;
    }

    void Appearance(Ui& ui, Object& object)
    {
        if (!object.visual)
        {
            if (ui.Button("+ Sprite"))
            {
                Begin();
                object.visual.emplace();
            }
            ui.SameLine();
            if (ui.Button("+ Mesh"))
            {
                Begin();
                object.visual.emplace().kind = VisualKind::Mesh;
            }
            return;
        }
        auto& visual = *object.visual;
        bool sprite = visual.kind == VisualKind::Sprite;
        if (!ui.Header(sprite ? "Sprite" : "Mesh", true)) return;
        ui.Text(assets.Label(visual));
        Edit(visual.scale.x(), ui.Drag("Scale X", visual.scale.x(), .01f, .001f));
        Edit(visual.scale.y(), ui.Drag("Scale Y", visual.scale.y(), .01f, .001f));
        if (!sprite) Edit(visual.scale.z(), ui.Drag("Scale Z", visual.scale.z(), .01f, .001f));
        Edit(visual.rotation, ui.Drag("Rotation (rad)", visual.rotation, .015f));
        if (ui.Header("Tint"))
        {
            Edit(visual.tint.x(), ui.Slider("Red", visual.tint.x(), 0.f, 1.f));
            Edit(visual.tint.y(), ui.Slider("Green", visual.tint.y(), 0.f, 1.f));
            Edit(visual.tint.z(), ui.Slider("Blue", visual.tint.z(), 0.f, 1.f));
            Edit(visual.tint.w(), ui.Slider("Opacity", visual.tint.w(), 0.f, 1.f));
        }
        if (ui.Button("Remove visual"))
        {
            Begin();
            object.visual.reset();
        }
    }

    void AssignVisual()
    {
        auto& object = scene.objects.at(indices.at(selection));
        auto visual = assets.Assign(root / asset, object.visual.value_or(Visual{}));
        Begin();
        object.visual = std::move(visual);
        Commit();
    }

    std::string query;
    nlohmann::json schema = ObjectSchema(context).at("components");
    nlohmann::json fields;
    std::uint64_t component_version = 0;
    std::string component_owner;

    void Components(Ui& ui, Object& object)
    {
        if (component_version != version || component_owner != object.id)
        {
            fields = ComponentFields(object);
            component_owner = object.id;
            component_version = version;
        }
        for (auto& [type, values] : fields.items())
        {
            ui.PushId(type);
            if (ui.Header(type, true))
            {
                const auto& definitions = schema.at(type).at("fields");
                for (auto& [key, value] : values.items())
                {
                    const auto& metadata = definitions.at(key);
                    auto label = metadata.at("label").get<std::string>();
                    if (metadata.contains("unit")) label += " (" + metadata.at("unit").get<std::string>() + ")";
                    ui.PushId(key);
                    ui.BeginDisabled(!metadata.at("editable").get<bool>());
                    auto change = [&](const auto& edit)
                    {
                        if (edit.committed && edit.changed)
                        {
                            Try(
                                [&]
                                {
                                    Begin();
                                    SetObjectField(
                                        scene.objects.at(indices.at(selection)),
                                        std::format("components.{}.{}", type, key),
                                        edit.value,
                                        context);
                                    Commit();
                                });
                        }
                    };
                    if (value.is_boolean())
                    {
                        change(ui.Checkbox(label, value.get<bool>()));
                    }
                    else if (value.is_number_unsigned())
                    {
                        change(ui.Drag(label, value.get<std::uint64_t>()));
                    }
                    else if (value.is_number_integer())
                    {
                        change(ui.Drag(label, value.get<std::int64_t>()));
                    }
                    else if (value.is_number_float())
                    {
                        change(ui.Drag(label, value.get<double>(), .025));
                    }
                    else if (value.is_string())
                    {
                        change(ui.InputText(label, value.get_ref<const std::string&>()));
                    }
                    else
                    {
                        ui.Text(label + "   " + value.dump());
                    }
                    ui.EndDisabled();
                    ui.PopId();
                }
                if (ui.Button("Remove component"))
                {
                    Try(
                        [&]
                        {
                            Begin();
                            DetachComponent(scene.objects.at(indices.at(selection)), type);
                            Commit();
                        });
                }
            }
            ui.PopId();
        }
        if (!schema.empty() && ui.Header("Add component"))
        {
            ui.InputText("Search", query).Apply(query);
            for (const auto& type : schema.items())
            {
                if (!type.key().contains(query)) continue;
                if (Button(ui, type.key(), !fields.contains(type.key())))
                {
                    Try(
                        [&]
                        {
                            Begin();
                            AttachComponent(scene.objects.at(indices.at(selection)), type.key(), context);
                            Commit();
                            ui.Collapse(ui.Id("Add component"));
                        });
                }
            }
        }
    }

    V3 rotation_angles{};
    std::uint64_t override_version = 0;
    std::string override_owner;
    std::vector<std::string> override_fields, removed_objects;

    void Inspector(Ui& ui, bool playing)
    {
        if (selection.empty())
        {
            ui.Text("Select a scene object");
            return;
        }
        auto& object = scene.objects.at(indices.at(selection));
        ui.PushId(object.id);
        ui.Text(object.name, ui.Get(kiki::style::Heading));
        ui.Text(object.id, ui.Get(kiki::style::Quote));
        if (playing) ui.Text("Draft  /  read only");
        ui.BeginDisabled(playing);
        auto name = ui.InputText("Name", object.name);
        if (name.committed && name.changed)
        {
            Begin();
            object.name = name.value;
            redraw = true;
        }
        Edit(object.enabled, ui.Checkbox("Enabled", object.enabled));
        if (!object.parent.empty())
        {
            auto& parent = scene.objects.at(indices.at(object.parent));
            ui.Text("Parent   " + parent.name);
            auto* ancestor = &parent;
            while (ancestor->enabled && !ancestor->parent.empty())
            {
                ancestor = &scene.objects.at(indices.at(ancestor->parent));
            }
            if (!ancestor->enabled) ui.Text("Inactive via " + ancestor->name, ui.Get(kiki::style::Emphasis));
        }
        if (ui.Header("Transform", true))
        {
            Edit(object.position.x(), ui.Drag("Local X", object.position.x(), .025f));
            Edit(object.position.y(), ui.Drag("Local Y", object.position.y(), .025f));
            Edit(object.position.z(), ui.Drag("Local Z", object.position.z(), .025f));
            if (ui.Header("Local rotation and scale", false))
            {
                if (!pending) rotation_angles = object.rotation.Euler();
                for (std::size_t axis = 0; axis < 3; ++axis)
                {
                    const auto change = ui.Drag(
                        std::array{"Rotate X (rad)", "Rotate Y (rad)", "Rotate Z (rad)"}[axis],
                        rotation_angles[axis],
                        .01f);
                    Edit(rotation_angles[axis], change);
                    if (change.cancelled && pending)
                    {
                        object.rotation = pending->scene.objects.at(indices.at(selection)).rotation;
                    }
                    else if (change.changed)
                    {
                        object.rotation = Quaternion::FromEuler(rotation_angles);
                    }
                    Edit(
                        object.scale[axis],
                        ui.Drag(
                            std::array{"Local scale X", "Local scale Y", "Local scale Z"}[axis],
                            object.scale[axis],
                            .01f));
                }
            }
            auto pos = resolved[indices.at(selection)].frame.position;
            ui.Text(
                std::format("World   {:.2f}   {:.2f}   {:.2f}", pos.x(), pos.y(), pos.z()),
                ui.Get(kiki::style::Quote));
            ui.Checkbox("Snap to 0.25", snap).Apply(snap);
        }
        if (ui.Header("Behaviour", true))
        {
            Edit(object.speed, ui.Drag("Speed", object.speed, .025f));
            ui.PushId("parameters");
            for (auto& [key, value] : object.properties) Edit(value, ui.Drag(key, value, .025f));
            ui.PopId();
        }
        Appearance(ui, object);
        Components(ui, object);
        if (IsPrefabObject(scene, selection))
        {
            ui.Text("Prefab instance", ui.Get(kiki::style::Heading));
            auto operation = [&](auto callback)
            {
                Try(
                    [&]
                    {
                        Begin();
                        callback(scene, selection);
                        Commit();
                    });
            };
            if (!pending && (override_version != version || override_owner != selection))
            {
                override_fields = OverrideFields(scene, selection);
                removed_objects = RemovedPrefabObjects(scene, selection);
                override_owner = selection;
                override_version = version;
            }
            if (!pending)
            {
                for (const auto& removed : removed_objects)
                {
                    ui.PushId(removed);
                    ui.Text(removed);
                    if (ui.Button("Restore"))
                    {
                        operation([&](Scene& target, const auto&) { RestorePrefabObject(target, removed); });
                    }
                    ui.PopId();
                }
            }
            if (ui.Header("Local overrides", false) && !pending)
            {
                for (const auto& field : override_fields)
                {
                    ui.PushId(field);
                    ui.Text(field);
                    if (ui.Button("Revert"))
                    {
                        operation([&](Scene& target, const auto& id) { RevertOverride(target, id, field); });
                    }
                    ui.SameLine();
                    if (Button(ui, "Apply", field != "parent"))
                    {
                        operation([&](Scene& target, const auto& id) { ApplyOverride(target, id, field); });
                    }
                    ui.PopId();
                }
            }
            if (ui.Button("Revert all")) operation(RevertOverrides);
            ui.SameLine();
            if (Button(ui, "Apply all", !pending && !std::ranges::contains(override_fields, "parent")))
            {
                operation(ApplyOverrides);
            }
            ui.SameLine();
            if (ui.Button("Unpack")) operation(Unpack);
        }
        ui.Separator();
        bool duplicate = ui.Button("Duplicate");
        ui.SameLine();
        if (ui.Button("Delete")) ui.OpenModal(remove);
        ui.EndDisabled();
        ui.PopId();
        if (duplicate) Try([&] { Duplicate(); });
    }

    void RequestOpen(Ui& ui, const fs::path& path)
    {
        next_file = path;
        if (dirty || pending)
        {
            ui.OpenModal(discard);
        }
        else
        {
            Reload();
        }
    }

    static bool Importable(const fs::path& path)
    {
        auto ext = path.extension();
        return ext == ".obj" || ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".ppm";
    }

    void MoveAsset()
    {
        if (const auto* entry = assets.Find(root / asset); !entry || entry->id != moving_asset.value)
        {
            throw std::invalid_argument("Asset selection changed. Refresh Content.");
        }
        const auto source = (root / asset).lexically_relative(file.parent_path());
        for (const auto& part : fs::path(destination))
        {
            if (part.native().starts_with('.'))
            {
                throw std::invalid_argument("Use a visible file and directory in Content.");
            }
        }
        const auto target = (root / destination).lexically_relative(file.parent_path());
        if (target.empty() || *target.begin() == "..")
        {
            throw std::invalid_argument("Move within the current scene directory.");
        }
        auto uses_path = [&](const Scene& draft)
        {
            return std::ranges::any_of(
                draft.objects,
                [&](const Object& object) { return object.visual && object.visual->asset == source; });
        };
        if (uses_path(scene) || std::ranges::any_of(undo, uses_path, &Snapshot::scene) ||
            std::ranges::any_of(redo, uses_path, &Snapshot::scene))
        {
            throw std::invalid_argument(
                "A draft or undo step still uses the file path. Assign the imported asset, save and reload.");
        }
        auto moved = Catalogue(root).Move(moving_asset.value, destination, move_revision);
        asset = moved.path;
        Notify("Moved " + asset.string());
        Scan();
    }

    void Content(Ui& ui, bool playing)
    {
        if (Button(ui, "Refresh", !playing)) Scan();
        ui.SameLine();
        ui.SetNextWidth(std::min(ui.Available().x(), 230.f * ui.Scale()));
        ui.InputText("Search", filter).Apply(filter);
        ui.SameLine();
        if (ui.Button("Validate assets"))
        {
            Try(
                [&]
                {
                    auto issues = Catalogue(root).Validate();
                    if (issues.empty()) Notify("Assets validated");
                    for (auto& issue : issues) Notify(issue, true);
                });
        }
        ui.SameLine();
        if (asset.extension() == ".json")
        {
            if (Button(ui, "Open scene", !playing)) RequestOpen(ui, root / asset);
        }
        else if (Importable(asset))
        {
            if (Button(ui, "Assign to selected", !playing && !review && !selection.empty()))
            {
                Try([&] { AssignVisual(); });
            }
            ui.SameLine();
            if (Button(ui, "Import", !playing))
            {
                Try(
                    [&]
                    {
                        auto result = Catalogue(root).Import(asset);
                        Notify("Imported " + result.kind + "  /  " + result.path.string());
                    });
                RefreshAssets();
            }
            ui.SameLine();
            if (const auto* entry = assets.Find(root / asset))
            {
                if (Button(ui, "Move", !playing && !review && !pending && !entry->stale && assets.Issue().empty()))
                {
                    Try(
                        [&]
                        {
                            Catalogue catalogue(root);
                            move_revision = catalogue.Revision();
                            const auto entries = catalogue.List();
                            auto current = std::ranges::find(entries, asset, &Asset::path);
                            if (current == entries.end() || current->id != entry->id || current->stale)
                            {
                                throw AssetConflict("Asset selection changed. Refresh Content.");
                            }
                            destination = asset.generic_string();
                            moving_asset = AssetId{current->id};
                            ui.OpenModal(move_asset);
                        });
                }
                ui.SameLine();
            }
            if (ui.Button("Dependencies"))
            {
                Try(
                    [&]
                    {
                        Catalogue catalogue(root);
                        const auto* it = assets.Find(root / asset);
                        if (!it) throw std::invalid_argument("Import this asset to inspect dependencies.");
                        for (auto& id : it->dependencies) Notify("Uses " + id);
                        auto dependants = catalogue.Dependencies(it->id, true);
                        for (auto& id : dependants) Notify("Used by " + id);
                        Notify(
                            std::format(
                                "{} dependencies and {} dependants in Console",
                                it->dependencies.size(),
                                dependants.size()));
                    });
            }
        }
        ui.SameLine();
        ui.Text(asset.empty() ? root.filename().string() : asset.string(), ui.Get(kiki::style::Quote));
        for (auto& path : files)
        {
            auto title = path.string();
            if (!title.contains(filter)) continue;
            if (ui.Selectable(title, path == asset)) asset = path;
            if (!playing && ui.Pressed(ui.Id(title)) && Importable(path)) dragging_asset = path;
            if (!playing && ui.Hovered() && ui.MouseDoubleClicked(kiki::ButtonId::Left) && path.extension() == ".json")
            {
                RequestOpen(ui, root / path);
            }
        }
    }

    void DrawPanel(
        const CommandContext& command_context,
        Ui& ui,
        std::string_view name,
        bool playing,
        const Status& status,
        const Frame* frame,
        std::uint64_t skipped_ticks)
    {
        if (auto* viewport = views.Find(name))
        {
            viewport->Layout(ui, command_context);
        }
        else if (name == "Hierarchy")
        {
            Hierarchy(ui, playing || review.has_value());
        }
        else if (name == "Inspector")
        {
            Inspector(ui, playing || review.has_value());
        }
        else if (name == "Content")
        {
            Content(ui, playing);
        }
        else if (name == "Console")
        {
            ui.WrappedText(status.message);
            for (auto& line : std::views::reverse(log)) ui.WrappedText(line);
        }
        else if (name == "Profiler")
        {
            ui.Text(
                std::format("{:.2f} ms / frame      {:.0f} FPS", duration * 1000, 1.f / std::max(.00001f, duration)));
            ui.Text(
                std::format(
                    "{} objects    {} sprites    {} boxes",
                    rows.size(),
                    frame ? frame->sprites.size() : 0,
                    frame ? frame->boxes.size() : 0));
            if (playing) ui.Text(std::format("Dropped simulation ticks: {}", skipped_ticks));
        }
        else if (auto it = extensions.find(name); it != extensions.end())
        {
            if (!it->second)
            {
                ui.Text("Panel disabled. See Console.", ui.Get(kiki::style::Invalid));
                return;
            }
            try
            {
                it->second(ui, scene, selection);
            }
            catch (const std::exception& e)
            {
                it->second = {};
                Notify(it->first + " disabled: " + e.what(), true);
            }
            catch (...)
            {
                it->second = {};
                Notify(it->first + " disabled after an unknown exception", true);
            }
        }
    }

    void DropVisual(V2 pixel, const Projection& projection)
    {
        Object item;
        item.visual = assets.Assign(root / dragging_asset, {});
        item.name = dragging_asset.stem().string();
        if (item.visual->kind == VisualKind::Sprite)
        {
            auto pos = (projection.UnprojectSprite(pixel) - SpritePosition({})) / V2{80, -80};
            item.position = {pos.x(), pos.y(), 0};
        }
        else
        {
            auto ray = projection.Ray(pixel);
            if (std::abs(ray.z()) < 1.e-5f || projection.Eye().z() * ray.z() >= 0)
            {
                throw std::invalid_argument("Drop the mesh on the ground plane");
            }
            item.position = projection.Eye() - ray * (projection.Eye().z() / ray.z());
        }
        Begin();
        item.id = NewId();
        selection = item.id;
        scene.objects.push_back(std::move(item));
        Commit();
    }

    void View(Ui& ui, Viewport& viewport, const Frame& frame)
    {
        const auto view = viewport.canvas;
        if (view.size.x() < 1 || view.size.y() < 1) return;
        auto& camera = viewport.camera;
        const auto mouse =
            ui.MouseClicked(kiki::ButtonId::Left) ? ui.MousePressPosition(kiki::ButtonId::Left) : ui.MousePosition();
        const bool inside = view.Contains(mouse) && ui.ImageContains(viewport.image, mouse);
        // Finish an existing drag before a new press can redirect it.
        const bool finishing = move && ui.MouseClicked(kiki::ButtonId::Left);
        const bool released = finishing || !ui.MouseDown(kiki::ButtonId::Left);
        const auto endpoint = ui.MouseReleasePosition(kiki::ButtonId::Left);
        if (released && !endpoint)
        {
            dragging_asset.clear();
            if (move)
            {
                Cancel();
                return;
            }
        }
        const bool sprites = frame.boxes.empty();
        if (!move && !ui.HasModal() && !ui.WantsText() && !ui.IsActive())
        {
            std::optional<V3> selected;
            if (auto it = indices.find(selection); it != indices.end()) selected = resolved[it->second].frame.position;
            camera.Update(ui, view, viewport.image, frame, selected);
        }
        else
        {
            camera.CancelDrag();
        }
        Projection projection(frame, view.position, view.size, camera.Pose(frame));
        auto inSpriteSpace = [&](const Object& item)
        {
            return item.visual ? item.visual->kind == VisualKind::Sprite : sprites;
        };
        const auto current = released && endpoint ? *endpoint : ui.MousePosition();
        if (!viewport.window && !dragging_asset.empty() && view.Contains(current) &&
            ui.ImageContains(viewport.image, current) && !ui.HasModal())
        {
            if (released)
            {
                Try([&] { DropVisual(current, projection); });
            }
            else
            {
                ui.Overlay("Place " + dragging_asset.filename().string());
            }
        }
        float nearest = 18.f * ui.Scale();
        nearest *= nearest;
        const bool picking =
            !finishing && inside && ui.ImagePressed(viewport.image) && !ui.IsActive() && !ui.HasModal();
        std::optional<Row> hit, sprite_hit;
        std::vector<Box> boxes;
        std::vector<Row> box_rows;
        auto canvas_cursor = projection.UnprojectSprite(mouse);
        for (auto row : rows)
        {
            if (!resolved[row.index].active) continue;
            const auto& item = scene.objects[row.index];
            bool flat = inSpriteSpace(item);
            if (picking && item.visual)
            {
                auto& visual = *item.visual;
                if (flat)
                {
                    auto d = canvas_cursor - SpritePosition(resolved[row.index].frame.position);
                    const auto inverse = SceneSprite(resolved[row.index].frame, visual).Model().TryInverse();
                    if (!inverse) continue;
                    const auto unit = inverse->Vector({d, 0});
                    if (std::abs(unit.x()) <= .5f && std::abs(unit.y()) <= .5f &&
                        (!sprite_hit || row.index > sprite_hit->index))
                    {
                        sprite_hit = row;
                    }
                }
                else
                {
                    boxes.push_back(SceneMesh(resolved[row.index].frame, visual));
                    box_rows.push_back(row);
                }
            }
            auto pixel =
                flat ? std::optional{projection.ProjectSprite(SpritePosition(resolved[row.index].frame.position))}
                     : projection.Project(resolved[row.index].frame.position);
            if (!pixel) continue;
            auto distance = (*pixel - mouse).SquaredLength();
            if (!item.visual && distance <= nearest)
            {
                nearest = distance;
                hit = row;
            }
        }
        if (picking)
        {
            if (sprite_hit)
            {
                hit = sprite_hit;
            }
            else if (auto picked = projection.Pick(boxes, mouse))
            {
                hit = box_rows.at(*picked);
            }
            if (hit)
            {
                auto& item = scene.objects[hit->index];
                selection = item.id;
                const auto parent = item.parent.empty() ? TransformFrame{} : resolved[indices.at(item.parent)].frame;
                if (auto inverse = parent.Axes().TryInverse())
                {
                    move = Gesture{
                        .origin = viewport.number,
                        .window = viewport.image.window,
                        .detached = viewport.window != nullptr,
                        .id = item.id,
                        .start = mouse,
                        .canvas = view,
                        .local = item.position,
                        .world = resolved[hit->index].frame.position,
                        .parent_inverse = *inverse,
                        .sprite = inSpriteSpace(item)};
                }
                else
                {
                    Notify("Cannot drag under a singular parent", true);
                }
            }
        }
        if (move)
        {
            if (ui.KeyPressed(KeyCode::Escape) || ui.HasModal() || !indices.contains(move->id))
            {
                Cancel();
            }
            else
            {
                if (move->canvas.position != view.position || move->canvas.size != view.size)
                {
                    const auto index = indices.at(move->id);
                    move->start = current;
                    move->canvas = view;
                    move->local = scene.objects[index].position;
                    move->world = resolved[index].frame.position;
                }
                auto delta = current - move->start;
                if (delta.SquaredLength() > 4 || pending)
                {
                    V3 displacement{};
                    if (move->sprite)
                    {
                        auto d = delta * V2{16.f, -9.f} / view.size / (sprites ? camera.Zoom() : 1.f);
                        displacement = {d.x(), d.y(), 0};
                    }
                    else
                    {
                        auto normal = projection.Forward();
                        auto p = [&](V2 cursor)
                        {
                            auto ray = projection.Ray(cursor);
                            return ray * ((move->world - projection.Eye()).Dot(normal) / ray.Dot(normal));
                        };
                        displacement = p(current) - p(move->start);
                    }
                    displacement = move->parent_inverse.Vector(displacement);
                    auto value = move->local + displacement;
                    if (snap)
                    {
                        for (unsigned axis = 0; axis < 3; ++axis)
                        {
                            if (std::abs(displacement[axis]) > 1.e-6f) value[axis] = std::round(value[axis] * 4) * .25f;
                        }
                    }
                    Begin();
                    scene.objects.at(indices.at(move->id)).position = value;
                    redraw = true;
                }
                if (released) move.reset();
            }
        }
    }

    void RegisterCommands()
    {
        using Scope = CommandScope;
        using C = const CommandContext&;
        auto& commands = views.commands;
        auto idle = [](C c)
        {
            return c.playing ? "Stop Play first" : "";
        };
        auto launch = [](C c)
        {
            return c.editor.external_player        ? "Player is running"
                   : c.playing                     ? "Already playing"
                   : c.editor.HasPrefabConflicts() ? "Resolve prefab conflicts"
                                                   : "";
        };
        auto controls = [](C c)
        {
#ifdef KEKE_HOT_RELOAD
            if (c.editor.reload_state == Editor::ReloadState::Replaying) return "Replay in progress";
#endif
            return c.playing ? "" : "Start Play first";
        };
        auto host = [this](Action action)
        {
            return [this, action](C)
            {
                if (action == Action::Play || action == Action::RunPlayer)
                {
                    RefreshAssets(EditorAssets::Trigger::Launch);
                    if (!assets.Issue().empty()) return;
                }
                views.commands.action = action;
            };
        };
        commands.Register(
            {.id = "save",
             .name = "Save",
             .scope = Scope::Main,
             .shortcut = {.key = KeyCode::S, .ctrl = true},
             .unavailable =
                 [](C c)
             {
                 return c.playing                       ? "Stop Play first"
                        : c.editor.HasPrefabConflicts() ? "Resolve prefab conflicts"
                        : !c.editor.IsDirty()           ? "No changes"
                                                        : "";
             },
             .execute = [this](C) { Save(); }});
        commands.Register(
            {.id = "reload",
             .name = "Reload",
             .scope = Scope::Main,
             .shortcut = {},
             .unavailable = idle,
             .execute = [this](C c) { RequestOpen(c.main, file); }});
        commands.Register(
            {.id = "undo",
             .name = "Undo",
             .scope = Scope::Main,
             .shortcut = {.key = KeyCode::Z, .ctrl = true},
             .unavailable = [this, idle](C c) { return undo.empty() ? "Nothing to undo" : idle(c); },
             .execute = [this](C) { Travel(undo, redo); }});
        commands.Register(
            {.id = "redo",
             .name = "Redo",
             .scope = Scope::Main,
             .shortcut = {.key = KeyCode::Y, .ctrl = true},
             .unavailable = [this, idle](C c) { return redo.empty() ? "Nothing to redo" : idle(c); },
             .execute = [this](C) { Travel(redo, undo); }});
        commands.Register(
            {.id = "play",
             .name = "Play",
             .scope = Scope::AnyWindow,
             .shortcut = {.key = KeyCode::F5},
             .unavailable = launch,
             .execute = host(Action::Play)});
        commands.Register(
            {.id = "pause",
             .name = "Pause / Resume",
             .scope = Scope::AnyWindow,
             .shortcut = {.key = KeyCode::F6},
             .unavailable = controls,
             .execute = host(Action::Pause)});
        commands.Register(
            {.id = "step",
             .name = "Step",
             .scope = Scope::AnyWindow,
             .shortcut = {.key = KeyCode::F7},
             .unavailable = [controls](C c) { return c.playing && !c.paused ? "Pause first" : controls(c); },
             .execute = host(Action::Step)});
        commands.Register(
            {.id = "stop",
             .name = "Stop",
             .scope = Scope::AnyWindow,
             .shortcut = {.key = KeyCode::F8},
             .unavailable = [](C c) { return c.playing || c.editor.external_player ? "" : "Nothing running"; },
             .execute = host(Action::Stop)});
        commands.Register(
            {.id = "run-player",
             .name = "Run player",
             .scope = Scope::Main,
             .shortcut = {},
             .unavailable = launch,
             .execute = host(Action::RunPlayer)});
        commands.Register(
            {.id = "reset-layout",
             .name = "Reset layout",
             .scope = Scope::Main,
             .shortcut = {},
             .unavailable = {},
             .execute = [this](C c) { views.Reset(c.main, c.playing); }});
#ifdef KEKE_HOT_RELOAD
        commands.Register(
            {.id = "cancel-replay",
             .name = "Cancel replay",
             .scope = Scope::Main,
             .shortcut = {},
             .unavailable = [](C c)
             { return c.editor.reload_state == ReloadState::Replaying ? "" : "No replay in progress"; },
             .execute = host(Action::CancelReplay)});
        commands.Register(
            {.id = "reload-code",
             .name = "Reload C++",
             .scope = Scope::Main,
             .shortcut = {},
             .unavailable =
                 [](C c)
             {
                 return c.editor.external_player                     ? "Player is running"
                        : c.editor.HasPrefabConflicts()              ? "Resolve prefab conflicts"
                        : c.editor.reload_state != ReloadState::Idle ? "Reload already pending"
                                                                     : "";
             },
             .execute = host(Action::ReloadCode)});
#endif
        commands.Register(
            {.id = "close",
             .name = "Close",
             .scope = Scope::Main,
             .shortcut = {.key = KeyCode::Q, .ctrl = true},
             .unavailable = {},
             .execute = [this](C c)
             {
                 if (c.editor.RequestClose(c.main)) views.commands.action = Action::Close;
             }});
        commands.Register(
            {.id = "add-view",
             .name = "Add Viewport",
             .scope = Scope::Main,
             .shortcut = {},
             .unavailable = {},
             .execute = [this](C c) { views.Add(c.main); }});
        commands.Register(
            {.id = "new-window",
             .name = "New Game Window",
             .scope = Scope::Main,
             .shortcut = {},
             .unavailable = [this](C) { return views.Native() ? "" : "Native windows unavailable"; },
             .execute =
                 [this](C c)
             {
                 views.OpenWindow();
                 c.main.Focus(0);
             }});
        commands.Register(
            {.id = "close-view",
             .name = "Close viewport",
             .scope = Scope::View,
             .shortcut = {},
             .unavailable = [this](C) { return views.items.size() > 1 ? "" : "Keep one viewport"; },
             .execute = [this](C c) { views.Target(c.view)->close = true; }});
        auto move_host = [this](C c)
        {
            views.Target(c.view)->move_host = true;
        };
        commands.Register(
            {.id = "detach",
             .name = "Detach",
             .scope = Scope::View,
             .shortcut = {},
             .unavailable = [this](C c)
             { return !views.Native() ? "Native windows unavailable"
                      : c.detached    ? "Already detached"
                                      : ""; },
             .execute = move_host});
        commands.Register(
            {.id = "reattach",
             .name = "Reattach",
             .scope = Scope::View,
             .shortcut = {},
             .unavailable = [](C c) { return c.detached ? "" : "Use a detached viewport"; },
             .execute = move_host});
    }

    void Toolbar(const CommandContext& command_context, float height, const Status& status)
    {
        auto& ui = command_context.main;
        auto& editor = command_context.editor;
        const auto playing = command_context.playing;
        auto& commands = views.commands;
        const auto button = [&](std::string_view id, std::string_view label = {})
        {
            ui.SameLine();
            commands.Button(ui, command_context, id, label);
        };
        ui.BeginWindow(
            "##toolbar",
            {.position = {},
             .size = {ui.Size().x(), height},
             .minimum = {},
             .fixed = true,
             .title = false,
             .save = false});
        ui.BeginDisabled(move.has_value());
        commands.Menu(command_context);
        button("save");
        button("reload");
        button("undo");
        button("redo");
        {
            kiki::Style accent;
            accent.Set(kiki::style::Field, ui.Get(kiki::style::Accent));
            auto local = ui.WithStyle(accent);
            button("play");
        }
        button("pause", command_context.paused ? "Resume" : "Pause");
        button("step");
        button("stop");
        button("run-player");
        button("reset-layout");
#ifdef KEKE_HOT_RELOAD
        using State = Editor::ReloadState;
        if (editor.reload_state == State::Replaying)
        {
            button("cancel-replay", "Cancel");
            ui.SameLine();
            ui.Text(editor.replay_progress, ui.Get(kiki::style::Emphasis));
        }
        else if (editor.reload_state != State::Idle)
        {
            ui.SameLine();
            ui.Text(
                editor.reload_state == State::Pending ? "Reload pending" : "Building C++...",
                ui.Get(kiki::style::Emphasis));
        }
        else
        {
            button("reload-code");
            ui.SameLine();
            if (ui.Button(editor.replay ? "Replay" : "Restart")) ui.OpenModal(policy);
        }
#endif
        button("close");
        const bool wrap = views.Native() && ui.Size().x() < 1000 * ui.Scale();
        if (!wrap) ui.SameLine();
        commands.Button(ui, command_context, "add-view");
        if (wrap) ui.SameLine();
        ui.EndDisabled();
        views.WindowControls(command_context);
        const bool is_dirty = editor.IsDirty();
        const bool external = editor.external_player;
        const bool paused = command_context.paused;
        ui.Text((is_dirty ? "* " : "") + scene.name, ui.Get(kiki::style::Heading));
        ui.SameLine();
        ui.Text(
            external  ? "PLAYER"
            : playing ? (paused ? "PAUSED" : "PLAYING")
                      : "SCENE",
            ui.Get(kiki::style::Emphasis));
        ui.SameLine();
        if (!assets.Issue().empty())
        {
            ui.Text("Stale preview", ui.Get(kiki::style::Invalid));
            ui.SameLine();
        }
        ui.Text(
            playing || (!failed && !status.message.empty()) ? status.message : message,
            ui.Get(failed ? kiki::style::Invalid : kiki::style::Quote));
        ui.EndWindow();
    }

    Action Modals(const CommandContext& command_context, Action action)
    {
        auto& ui = command_context.main;
        views.ReattachModal(command_context);
        if (ui.BeginModal(discard))
        {
            ui.Text("Open " + next_file.filename().string() + "?");
            if (Button(ui, "Save first", !review) && Save())
            {
                Reload();
                ui.CloseModal();
            }
            ui.SameLine();
            if (ui.Button("Discard"))
            {
                Reload();
                ui.CloseModal();
            }
            ui.SameLine();
            if (ui.Button("Cancel")) ui.CloseModal();
            ui.EndModal();
        }
        if (ui.BeginModal(move_asset))
        {
            ui.Text("Path relative to Content");
            ui.InputText("Destination", destination).Apply(destination);
            if (failed) ui.WrappedText(message);
            if (ui.Button("Confirm move") && Try([&] { MoveAsset(); })) ui.CloseModal();
            ui.SameLine();
            if (ui.Button("Cancel")) ui.CloseModal();
            ui.EndModal();
        }
        if (ui.BeginModal(remove))
        {
            ui.Text("Delete this object and all its children?");
            if (ui.Button("Delete subtree"))
            {
                Try([&] { Delete(); });
                ui.CloseModal();
            }
            ui.SameLine();
            if (ui.Button("Cancel")) ui.CloseModal();
            ui.EndModal();
        }
        if (ui.BeginModal(close))
        {
            ui.Text("Save your draft before closing?");
            if (failed) ui.WrappedText(message);
            if (Button(ui, "Save", !review) && Save())
            {
                ui.CloseModal();
                action = Action::Close;
            }
            ui.SameLine();
            if (ui.Button("Discard"))
            {
                ui.CloseModal();
                action = Action::Close;
            }
            ui.SameLine();
            if (ui.Button("Cancel")) ui.CloseModal();
            ui.EndModal();
        }
        return action;
    }
};

Editor::Editor(const fs::path& path, SceneContext context)
    : state_(std::make_unique<State>(draft_, fs::absolute(path), std::move(context)))
{
}
Editor::~Editor() = default;
std::uint64_t Editor::AssetVersion() const
{
    return state_->asset_version;
}
std::uint64_t Editor::Version() const
{
    return state_->version;
}
const fs::path& Editor::ScenePath() const
{
    return state_->file;
}
bool Editor::Save()
{
    return state_->Save();
}
bool Editor::HasPrefabConflicts() const
{
    return state_->review.has_value();
}
bool Editor::IsDirty() const
{
    return state_->dirty || state_->pending.has_value();
}
bool Editor::RequestClose(kiki::Context& ui)
{
    if (!IsDirty()) return true;
    ui.OpenModal(close);
    return false;
}

void Editor::RegisterCommand(EditorCommand command)
{
    if (!command.execute) throw std::invalid_argument("Command handler is required");
    command.execute = [this, run = std::move(command.execute)](const CommandContext& c)
    {
        try
        {
            run(c);
        }
        catch (const std::exception& e)
        {
            state_->Notify(e.what(), true);
        }
        catch (...)
        {
            state_->Notify("Extension command failed", true);
        }
    };
    state_->views.commands.Register(std::move(command));
}

void Editor::RegisterPanel(std::string title, Panel draw)
{
    if (!draw) throw std::invalid_argument("Panel draw callback is required");
    constexpr std::string_view prefix = "Viewport ";
    if (title == Viewport::Name || (title.starts_with(prefix) && title.size() > prefix.size() &&
                                    title.find_first_not_of("0123456789", prefix.size()) == title.npos))
    {
        throw std::invalid_argument("Viewport names are reserved for editor views");
    }
    state_->workspace.Register(title, kiki::Dock::Bottom);
    state_->extensions.emplace(std::move(title), std::move(draw));
}

void Editor::Select(std::string_view id)
{
    if (id.empty() || state_->indices.contains(std::string(id))) state_->selection = id;
}

void Editor::AppendDraftVisuals(Frame& frame) const
{
    AppendResolvedVisuals(frame, draft_, state_->resolved, ScenePath().parent_path(), nullptr, state_->assets.Paths());
}

ViewTransform Editor::Camera(const Frame& frame) const
{
    return state_->views.items.front().camera.Pose(frame);
}
Viewports& Editor::Views()
{
    return state_->views;
}
kiki::Rect Editor::Canvas() const
{
    return state_->views.items.front().canvas;
}
void Editor::RenderViews(Ui& main, Renderer& renderer, const Frame* snapshot, bool playing, uint64_t tick)
{
    auto& state = *state_;
    for (auto& viewport : state.views.items)
    {
        if (!viewport.Visible()) continue;
        auto& ui = viewport.Ui(main);
        viewport.draw_count = state.views.draws;
        viewport.Render(renderer, snapshot, playing, tick);
        if (playing || !snapshot || viewport.GameView() || state.review) continue;
        const auto& frame = *snapshot;
        const auto size = viewport.Resolution().Cast<float>();
        const auto canvas = FitCanvas(size);
        const auto scale = ui.Scale() * size.x() / viewport.image.bounds.size.x();
        auto& overlay = state.gizmos;
        overlay.BeginFrame(size, 0);
        auto style = overlay.WithStyle(
            kiki::Style{}
                .Set(kiki::style::WindowPadding, 0.f)
                .Set(kiki::style::Panel, {.r = 0, .g = 0, .b = 0, .a = 0}));
        overlay.BeginWindow(
            "##gizmos",
            {.position = canvas.position,
             .size = canvas.size,
             .minimum = {},
             .fixed = true,
             .title = false,
             .save = false});
        Projection projection(frame, canvas.position, canvas.size, viewport.camera.Pose(frame));
        for (auto row : state.rows)
        {
            const auto& object = state.resolved[row.index];
            if (!object.active) continue;
            const auto& item = draft_.objects[row.index];
            const bool flat = item.visual ? item.visual->kind == VisualKind::Sprite : frame.boxes.empty();
            const auto pixel = flat ? std::optional{projection.ProjectSprite(SpritePosition(object.frame.position))}
                                    : projection.Project(object.frame.position);
            if (!pixel) continue;
            const bool chosen = item.id == state.selection;
            const float radius = scale * (chosen ? 8.f : 3.f);
            V2 inset{radius, radius};
            overlay.Border(
                {.position = *pixel - inset, .size = 2.f * inset},
                ui.Get(chosen ? kiki::style::Emphasis : kiki::style::Heading),
                2.f * scale);
            if (chosen)
            {
                overlay.Line(*pixel, *pixel + V2{25, 0} * scale, ui.Get(kiki::style::Invalid), 2.f * scale);
                overlay.Line(*pixel, *pixel - V2{0, 25} * scale, ui.Get(kiki::style::Heading), 2.f * scale);
            }
        }
        overlay.EndWindow();
        viewport.Overlay(overlay.EndFrame());
    }
}

Action Editor::Draw(Ui& ui, V2 framebuffer, bool playing, bool paused, const Status& status, const Frame* frame)
{
    auto& state = *state_;
    auto now = Clock::now();
    float elapsed = std::chrono::duration<float>(now - state.last_frame).count();
    state.duration = state.duration > 0 ? std::lerp(state.duration, elapsed, .1f) : elapsed;
    state.last_frame = now;
    if (state.restore)
    {
        state.layout_file = state.file.parent_path() / ".keke" / "local" / "editor.layout";
        std::ifstream in{state.layout_file};
        std::string layout{std::istreambuf_iterator<char>{in}, {}};
        if (!state.views.Load(ui, layout)) state.Notify("Invalid workspace layout", true);
        state.restore = false;
    }
    kiki::Style style;
    style.Set(kiki::style::FontSize, 14.f).Set(kiki::style::ButtonPadding, 7.f);
    auto local = ui.WithStyle(style);
    float toolbar =
        ui.LineHeight() * (framebuffer.x() < 800 * ui.Scale() ? 3.f : 2.f) + 2 * ui.Pixels(kiki::style::WindowPadding);
    const auto before = Version();
    const auto assets_before = AssetVersion();
    if (state.views.Focused(ui) != &ui || ui.MouseClicked(kiki::ButtonId::Left)) state.dragging_asset.clear();
    const bool primary = state.views.MainDrawable();
#ifdef KEKE_HOT_RELOAD
    if (primary && offer_restart && !ui.HasModal())
    {
        offer_restart = false;
        ui.OpenModal(policy);
    }
#endif
    auto* keys = state.views.Focused(ui);
    CommandContext context{.editor = *this, .main = ui, .playing = playing, .paused = paused};
    uint64_t used{};
    for (auto& view : state.views.items)
    {
        if (&view.Ui(ui) == keys && !view.close && (view.window || view.Visible()) &&
            (!context.view || view.used > used))
        {
            context.view = view.number;
            context.detached = view.window != nullptr;
            used = view.used;
        }
    }
    auto& commands = state.views.commands;
    // Kiki handles Tab traversal in BeginFrame, before we see the characters typed into the previous field.
    const bool leaving_text = keys == &ui && state.editing_text && ui.KeyPressed(KeyCode::Tab);
    commands.Begin(
        context,
        leaving_text ? nullptr : keys,
        state.move || state.pending || !state.dragged.empty() || !state.dragging_asset.empty());
    auto main_context = context;
    if (main_context.detached)
    {
        main_context.view = 0;
        main_context.detached = false;
    }
    if (primary) state.Toolbar(main_context, toolbar, status);
    auto action = commands.action;
    if (action != Action::None && keys) keys->Focus(0);
    if (ui.HasModal() || commands.Captured()) keys = nullptr;
    kiki::Rect body{.position = {0, toolbar}, .size = {framebuffer.x(), std::max(1.f, framebuffer.y() - toolbar)}};
    state.views.Begin(ui, (playing && action != Action::Stop) || action == Action::Play);
    if (primary)
    {
        state.workspace.Draw(
            ui,
            body,
            [&](std::string_view panel)
            { state.DrawPanel(main_context, ui, panel, playing, status, frame, dropped_ticks); });
    }
    state.views.DrawWindows(context);
    state.views.Resolve(ui);
    if (state.views.Changed())
    {
        std::error_code ec;
        fs::create_directories(state.layout_file.parent_path(), ec);
        if (ec || !(std::ofstream(state.layout_file) << state.views.Save()).flush())
        {
            state.Notify("Could not save workspace layout", true);
        }
    }
    if (playing || ui.KeyPressed(KeyCode::Escape)) state.dragging_asset.clear();
    const auto editable = [&](const Viewport& view)
    {
        return keys == &view.Ui(ui) && frame && !view.GameView() && view.Visible() && !view.close && !state.review &&
               before == Version() && assets_before == AssetVersion() && action != Action::Play &&
               action != Action::Stop;
    };
    if (state.move && (playing || std::ranges::none_of(
                                      state.views.items,
                                      [&](const auto& view)
                                      {
                                          return editable(view) && view.number == state.move->origin &&
                                                 view.image.window == state.move->window &&
                                                 state.move->detached == (view.window != nullptr);
                                      })))
    {
        state.Cancel();
    }
    if (primary && state.review)
    {
        state.dragging_asset.clear();
        state.Try(
            [&]
            {
                const auto previous = state.review->Answered();
                auto review_area =
                    kiki::Rect{.position = body.position + body.size * V2{.2f, 0}, .size = body.size * V2{.6f, .75f}};
                auto resolved = state.review->Draw(ui, review_area, state.file, state.saved, state.context);
                if (!resolved)
                {
                    if (state.review->Answered() != previous) state.redo.clear();
                    state.dirty = state.review->Answered() != 0;
                    return;
                }
                state.undo.push_back(
                    {.scene = std::move(draft_), .selection = state.selection, .review = std::move(state.review)});
                state.redo.clear();
                state.Restore({.scene = std::move(*resolved), .selection = state.selection});
                state.Notify("Prefab conflicts resolved. Save to update the scene.");
            });
    }
    for (auto& view : state.views.items)
    {
        auto& source = view.Ui(ui);
        if (ui.HasModal() || !editable(view) || (state.move && state.move->origin != view.number))
        {
            view.camera.CancelDrag();
        }
        else if (!playing)
        {
            state.View(source, view, *frame);
        }
        else if (!source.HasModal() && !source.WantsText() && !source.IsActive())
        {
            view.camera.Update(source, view.canvas, view.image, *frame, std::nullopt);
        }
        else
        {
            view.camera.CancelDrag();
        }
    }
    if (!ui.MouseDown(kiki::ButtonId::Left)) state.dragging_asset.clear();
    if (state.redraw) state.Try([&] { state.Rebuild(); });
    state.redraw = false;
    if (state.pending && !state.move && !ui.IsActive() && !ui.WantsText()) state.Try([&] { state.Commit(); });
    if (primary) action = state.Modals(main_context, action);
#ifdef KEKE_HOT_RELOAD
    if (primary && ui.BeginModal(policy))
    {
        ui.WrappedText(
            "Restart starts from the current draft. Replay runs the new code from the original scene, seed and inputs. "
            "Changed rules can change past outcomes.");
        ui.WrappedText(
            "Use Replay only for deterministic games with no external effects before activation. Files must stay "
            "unchanged.");
        const bool idle = reload_state == ReloadState::Idle;
        if (!replay_reason.empty())
        {
            ui.WrappedText(replay_reason);
            if (playing && Button(ui, "Reload and Restart", idle))
            {
                action = Action::RestartOnce;
                ui.CloseModal();
            }
        }
        if (Button(ui, "Use Restart", idle))
        {
            replay = false;
            ui.CloseModal();
        }
        ui.SameLine();
        if (Button(ui, "Use Replay", idle))
        {
            replay = true;
            ui.CloseModal();
        }
        ui.SameLine();
        if (ui.Button("Cancel")) ui.CloseModal();
        ui.EndModal();
    }
#endif
    state.editing_text = ui.WantsText();
    if ((state.review || ui.HasModal()) && (action == Action::Play || action == Action::RunPlayer)) return Action::None;
    return action;
}
}  // namespace keke
