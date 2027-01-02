"""Select static lifecycle modules from configured targets, one host at a time."""

import json
from pathlib import Path
import re
import sys


MODES = {"player", "cli", "editor"}
DESKTOP = {"keke_app", "keke_klvk", "keke_editor", "klvk", "klvk_rhi", "kiki",
           "glfw", "Vulkan::Vulkan", "OpenGL::GL", "OpenAL::OpenAL"}


def library(target):
    name = Path(target).name.rsplit("::", 1)[-1].removeprefix("-l:").removeprefix("-l").lower()
    return re.split(r"\.(?:so|a|dylib)(?:\.|$)", name.removeprefix("lib"))[0].removesuffix("-static").removesuffix("-shared")


def identifier(value):
    if not isinstance(value, str) or not re.fullmatch(r"[A-Za-z_][A-Za-z_0-9]*", value):
        raise ValueError(f"Invalid target name {value!r}")
    return value


def names(values):
    if not isinstance(values, list) or not all(isinstance(v, str) for v in values):
        raise ValueError(f"Expected a list of names, got {values!r}")
    if len(values) != len(set(values)):
        raise ValueError(f"Duplicate declaration in {values!r}")
    return values


def read(path):
    value = json.loads(path.read_text())
    if not isinstance(value, dict):
        raise ValueError(f"Expected an object in {path}")
    return value


def resolve(game, roots, mode, modules, links, host=None, excluded=(), reachable=None):
    """Walk both lifecycle and ordinary library edges. Only residents start."""
    ordered = []
    active = set()
    visited = set()

    def available(spec):
        return mode in spec.get("modes", MODES)

    def visit(target, resident):
        if "$<" in target:
            raise ValueError(f"Cannot resolve link expression {target} in {mode}")
        if mode == "cli" and target.startswith("LOCAL_IMPORT:") and target != "LOCAL_IMPORT:Threads::Threads":
            raise ValueError(f"Use a GLOBAL imported target for CLI dependency {target}")
        if target in active:
            raise ValueError(f"Dependency cycle at {target}")
        if target in excluded:
            raise ValueError(f"Editor dependency on {target}")
        spec = modules.get(target)
        if spec:
            if not available(spec):
                raise ValueError(f"{target} is unavailable in {mode}")
            if spec["kind"] == "gameplay" and (resident or target != game):
                raise ValueError(f"Illegal gameplay dependency on {target}")
            if spec["kind"] == "editor" and mode != "editor":
                raise ValueError(f"Editor dependency on {target}")
            resident = spec["kind"] != "gameplay"
        # A project named x11_racer can still supply a headless CLI.
        lib = library(target) if target != host and not spec else ""
        if mode == "cli" and (target in DESKTOP or lib.startswith(
                ("gles", "pipewire", "wayland-client", "x11", "xcb", "sdl2", "sdl3")) or lib in {
                "gl", "glx", "opengl", "egl", "vulkan", "glfw", "glfw3", "openal", "alsa", "asound",
                "pulse", "pulse-simple", "pulseaudio", "pulse_audio", "jack", "glad", "glew", "glut", "glfw3dll", "glu", "drm", "gbm", "portaudio", "miniaudio"}):
            raise ValueError(f"Device dependency in CLI: {target}")
        if mode != "editor" and (target == "keke_editor" or lib.startswith("llvm")):
            raise ValueError("Editor dependency in runtime")
        key = (target, resident)
        if key in visited:
            return
        if reachable is not None:
            reachable.add(target)
        active.add(target)
        for dep in links.get(target, ()):
            visit(dep, resident)
        if spec:
            for service in names(spec.get("requires", [])):
                providers = [name for name, item in modules.items()
                             if name not in excluded and available(item) and service in item.get("provides", {})
                             and (mode == "editor" or item["kind"] != "editor")]
                if len(providers) != 1:
                    raise ValueError(f"{target} needs one provider of {service}, got {providers}")
                visit(providers[0], True)
            if resident:
                ordered.append(target)
        active.remove(target)
        visited.add(key)

    if modules.get(game, {}).get("kind") != "gameplay":
        raise ValueError(f"Missing gameplay target {game}")
    if host:
        visit(host, True)
    for root in names(roots):
        if root not in modules:
            raise ValueError(f"Missing module {root}")
        visit(root, True)
    visit(game, False)
    published = set()
    for name in ordered:
        for service in modules[name].get("provides", {}):
            if service in published:
                raise ValueError(f"Duplicate service {service}")
            published.add(service)
    return ordered


def header(game, ordered, modules, scene, editor=False):
    includes = {"keke_module/module.hpp"}
    if editor:
        includes.add("keke_editor/extension.hpp")
    for target in ordered:
        includes.update(modules[target].get("provides", {}).values())

    def services(target, key):
        return "{" + ", ".join(f'Interface<{name}>("{name}")'
                               for name in modules[target].get(key, [])) + "}"

    lines = ["#pragma once", *(f"#include <{h}>" for h in sorted(includes)), "namespace keke {"]
    for name in ordered:
        kind = "EditorExtension" if modules[name]["kind"] == "editor" else "Module"
        lines.append(f"std::unique_ptr<{kind}> Make_{name}();")
    lines.append(f'inline constexpr auto ProjectScene = {json.dumps(str(scene))};')
    params = "EditorExtensions& extensions" if editor else ""
    lines.append(f'inline constexpr auto GameplayTarget = "{game}";')
    lines += [f'extern "C" GameModule* Make_{game}();',
              f"inline Composition Project({params}) {{", "return {{"]
    for name in ordered:
        factory = f"Make_{name}"
        if modules[name]["kind"] == "editor":
            factory = f"extensions.Bind({factory})"
        lines.append(f'{{{factory}, {services(name, "provides")}, {services(name, "requires")}}},')
    lines += [f'}}, [] {{return std::unique_ptr<GameModule>(Make_{game}());}}, {services(game, "requires")}}};', "}", "}"]
    return "\n".join(lines) + "\n"


