#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

#include <array>
#include <cerrno>
#include <clip/command.hpp>
#include <iostream>
#include <keke_assets/catalogue.hpp>
#include <keke_cli/cli.hpp>
#include <keke_scene/conflicts.hpp>
#include <keke_scene/schema.hpp>
#include <keke_scene_assets/resolver.hpp>
#include <optional>

#include "commands.hpp"

namespace keke
{
namespace
{
using cli::Json;
namespace fs = std::filesystem;

clip::Command Leaf(std::string name, std::string description)
{
    clip::Command command(std::move(name), std::move(description));
    command.Option("--project", "FILE", "Path to scene.json").Flag("--json", "Emit one versioned JSON result");
    return command;
}

clip::Command Commands(std::string_view slug)
{
    clip::Command root(std::string(slug) + "_cli", "Keke project tools");
    root.AddCommand(
        clip::Command("project", "Inspect the project").AddCommand(Leaf("inspect", "Show game and scene paths")));
    root.AddCommand(
        clip::Command("schema", "Discover editable fields")
            .AddCommand(Leaf("list", "Show authored types"))
            .AddCommand(Leaf("describe", "Show field types and defaults").Positional("TYPE")));
    root.AddCommand(
        clip::Command("scene", "Inspect or edit the scene")
            .AddCommand(Leaf("list", "Show the entry scene"))
            .AddCommand(Leaf("inspect", "Show scene data and revision").Positional("SCENE", false))
            .AddCommand(Leaf("validate", "Check the hierarchy and game").Positional("SCENE", false))
            .AddCommand(
                Leaf("migrate-assets", "Replace visual paths in this scene and its prefabs with imported asset IDs")
                    .Flag("--dry-run", "Preview the change and inspect both revisions")
                    .Option("--expect-revision", "REV", "Scene revision from the preview")
                    .Option("--expect-asset-revision", "REV", "Asset revision from the preview"))
            .AddCommand(
                Leaf(
                    "apply",
                    R"(Apply a JSON document like {"version":1,"operations":[{"op":"set_field","object":"player","field":"speed","value":3}]}.
Other operations use object plus create (name, optional parent), delete (leaf only), restore (full removed prefab object ID), reparent (parent, optional keep_world), instantiate (prefab, optional parent), revert or apply_override (optional field), or unpack.
Use add_component or remove_component with type, then set_field with components.TYPE.FIELD.
Use schema describe Object for fields. Supply --dry-run or --expect-revision.)")
                    .Positional("FILE")
                    .Flag("--dry-run", "Preview the change without writing")
                    .Option("--expect-revision", "REV", "Save only against this reviewed revision")));
    root.AddCommand(
        clip::Command("asset", "Inspect assets relative to the scene directory")
            .AddCommand(Leaf("list", "Show the catalogue and revision"))
            .AddCommand(Leaf("validate", "Diagnose stale or invalid assets"))
            .AddCommand(Leaf("dependencies", "List dependencies of one asset")
                            .Positional("ID")
                            .Flag("--reverse", "List asset dependants and scene users of the ID"))
            .AddCommand(Leaf("import", "Import or refresh a source")
                            .Positional("PATH")
                            .Option("--expect-revision", "REV", "Required revision from asset list"))
            .AddCommand(Leaf("move", "Move an asset and its sidecar")
                            .Positional("ID")
                            .Positional("PATH")
                            .Option("--expect-revision", "REV", "Required revision from asset list")));
    root.AddCommand(
        clip::Command("prefab", "Inspect prefab definitions and resolve conflicts")
            .AddCommand(Leaf("conflicts", "List conflicting fields in review order and report the source revision"))
            .AddCommand(
                Leaf(
                    "resolve",
                    R"(Resolve each field in order using a JSON file like {"version":1,"choices":[{"field":"ice/lens/glass.name","choice":"local"}]}.
Choose local or inherited for every conflict. Review any newly exposed fields before retrying.)")
                    .Positional("FILE")
                    .Option("--expect-revision", "REV", "Required revision from prefab conflicts")
                    .Flag("--dry-run", "Preview resolution without writing"))
            .AddCommand(Leaf("list", "List prefab names"))
            .AddCommand(Leaf("inspect", "Inspect a prefab definition").Positional("ID"))
            .AddCommand(Leaf("validate", "Validate a prefab in the scene").Positional("ID")));
    root.AddCommand(Leaf("validate", "Validate the scene and create the game"));
    root.AddCommand(
        clip::Command("scenario", "Reproduce input and verify gameplay")
            .AddCommand(
                Leaf(
                    "run",
                    R"(Run {"ticks":60,"seed":7,"inputs":[{"tick":1,"keys":["W"]}],"expect":{"outcome":"running"}}.
Input keys stay held until replaced. Optional checks contain tick and any of outcome, score or message.)")
                    .Positional("FILE")));
    for (bool capture : {false, true})
    {
        auto command = capture ? Leaf("capture", "Render in the sibling player offscreen")
                               : Leaf("simulate", "Run a fixed number of 60 Hz ticks on the CPU");
        command.Option("--scene", "NAME", "Require the given scene name")
            .Option("--ticks", "N", "Tick count (default 60)")
            .Option("--seed", "N", "Random seed (default 1)");
        if (capture)
        {
            command.Option("--output", "FILE", "New PNG or PPM file")
                .Option("--api", "auto|vulkan|opengl", "Override the project graphics API")
                .Flag("--safe-graphics", "Ignore saved graphics preferences");
        }
        root.AddCommand(std::move(command));
    }
    return root;
}

fs::path ScenePath(const clip::Result& args, std::string_view slug, const fs::path& source_scene)
{
    auto relative = fs::path("content") / slug / "scene.json";
    const auto staged = fs::read_symlink("/proc/self/exe").parent_path() / relative;
    auto path = staged;
    if (auto supplied = args.Get("--project"))
    {
        path = fs::absolute(*supplied);
    }
    else if (!source_scene.empty())
    {
        path = source_scene;
    }
    else if (auto source = FindSourceScene(slug, "scene.json"))
    {
        path = *source;
    }
    const bool write = ((args.command == "apply" || args.command == "migrate-assets" || args.command == "resolve") &&
                        !args.Contains("--dry-run")) ||
                       args.command == "import" || args.command == "move";
    if (write && fs::weakly_canonical(path.parent_path()) == fs::weakly_canonical(staged.parent_path()))
    {
        throw clip::ParseError("Staged scenes are read-only. Specify --project with a source scene.");
    }
    return path;
}

Json Capture(
    std::string_view slug,
    const fs::path& scene,
    const fs::path& output,
    std::uint64_t ticks,
    std::uint64_t seed,
    const clip::Result& options)
{
    const auto player = fs::read_symlink("/proc/self/exe").parent_path() / (std::string(slug) + "_player");
    if (output.extension() != ".png" && output.extension() != ".ppm")
    {
        throw clip::ParseError("Use .png or .ppm for --output");
    }
    if (fs::exists(fs::symlink_status(output)))
    {
        throw std::system_error(std::make_error_code(std::errc::file_exists), output.string());
    }
    std::vector<std::string> tokens{
        player.string(),
        "--project",
        scene.string(),
        "--seed",
        std::to_string(seed),
        "--klvk",
        "run",
        "--presentation",
        "offscreen",
        "--size",
        "1280x720",
        "--fps",
        "60",
        "--frames",
        std::to_string(ticks),
        "--capture",
        output.string(),
        "--capture-frame",
        std::to_string(ticks)};
    if (auto api = options.Get("--api"))
    {
        if (*api != "vulkan" && *api != "opengl" && *api != "auto")
        {
            throw clip::ParseError("Expected auto, vulkan or opengl for --api");
        }
        tokens.emplace_back("--api");
        tokens.emplace_back(*api);
    }
    if (options.Contains("--safe-graphics")) tokens.emplace_back("--safe-graphics");
    std::vector<char*> argv;
    argv.reserve(tokens.size());
    for (auto& token : tokens) argv.push_back(token.data());
    argv.push_back(nullptr);
    posix_spawn_file_actions_t actions;
    auto check = [](int result)
    {
        if (result) throw std::system_error(result, std::generic_category(), "Cannot launch player");
    };
    // Only the sibling player knows its compiled backends and effective project
    // settings. Include its error in the CLI diagnostic without probing twice.
    std::array<char, 4096> buffer{};
    std::string diagnostic;
    diagnostic.reserve(2 * buffer.size());
    check(posix_spawn_file_actions_init(&actions));
    std::array<int, 2> channel{};
    if (pipe2(channel.data(), O_CLOEXEC) != 0)
    {
        const int error = errno;
        posix_spawn_file_actions_destroy(&actions);
        throw std::system_error(error, std::generic_category(), "Cannot read player diagnostics");
    }
    int result = posix_spawn_file_actions_adddup2(&actions, STDERR_FILENO, STDOUT_FILENO);
    if (!result) result = posix_spawn_file_actions_adddup2(&actions, channel[1], STDERR_FILENO);
    pid_t pid{};
    if (!result) result = posix_spawn(&pid, player.c_str(), &actions, nullptr, argv.data(), environ);
    posix_spawn_file_actions_destroy(&actions);
    close(channel[1]);
    // Drain before waiting, retaining only the tail of potentially large driver logs.
    while (!result)
    {
        const auto count = read(channel[0], buffer.data(), buffer.size());
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) break;
        diagnostic.append(buffer.data(), static_cast<std::size_t>(count));
        if (diagnostic.size() > buffer.size())
        {
            const auto excess = diagnostic.size() - buffer.size();
            std::cerr.write(diagnostic.data(), static_cast<std::streamsize>(excess));
            diagnostic.erase(0, excess);
        }
    }
    close(channel[0]);
    check(result);
    int status{};
    while (waitpid(pid, &status, 0) < 0)
    {
        if (errno != EINTR) throw std::system_error(errno, std::generic_category(), "Cannot wait for player");
    }
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0 || !fs::is_regular_file(output) || !fs::file_size(output))
    {
        while (!diagnostic.empty() && (diagnostic.back() == '\n' || diagnostic.back() == '\r')) diagnostic.pop_back();
        throw std::system_error(
            std::make_error_code(std::errc::io_error),
            diagnostic.empty() ? "Offscreen capture failed" : "Offscreen capture failed: " + diagnostic);
    }
    std::cerr << diagnostic;
    return {{"output", output.string()}, {"frame", ticks}, {"seed", seed}};
}

