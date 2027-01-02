#!/usr/bin/env python3
"""Create an independent YAE project using Keke's game hosts."""

import argparse
import json
import re
import shutil
import tempfile
import uuid
from pathlib import Path

ENGINE = Path(__file__).resolve().parents[1]
HOSTS = {"cli": "keke_cli", "editor": "keke_editor", "player": "keke_app"}
BOX = "            frame.boxes.push_back(SceneMesh(pose, {.kind = VisualKind::Mesh, .scale = {.5f, .5f, .5f}, .rotation = angle, .tint = color}));"
DRAW = {
    "2d": "            frame.sprites.push_back(SceneSprite(pose, {.kind = VisualKind::Sprite, .scale = {.5f, .5f, 1}, .rotation = -angle, .tint = color}));",
    "3d": BOX,
    "hybrid": BOX + """
            V2 marker{1100.f + pose.position.x() * 12.f, 600.f - pose.position.y() * 12.f};
            frame.sprites.push_back({.center = marker, .size = {8.f, 8.f}, .color = color});""",
}


def write_json(path, data):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(data, indent=4) + "\n", encoding="utf-8")


def module(root, target, dependencies, source, *, kind=None):
    folder = root / "modules" / target
    private = folder / "code/private"
    private.mkdir(parents=True)
    library = kind is not None
    config = {
        "ModuleType": "Library" if library else "Executable",
        "Dependencies": {"Public": dependencies if library else [], "Private": [] if library else dependencies},
    }
    if kind:
        write_json(folder / f"{target}.keke.json", {"kind": kind, "target": target})
    if kind == "gameplay":
        config["CopyDirectoriesAfterBuild"] = ["content"]
    write_json(folder / f"{target}.module.json", config)
    (private / ("game.cpp" if library else "main.cpp")).write_text(source)
    style = ENGINE / "modules/engine/keke_game"
    shutil.copyfile(style / ".clang-format", folder / ".clang-format")
    policy = (style / ".clang-tidy").read_text().replace("keke_game", target)
    (folder / ".clang-tidy").write_text(policy)


def copy_skills(root, name, scene):
    lines = [
        "# Game project",
        "",
        "## Mandatory reading",
        "",
        "Run commands from the project root. Save changes in the source scene, outside ../build/bin/content.",
        "Follow README.md for first-time workspace setup. Keep yae.lock.json under version control.",
        "Set these shell variables before using the skills.",
        "",
        "```sh",
        f"SLUG={name}",
        f"GAME=../build/bin/{name}_cli",
        f"SCENE={scene}",
        "SCENARIO=tests/scenarios/smoke.json",
        "```",
        "",
        "## Context-dependent reading",
        "",
    ]
    for skill in sorted((ENGINE / ".agents/skills").glob("keke-*")):
        if skill.name in {"keke-create-game", "keke-engine-module"}:
            continue
        relative = Path(".agents/skills") / skill.name
        shutil.copytree(skill, root / relative)
        lines.append(f"- [{skill.name}]({relative}/SKILL.md)")
    lines.extend(["", "## Reference material", "", "[Build and play](README.md)"])
    (root / "AGENTS.md").write_text("\n".join(lines) + "\n")