def configure(inventory):
    output = inventory.parent
    targets, links, modules = {}, {}, {}
    for line in inventory.read_text().splitlines():
        target, kind, directory, deps = line.split("\t", 3)
        root = Path(directory)
        targets[target] = (root, kind)
        links[target] = list(dict.fromkeys(filter(None, deps.split(";"))))
        if kind == "LOCAL_IMPORT":
            links[target] = ["LOCAL_IMPORT:" + target]
            continue
        if kind == "IMPORTED":
            continue
        path = root / f"{target}.keke.json"
        if not path.exists() or path.name == "game.keke.json":
            continue
        spec = read(path)
        if kind != "STATIC_LIBRARY" or spec.get("target") != identifier(target):
            raise ValueError(f"Expected static target {target} in {path}")
        if spec.get("kind") not in ("resident", "gameplay", "editor"):
            raise ValueError(f"Invalid kind in {path}")
        if "modes" in spec and not set(names(spec["modes"])) <= MODES:
            raise ValueError(f"Invalid modes in {path}")
        provides = spec.get("provides", {})
        if not isinstance(provides, dict) or (provides and spec["kind"] == "gameplay"):
            raise ValueError(f"Invalid services in {path}")
        for interface in [*provides, *names(spec.get("requires", []))]:
            if not re.fullmatch(r"[a-zA-Z_]\w*(?:::[a-zA-Z_]\w*)+", interface):
                raise ValueError(f"Invalid service {interface}")
        for include in provides.values():
            if not isinstance(include, str) or not re.fullmatch(r"[\w./-]+", include):
                raise ValueError(f"Invalid interface header {include}")
        modules[target] = spec

    commands = []
    for host, (folder, kind) in targets.items():
        slug, _, mode = host.rpartition("_")
        if kind != "EXECUTABLE" or mode not in MODES:
            continue
        manifest = next((p / "game.keke.json" for p in (folder, *folder.parents)
                         if (p / "game.keke.json").is_file()), None)
        if not manifest:
            if slug in modules:
                raise ValueError(f"Missing game.keke.json for {host}")
            continue
        commands.append(f'set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "{manifest}")')
        project = read(manifest)
        if project.get("version") == 1:
            raise ValueError(f"Migrate {manifest} to version 2. See documentation/migration.md")
        if project.get("version") != 2 or identifier(project["game"]) != slug:
            raise ValueError(f"Invalid game in {manifest} for {host}")
        if Path(project["scene"]).is_absolute():
            raise ValueError(f"Expected relative scene in {manifest}")
        scene = (manifest.parent / project["scene"]).resolve()
        if not scene.is_file():
            raise ValueError(f"Missing scene {scene}")
        excluded = names(project["editorModules"])
        for name in excluded:
            if name not in modules or modules[name]["kind"] == "gameplay":
                raise ValueError(f"Invalid editor module {name}")
        roots = names(project["modules"])
        game = identifier(project.get("gameplay", slug))
        if mode == "editor":
            extension = slug + "_editor_extension"
            if modules.get(extension, {}).get("kind") != "editor":
                raise ValueError(f"Missing editor extension {extension}")
            roots = list(dict.fromkeys([*roots, extension, *excluded]))
            excluded = []
            commands.append(f"add_custom_target({slug}_dev DEPENDS {slug}_player {host})")
        reachable = set()
        ordered = resolve(game, roots, mode, modules, links, host, excluded, reachable)
        directory = output / host
        directory.mkdir(exist_ok=True)
        path = directory / "keke_project.hpp"
        source = header(game, ordered, modules, scene if mode == "cli" else "", mode == "editor")
        if mode == "editor":
            inputs = set()
            for target in reachable.intersection(targets):
                folder, kind = targets[target]
                if kind in ("IMPORTED", "LOCAL_IMPORT"):
                    continue
                # Multi-target YAE modules share a single manifest in the source directory.
                inputs.update(folder.glob("*.module.json"))
                if target in modules:
                    inputs.add(folder / f"{target}.keke.json")
            for descriptor in sorted(inputs):
                commands.append(f'set_property(TARGET {host} APPEND PROPERTY KEKE_RELOAD_INPUTS "{descriptor}")')
        if not path.exists() or path.read_text() != source:
            path.write_text(source)
        commands += [f'target_include_directories({host} PRIVATE "{directory}")',
                     f'target_link_libraries({host} PRIVATE {" ".join([game, *ordered])})']
    (output / "projects.cmake").write_text("\n".join(commands) + "\n")


if __name__ == "__main__":
    try:
        configure(Path(sys.argv[1]))
    except (OSError, KeyError, TypeError, ValueError) as exc:
        sys.exit(f"Cannot configure Keke projects: {exc}")
