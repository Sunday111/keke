#!/usr/bin/env python3
"""Build or verify a relocatable Keke Linux player from a trusted local build."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile


def files(root, *, exclude_cache=False):
    if root.is_symlink() or not root.is_dir():
        raise ValueError(f"Expected a directory: {root}")
    for path in sorted(root.rglob("*")):
        if exclude_cache and path.name in {".keke-move.pending", ".keke-move.committed"}:
            raise ValueError(f"Unfinished asset move at {path}. Open the source catalogue before packaging.")
        if exclude_cache and re.fullmatch(r"\.import-[0-9a-f-]{36}|\.keke-save-[A-Za-z0-9]{6}", path.name):
            continue
        if exclude_cache and ".keke" in path.relative_to(root).parts:
            continue
        if path.is_symlink() or not (path.is_file() or path.is_dir()):
            raise ValueError(f"Unexpected link or special file: {path}")
        if path.is_file():
            yield path


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def inventory(root):
    entries = {}
    names = set()
    for path in files(root):
        relative = path.relative_to(root).as_posix()
        if relative == "manifest.json":
            continue
        if relative.casefold() in names:
            raise ValueError(f"Case collision: {relative}")
        names.add(relative.casefold())
        entries[relative] = digest(path)
    return entries


def dynamic(path):
    report = subprocess.check_output(["readelf", "-d", path], text=True, env=dict(os.environ, LC_ALL="C"))
    needed = re.findall(r"\(NEEDED\).*?\[(.*?)\]", report)
    runpath = re.search(r"\(RUNPATH\).*?\[(.*?)\]", report)
    if not needed or not runpath:
        raise ValueError(f"Expected a dynamically linked Linux player with RUNPATH: {path}")
    return needed, runpath[1]


def install_runtime(player, root, work):
    needed, runpath = dynamic(player)
    compiler = next((name for name in needed if re.fullmatch(r"libslang-compiler\.so[.0-9]*", name)), None)
    if not compiler:
        raise ValueError("Player does not reference a versioned Slang compiler")
    library = next((Path(d) / compiler for d in runpath.split(":") if (Path(d) / compiler).is_file()), None)
    if not library:
        raise ValueError(f"Cannot find {compiler} in {runpath}")
    (player.parent / "lib").mkdir()
    shutil.copy2(library, player.parent / "lib" / compiler)
    slang = library.parent.parent
    notices = root / "licenses" / "slang"
    shutil.copytree(slang / "LICENSES", notices / "LICENSES")
    shutil.copy2(slang / "LICENSE", notices)
    script = work / "relocate.cmake"
    script.write_text('file(RPATH_CHANGE FILE "$ENV{PLAYER}" OLD_RPATH "$ENV{OLD}" NEW_RPATH "$ORIGIN/lib")\n')
    subprocess.run(["cmake", "-P", script], env=dict(os.environ, PLAYER=str(player), OLD=runpath), check=True)
    if dynamic(player)[1] != "$ORIGIN/lib":
        raise ValueError("Failed to relocate player RUNPATH")
    return sorted(set(needed + dynamic(library)[0]) - {compiler})


def built_backends(build, player):
    path = build / "klvk-backends.txt"
    if not path.is_file():
        raise ValueError("Missing klvk-backends.txt. Reconfigure and rebuild the player.")
    backends = set(path.read_text().splitlines())
    if not backends or not backends <= {"vulkan", "opengl"}:
        raise ValueError(f"Invalid graphics backend list in {path}")
    # Other games may still have binaries from a previous configuration.
    actual = subprocess.check_output([player, "--built-apis"], text=True, timeout=20)
    if set(json.loads(actual)) != backends:
        raise ValueError(f"Graphics configuration changed. Rebuild {player.name} before packaging.")
    return backends


def graphics_loaders(backends):
    # Graphics loaders are opened on demand, so readelf cannot list them.
    loaders = {}
    if "vulkan" in backends:
        loaders["vulkan"] = "libvulkan.so.1"
    if "opengl" in backends:
        loaders["opengl_offscreen"] = "libEGL.so.1"
        loaders["opengl_windowed"] = ["libGL.so.1", "libEGL.so.1"]
    return loaders


def install_notices(build, root):
    mapping = build / "yae-repositories.json"
    if not mapping.is_file():
        raise ValueError(f"Missing {mapping}. Run yae configure and rebuild the player.")
    repositories = json.loads(mapping.read_text(encoding="utf-8"))
    if not isinstance(repositories, dict) or not repositories:
        raise ValueError(f"Expected a non-empty repository map in {mapping}")
    for name, location in sorted(repositories.items()):
        # A logical repository name becomes a relative path in the package.
        parts = name.split("/")
        if len(parts) != 3 or any(part in ("", ".", "..") for part in parts) or "\\" in name or "\0" in name:
            raise ValueError(f"Invalid repository name in {mapping}: {name!r}")
        if not isinstance(location, str) or not Path(location).is_absolute():
            raise ValueError(f"Expected an absolute checkout path for {name} in {mapping}")
        checkout = Path(location)
        target = root / "licenses" / name
        for path in checkout.iterdir():
            if path.is_file() and path.stem.upper() in {"LICENSE", "COPYING", "NOTICE"}:
                target.mkdir(parents=True, exist_ok=True)
                shutil.copy2(path, target)
        if (checkout / "docs/FTL.TXT").is_file():
            target.mkdir(parents=True, exist_ok=True)
            shutil.copy2(checkout / "docs/FTL.TXT", target)


def install_content(build, root, slug):
    plan = (build / ".yae-staging/active-manifests.txt").read_text().splitlines()
    if not plan or plan[0] != "YAE-STAGING-PLAN\t1":
        raise ValueError("Unsupported YAE content staging plan")
    owners = [Path(line.split("\t", 1)[1]) for line in plan if line.startswith("source\t")]
    game_roots = [path / slug for path in owners if (path / slug / "scene.json").is_file()]
    if len(game_roots) != 1:
        raise ValueError(f"Expected one content directory containing {slug}/scene.json")
    required = [
        "fonts/JetBrainsMonoNerdFontMono-Regular.ttf", "fonts/JetBrainsMono.LICENSE",
        "kiki/style.json", "shaders/kiki/quad.vert.slang", "shaders/kiki/quad.frag.slang",
        "shaders/keke/scene.vert.slang", "shaders/keke/scene.frag.slang",
    ]
    required.extend(
        path.relative_to(game_roots[0].parent).as_posix()
        for path in files(game_roots[0], exclude_cache=True)
    )
    for relative in required:
        staged = build / "bin/content" / relative
        sources = [path / relative for path in owners if (path / relative).is_file()]
        if len(sources) != 1 or sources[0].is_symlink() or digest(staged) != digest(sources[0]):
            raise ValueError(f"Stale or ambiguous asset {relative}. Rebuild {slug}_player.")
        destination = root / "content" / relative
        destination.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(staged, destination)


def launcher(root, slug):
    version = hashlib.sha256(json.dumps(inventory(root), sort_keys=True).encode()).hexdigest()
    path = root / slug
    path.write_text(f"""#!/bin/sh