def populate(root, name, template):
    targets = {role: f"{name}_{role}" for role in HOSTS}
    gameplay = f"{name}_gameplay"
    schema = f"{name}_schema"
    extension = f"{name}_editor_extension"
    scene = Path("modules") / gameplay / "content" / name / "scene.json"
    rendering = scene.with_name("rendering.json")
    title = name.replace("_", " ").title()
    write_json(root / "yae_project.json", {
        "name": name,
        "cpp": {"standard": "23"},
        "default_configuration": {
            "build_dir": "build",
            "build_targets": list(targets.values()),
            "run_target": targets["player"],
            "yae-toolchain": {"compiler": "clang", "linker": "ld"},
        },
    })
    write_json(root / f"{name}.package.json", {
        "modules_dir": "modules",
        "dependencies": {"packages": [{
            "link": "https://github.com/Sunday111/keke main",
            "packages": ["keke"],
        }]},
    })
    write_json(root / "game.keke.json", {
        "version": 2, "game": name, "gameplay": gameplay, "modules": [schema], "editorModules": [],
        "id": str(uuid.uuid4()), "name": title,
        "scene": str(scene), "rendering": str(rendering), "template": template, "targets": targets,
    })
    cpp = (ENGINE / "templates/game.cpp.in").read_text().replace("@DRAW@", DRAW[template])
    flat = template == "2d"
    cpp = cpp.replace("@VISUAL_POSITION@", "V3{Position(*found->second), 0.f}" if flat else "Position(*found->second)")
    cpp = cpp.replace("@TRANSFORM@", "Transform2D" if flat else "Transform3D")
    cpp = cpp.replace("@VECTOR@", "V2" if flat else "V3")
    cpp = cpp.replace("@VELOCITY@", "V2{x, y}" if flat else "V3{x, y, 0}")
    def expand(text):
        for key, value in (("GAMEPLAY", gameplay), ("SCHEMA", schema), ("EXTENSION", extension)):
            text = text.replace(f"@{key}@", value)
        for key in ("TYPE_GUID", "SPINNER_GUID", "MODULE_GUID"):
            text = text.replace(f"@{key}@", str(uuid.uuid4()).upper())
        return text

    templates = ENGINE / "templates"
    module(root, gameplay, ["keke_world", "keke_module", schema], expand(cpp), kind="gameplay")
    module(root, schema, ["keke_module"], expand((templates / "schema.cpp.in").read_text()), kind="resident")
    public = root / "modules" / schema / "code/public" / schema
    public.mkdir(parents=True)
    shutil.copyfile(templates / "schema.hpp.in", public / "schema.hpp")
    module(root, extension, ["keke_editor"], expand((templates / "extension.cpp.in").read_text()), kind="editor")
    for role, host in HOSTS.items():
        source = (templates / f"{role}.cpp.in").read_text().replace("@GAME@", name)
        module(root, targets[role], [host, "keke_module"], source)

    write_json(root / rendering, {"version": 1, "backend": "auto", "features": {}})
    write_json(root / scene, {
        "name": title,
        "objects": [
            {"id": "board", "name": "Board"},
            {"id": "player", "name": "Player", "parent": "board", "position": [0, 0, 0], "speed": 3},
            {
                "id": "goal", "name": "Beacon", "parent": "board", "position": [3, 0, 0],
                "components": {"spinner": {"version": 1, "type": "spinner", "fields": {"angular_speed": 1.5}}},
            },
        ],
    })
    write_json(root / "tests/scenarios/smoke.json", {
        "version": 1, "ticks": 60, "seed": 7,
        "inputs": [{"tick": 1, "keys": ["D"]}],
        "checks": [{"tick": 30, "outcome": "running", "score": 0}],
        "expect": {"outcome": "won", "score": 1},
    })
    (root / ".gitignore").write_text("build/\n.cache/\n.keke/\nyae.log\nlocal-config.json\n")
    copy_skills(root, name, scene)
    (root / "tools").mkdir()
    shutil.copyfile(ENGINE / "tools/package.py", root / "tools/package.py")
    (root / "README.md").write_text(f"""# {title}

Move with WASD to reach the gold beacon. The gameplay component lives in
`modules/{gameplay}/code/private/game.cpp`. Edit Player speed in the scene inspector.\nThe Beacon child has a Spinner component with an editable angular speed in radians per second.

Install YAE and the Keke build prerequisites. From this project directory, initialise
the parent workspace once if it does not already have `yae_workspace.json`.

```sh
yae workspace create .. --project_dir .
```

If the parent is a compatible workspace without the engine as a member, run `yae workspace add .`
from this new directory instead of creating a workspace.

Run `yae lock` once for a new project to pin the dependencies in `yae.lock.json`.
Use the committed lockfile for subsequent builds.

```sh
yae lock
```

Build and run from this directory.

```sh
yae build {name}_dev {name}_cli
yae run {name}_cli -- validate --project {scene} --json
yae run {name}_cli -- scenario run tests/scenarios/smoke.json --project {scene}
../build/bin/{name}_editor
../build/bin/{name}_player --manifest game.keke.json
```

The resident module `{schema}` owns Spinner settings and validation. Rebuild and restart after editing it.
For optional Linux gameplay reload install LLVM development files and GNU binutils, run
`yae configure -- -DKEKE_HOT_RELOAD=ON` and rebuild the development target.
Use `{extension}` for editor panels. The player needs staged content and any third-party runtime libraries.

The editor reads the default scene from `game.keke.json` at launch. Its `scene` path is relative to the manifest. Use `--project FILE` to override it for one launch.

Save edits to `{scene}`. The editor's Project Settings panel saves rendering preferences
to `{rendering}`. Rebuild to stage these files for the standalone player.
Commit `yae.lock.json` and the generated CMake files alongside the YAE manifests.
""")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("name", help="lowercase YAE package name")
    parser.add_argument("--output", type=Path, help="project directory, defaults to NAME")
    parser.add_argument("--template", choices=DRAW, default="2d")
    args = parser.parse_args()
    if not re.fullmatch(r"[a-z][a-z0-9]*(?:_[a-z0-9]+)*", args.name):
        parser.error("use a lowercase snake_case name starting with a letter")
    if args.name == "keke" or args.name.startswith("keke_"):
        parser.error("keke and keke_* are reserved for engine targets")

    target = args.output or Path(args.name)
    if target.is_symlink() or target.resolve().is_relative_to(ENGINE):
        parser.error("choose an independent project directory outside the engine checkout")
    if target.exists() and (not target.is_dir() or any(target.iterdir())):
        parser.error(f"destination is not an empty directory: {target}")
    try:
        target.parent.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(dir=target.parent, prefix=".keke-") as directory:
            project = Path(directory) / args.name
            populate(project, args.name, args.template)
            project.rename(target)
    except OSError as error:
        parser.error(str(error))
    print(f"Created {target.resolve()}. See README.md for build and test commands.")


if __name__ == "__main__":
    main()