Json AssetData(const Asset& asset)
{
    return {
        {"id", asset.id},
        {"kind", asset.kind},
        {"path", asset.path.generic_string()},
        {"dependencies", asset.dependencies},
        {"generation", asset.generation},
        {"stale", asset.stale}};
}

Json AssetCommand(const SceneContext& context, const fs::path& path, const clip::Result& args, Json& result)
{
    if (!fs::is_regular_file(path)) throw std::invalid_argument("Expected a project scene file");
    const auto directory = fs::canonical(path.parent_path());
    const auto root = ContentRoot(path.parent_path());
    Catalogue catalogue(root);
    const auto revision = catalogue.Revision();
    result["revision"] = revision;
    if (args.command == "list")
    {
        Json assets = Json::array();
        for (const auto& asset : ScopedAssets(directory)) assets.push_back(AssetData(asset));
        return assets;
    }
    if (args.command == "validate")
    {
        const auto errors = catalogue.Validate();
        if (!errors.empty())
        {
            result["data"] = errors;
            throw std::invalid_argument(errors.front());
        }
        return {{"valid", true}};
    }
    if (args.command == "dependencies")
    {
        const auto id = *args.Get("ID");
        const bool reverse = args.Contains("--reverse");
        auto dependencies = catalogue.Dependencies(id, reverse);
        if (reverse)
        {
            const auto scene = LoadScene(path, context);
            auto users = Json::array();
            for (const auto& object : scene.objects)
            {
                if (object.visual && object.visual->asset_id && object.visual->asset_id->value == id)
                {
                    users.push_back(object.id);
                }
            }
            result["scene_users"] = std::move(users);
        }
        return dependencies;
    }
    const auto expected = args.Get("--expect-revision");
    if (!expected) throw clip::ParseError("Supply --expect-revision from asset list");
    if (*expected != revision) throw AssetConflict("Catalogue changed. Inspect asset list again.");
    auto destination = fs::path(*args.Get("PATH"));
    if (directory != root)
    {
        if (args.command == "move" && std::ranges::none_of(
                                          ScopedAssets(directory),
                                          [&](const Asset& entry) { return entry.id == *args.Get("ID"); }))
        {
            throw std::invalid_argument("Unknown asset in scene directory");
        }
        destination = directory.lexically_relative(root) / destination;
    }
    auto asset = args.command == "move" ? catalogue.Move(*args.Get("ID"), destination, revision)
                                        : catalogue.Import(destination, revision);
    result["revision"] = catalogue.Revision();
    asset.path = (root / asset.path).lexically_relative(directory);
    return AssetData(asset);
}