set -eu
umask 077
base=$(dirname "$(readlink -f -- "$0")")
cache="${{XDG_CACHE_HOME:-$HOME/.cache}}/keke/{slug}"
run="$cache/{version}"
if [ ! -d "$run" ]; then
    mkdir -p -- "$cache"
    stage=$(mktemp -d "$cache/.stage-XXXXXXXX")
    cp -R -- "$base/bin/." "$stage/"
    chmod u+rwx "$stage"
    if ! mv -T -- "$stage" "$run"; then
        test -d "$run"
        chmod -R u+w "$stage"
        rm -rf -- "$stage"
    fi
fi
exec "$run/{slug}_player" "$@"
""")
    path.chmod(0o755)


def verify(root):
    manifest = json.loads((root / "manifest.json").read_text())
    if not isinstance(manifest, dict) or manifest.get("version") != 1:
        raise ValueError("Unsupported package manifest version")
    expected = manifest["files"]
    if not isinstance(expected, dict):
        raise ValueError("Invalid package inventory")
    actual = inventory(root)
    for name in sorted(set(expected) | set(actual)):
        if expected.get(name) != actual.get(name):
            raise ValueError(f"Missing, unexpected or changed file: {name}")
    slug = manifest["entrypoint"]
    if not isinstance(slug, str) or not re.fullmatch(r"[a-z][a-z0-9_]*", slug) or not os.access(root / slug, os.X_OK):
        raise ValueError("Invalid package entrypoint")
    if "rendering" in manifest:
        rendering = f"bin/content/{slug}/rendering.json"
        if manifest["rendering"] != rendering or rendering not in actual:
            raise ValueError("Invalid packaged rendering settings path")
    player = root / "bin" / f"{slug}_player"
    if not os.access(player, os.X_OK) or dynamic(player)[1] != "$ORIGIN/lib":
        raise ValueError("Invalid packaged player")


def package(slug, build, destination):
    if not re.fullmatch(r"[a-z][a-z0-9_]*", slug):
        raise ValueError("Expected a game name in snake_case")
    if destination.exists() or destination.is_symlink():
        raise ValueError(f"Output already exists: {destination}")
    destination.parent.mkdir(parents=True, exist_ok=True)
    source = build / "bin"
    backends = built_backends(build, source / f"{slug}_player")
    with tempfile.TemporaryDirectory(dir=destination.parent) as temporary:
        work = Path(temporary)
        root = work / "package"
        payload = root / "bin"
        payload.mkdir(parents=True)
        player = payload / f"{slug}_player"
        shutil.copy2(source / player.name, player)
        install_content(build, payload, slug)
        scene = payload / "content" / slug / "scene.json"
        rendering = scene.with_name("rendering.json")
        if rendering.is_file():
            settings = json.loads(rendering.read_text(encoding="utf-8-sig"))
            if not isinstance(settings, dict):
                raise ValueError("Expected an object in rendering.json")
            requested = settings.get("backend", "auto")
            if not isinstance(requested, str) or (requested != "auto" and requested not in backends):
                raise ValueError(f"rendering.json requests {requested}, but this player includes {sorted(backends)}")
        cli = source / f"{slug}_cli"
        subprocess.run([cli, "validate", "--project", scene], check=True)
        subprocess.run([cli, "asset", "validate", "--project", scene], check=True)
        needed = install_runtime(player, root, work)
        install_notices(build, root)
        launcher(root, slug)
        manifest = dict(version=1, target="linux-x86_64", entrypoint=slug, host_libraries=needed,
                        scene=scene.relative_to(root).as_posix(), files=inventory(root))
        manifest["graphics_loaders"] = graphics_loaders(backends)
        if rendering.is_file():
            manifest["rendering"] = rendering.relative_to(root).as_posix()
        (root / "manifest.json").write_text(json.dumps(manifest, indent=2, sort_keys=True) + "\n")
        verify(root)
        subprocess.run([root / slug, "--help"], cwd=work, env={"PATH": os.defpath, "HOME": str(work)},
                       check=True, stdout=subprocess.DEVNULL)
        root.rename(destination)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("game", nargs="?")
    parser.add_argument("--build", type=Path, default=Path(__file__).resolve().parents[2] / "build")
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--output", type=Path)
    mode.add_argument("--verify", type=Path)
    args = parser.parse_args()
    if bool(args.game) != bool(args.output):
        parser.error("Use GAME --output DIR or --verify DIR")
    try:
        if args.verify:
            verify(args.verify)
        else:
            package(args.game, args.build.resolve(), args.output.absolute())
    except (OSError, ValueError, KeyError, subprocess.SubprocessError) as error:
        parser.exit(1, f"Package failed: {error}\n")


if __name__ == "__main__":
    main()