void CheckVisualFiles(const Scene& scene, const fs::path& file)
{
    (void)ResolveVisualAssets(scene, file.parent_path());
}

Json ConflictCommand(const GameHost& host, const fs::path& path, const clip::Result& args, Json& result)
{
    const bool resolve = args.command == "resolve";
    const auto expected = args.Get("--expect-revision");
    Json choices;
    std::vector<bool> keep_local;
    if (resolve)
    {
        if (!expected || expected->empty()) throw clip::ParseError("Supply --expect-revision from prefab conflicts");
        auto request = ReadJsonFile(*args.Get("FILE"));
        cli::CheckKeys(request, {"version", "choices"});
        if (!request.at("version").is_number_integer() || request.at("version") != 1)
        {
            throw std::invalid_argument("Expected resolution version 1");
        }
        choices = std::move(request.at("choices"));
        if (!choices.is_array()) throw std::invalid_argument("Expected an array of conflict choices");
        for (const auto& item : choices)
        {
            cli::CheckKeys(item, {"field", "choice"});
            const auto& choice = item.at("choice");
            if (choice != "local" && choice != "inherited")
            {
                throw std::invalid_argument("Choose local or inherited for each conflict");
            }
            keep_local.push_back(choice == "local");
        }
    }

    PrefabReview review;
    Json changes;
    {
        DirectoryLock reader(path.parent_path(), DirectoryLock::Access::Read);
        review = ReviewPrefabs(path, keep_local, expected.value_or(""), host.context);
        result["revision"] = review.revision;
        auto conflicts = Json::array();
        for (const auto& item : review.conflicts)
        {
            conflicts.push_back(
                {{"field", item.field}, {"base", item.base}, {"inherited", item.inherited}, {"local", item.local}});
        }
        if (!resolve) return conflicts;
        result["data"] = std::move(conflicts);
        if (review.conflicts.empty()) throw std::invalid_argument("No prefab conflicts to resolve");
        if (choices.size() != review.conflicts.size())
        {
            throw std::invalid_argument("Supply exactly one choice per conflict in review order");
        }
        for (std::size_t i = 0; i < choices.size(); ++i)
        {
            if (choices[i].at("field") != review.conflicts[i].field)
            {
                throw std::invalid_argument("Expected a choice for " + review.conflicts[i].field);
            }
        }
        changes = Json::diff(ReadJsonFile(path), SceneDocument(review.scene.value()));
    }
    Validate(review.scene.value());
    CheckVisualFiles(review.scene.value(), path);
    InstantiateGame(host.factory, review.scene.value(), 1, GameMode::Preview);
    const bool preview = args.Contains("--dry-run");
    if (!preview) result["revision"] = SaveProjectScene(path, review.scene.value(), review.revision);
    return {{"dry_run", preview}, {"diff", changes}};
}

Json Execute(
    const GameHost& host,
    const fs::path& source_scene,
    std::string_view slug,
    const clip::Result& args,
    Json& result)
{
    const auto& group = args.path.at(0);
    if (group == "schema")
    {
        auto schema = ObjectSchema(host.context);
        const auto& components = schema.at("components");
        if (args.command == "list")
        {
            auto names = Json::array({"Object"});
            for (const auto& [name, description] : components.items()) names.push_back(name);
            return names;
        }
        std::string type(*args.Get("TYPE"));
        if (type == "Object") return schema;
        if (!components.contains(type)) throw std::invalid_argument("Unknown type " + type);
        return components.at(type);
    }
    const auto path = ScenePath(args, slug, source_scene);
    result["source"] = path.string();
    if (group == "asset") return AssetCommand(host.context, path, args, result);
    if (group == "prefab" && (args.command == "conflicts" || args.command == "resolve"))
    {
        return ConflictCommand(host, path, args, result);
    }
    auto scene = LoadScene(path, host.context);
    auto revision = Revision(scene);
    result["revision"] = revision;
    auto scene_name = args.Get("SCENE").value_or(args.Get("--scene").value_or(scene.name));
    if (scene_name != scene.name) throw std::invalid_argument("Expected scene " + scene.name);
    if (group == "project") return {{"game", slug}, {"scene", scene.name}, {"path", path.string()}};
    if (group == "prefab")
    {
        auto definitions = SceneDocument(scene).value("prefabs", Json::object());
        if (args.command == "list")
        {
            auto names = Json::array();
            for (const auto& [name, definition] : definitions.items()) names.push_back(name);
            return names;
        }
        std::string id(*args.Get("ID"));
        if (!definitions.contains(id)) throw std::invalid_argument("No such prefab " + id);
        if (args.command == "validate") return {{"prefab", id}, {"valid", true}};
        return definitions.at(id);
    }
    if (args.command == "inspect") return SceneJson(scene);
    if (args.command == "list") return Json::array({scene.name});
    if (args.command == "validate")
    {
        Validate(scene);
        CheckVisualFiles(scene, path);
        InstantiateGame(host.factory, scene, 1, GameMode::Preview);
        return {{"valid", true}, {"objects", scene.objects.size()}};
    }
    if (args.command == "apply" || args.command == "migrate-assets")
    {
        const bool preview = args.Contains("--dry-run");
        const auto expected = args.Get("--expect-revision");
        if (!preview && !expected) throw clip::ParseError("Use --dry-run or --expect-revision REV");
        if (expected && *expected != revision) throw StaleRevision("Scene changed. Review a new dry run.");
        std::optional<Catalogue> catalogue;
        Json changes;
        if (args.command == "migrate-assets")
        {
            const auto expected_assets = args.Get("--expect-asset-revision");
            if (!preview && !expected_assets) throw clip::ParseError("Supply --expect-asset-revision from the preview");
            catalogue.emplace(ContentRoot(path.parent_path()));
            const auto asset_revision = catalogue->Revision();
            result["asset_revision"] = asset_revision;
            if (expected_assets && *expected_assets != asset_revision)
            {
                throw AssetConflict("Catalogue changed. Review a new dry run.");
            }
            changes = cli::MigrateVisualAssets(scene, ScopedAssets(path.parent_path()));
        }
        else
        {
            changes = cli::Edit(scene, ReadJsonFile(*args.Get("FILE")));
        }
        CheckVisualFiles(scene, path);
        InstantiateGame(host.factory, scene, 1, GameMode::Preview);
        if (catalogue && (preview || changes.empty()) && catalogue->Revision() != result.at("asset_revision"))
        {
            throw AssetConflict("Catalogue changed during migration. Review a new dry run.");
        }
        if (!preview && !changes.empty())
        {
            result["revision"] = SaveProjectScene(path, scene, revision, result.value("asset_revision", std::string{}));
        }
        return {{"dry_run", preview}, {"diff", changes}};
    }
    CheckVisualFiles(scene, path);
    if (group == "scenario")
    {
        const auto scenario = ReadJsonFile(*args.Get("FILE"));
        if (!scenario.contains("expect") && (!scenario.contains("checks") || scenario.at("checks").empty()))
        {
            throw std::invalid_argument("Provide at least one check or a final expectation");
        }
        return cli::Simulate(host.factory, scene, scenario);
    }
    const bool capture = group == "capture";
    const auto ticks = clip::ParseNumber<std::uint64_t>(
        args.Get("--ticks").value_or("60"),
        "--ticks",
        capture ? 1 : 0,
        cli::max_ticks);
    const auto seed = clip::ParseNumber<std::uint64_t>(args.Get("--seed").value_or("1"), "--seed");
    if (capture)
    {
        auto output = args.Get("--output");
        if (!output) throw clip::ParseError("Capture requires --output FILE");
        return Capture(slug, path, fs::absolute(*output), ticks, seed, args);
    }
    return cli::Simulate(host.factory, scene, {{"ticks", ticks}, {"seed", seed}});
}
}  // namespace

int RunCli(int argc, char** argv, std::string_view slug, const GameHost& host, const fs::path& source_scene)
{
    const auto tokens = clip::Arguments(argc, argv);
    bool machine = std::ranges::find(tokens, "--json") != tokens.end();
    Json result = {{"version", 1}, {"success", false}, {"diagnostics", Json::array()}, {"data", nullptr}};
    auto fail = [&](int status, std::string_view code, std::string_view message)
    {
        result["diagnostics"].push_back({{"code", code}, {"message", message}});
        if (machine)
        {
            std::cout << result.dump(-1, ' ', false, Json::error_handler_t::replace) << '\n';
        }
        else
        {
            std::cerr << code << " - " << message << '\n';
            if (!result["data"].is_null()) std::cerr << result["data"].dump(2) << '\n';
        }
        return status;
    };
    try
    {
        const auto args = Commands(slug).Parse(tokens);
        if (!args.help.empty())
        {
            std::cout << args.help;
            return 0;
        }
        machine = args.Contains("--json");
        result["data"] = Execute(host, source_scene, slug, args, result);
        result["success"] = true;
        std::cout << result.dump(machine ? -1 : 2) << '\n';
        return 0;
    }
    catch (const clip::ParseError& error)
    {
        return fail(2, "cli.usage", error.what());
    }
    catch (const AssetConflict& error)
    {
        return fail(4, "asset.stale_revision", error.what());
    }
    catch (const StaleRevision& error)
    {
        return fail(4, "edit.stale_revision", error.what());
    }
    catch (const cli::AssertionFailed& error)
    {
        result["data"] = error.detail;
        return fail(
            5,
            "scenario.mismatch",
            "Assertion failed at tick " + error.detail.at("tick").dump() + " for " +
                error.detail.at("field").get<std::string>() + " (expected " + error.detail.at("expected").dump() +
                ", observed " + error.detail.at("observed").at(error.detail.at("field").get<std::string>()).dump() +
                ")");
    }
    catch (const std::system_error& error)
    {
        return fail(6, "host.io", error.what());
    }
    catch (const std::exception& error)
    {
        return fail(3, "data.invalid", error.what());
    }
}
}  // namespace keke
