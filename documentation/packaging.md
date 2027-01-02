# Linux player packages

The player statically links engine and game code. It needs external content, the staged Slang compiler and the system libraries listed in the package manifest. The editor, editor extensions and LLVM are excluded.

Build and package a trusted game from the YAE project root. Save changes in the editor first. The packaging command reads the staged files, checks them against the YAE sources and validates the entry scene with the matching game CLI.

```sh
game=keke_drift_orchard_example
yae build "${game}_cli"
yae build "${game}_player"
work=$(mktemp -d)
python3 tools/package.py "$game" --output "$work/game"
python3 tools/package.py --verify "$work/game"
"$work/game/$game"
```

Choose any [example target prefix](examples.md#targets-and-controls) for `game`. Pass `--build DIR` to select a different YAE build directory. Choose a new output path each time. Reconfigure and rebuild the player after changing [backend build options](visuals.md#graphics-settings). The packager compares the configured APIs in `klvk-backends.txt` with the player’s `--built-apis` output. This catches stale binaries after partial rebuilds without opening a graphics device. It rejects an entry scene whose `rendering.json` explicitly selects an omitted backend. Assembly and a clean-environment `--help` launch run in a temporary sibling directory before publication. Build hosts require Python 3.11 or later, CMake, GNU readelf and the configured YAE dependencies.

YAE writes `yae-repositories.json` in the build directory during configuration. The packager collects licences from those enabled repository checkouts, including any stored outside the workspace. Keep them available until the package is complete. If the map is missing or paths have changed, reconfigure the project in its [workspace](getting-started.md#workspace-setup) and rebuild both hosts. The package uses logical repository names for notice directories and does not ship the local checkout map.

## Distribution

Move the entire output directory, keeping its permissions. Run the top-level launcher. The directory contains the following files.

| Path | Purpose |
| --- | --- |
| `<game>` | Linux launcher |
| `bin/<game>_player` | Native player with a relative `$ORIGIN/lib` runpath |
| `bin/lib/` | The Slang compiler used by this build |
| `bin/content/` | Game content, Kiki defaults, font and required shaders |
| `licenses/` | Slang notices and licence files collected from configured dependencies |
| `manifest.json` | Version, game name, scene, optional rendering settings path, graphics loaders, host dependencies and file digests |

The package includes the game's dedicated `content/<game>/` directory, including alternative scenes and asset sidecars. It excludes `.keke` caches. Packaging runs `asset validate` against the assembled files and rejects missing import metadata, stale entries and invalid assets. Reimport changed sources and rebuild before retrying. Keep development-only data outside this directory. Keep dynamically loaded game assets inside it. The font licence accompanies the font. Review the notices for your build and include your own project and asset licences before distribution.

Target a Linux x86-64 machine with a compatible C++ and system runtime, FFmpeg shared libraries matching the build, a POSIX shell and GNU coreutils. See `host_libraries` in the manifest for direct shared library requirements. The host provides their transitive dependencies. Interactive mode also needs a display.

The player loads graphics libraries at runtime. Check `graphics_loaders` in the manifest and install a compatible driver for the [project settings](visuals.md#graphics-settings). Vulkan uses `libvulkan.so.1`. Desktop OpenGL 4.5 Core uses EGL for offscreen rendering and needs a window-system OpenGL loader for interactive use. Automatic selection considers only the APIs listed in the package manifest. Rebuild after changing the source `rendering.json` so the player sees the new settings. The verification command checks inventory, file digests, launch permissions and player runpath. It cannot establish provenance or graphics compatibility.

The launcher copies the runtime payload once per build into `${XDG_CACHE_HOME:-$HOME/.cache}/keke/<game>/<fingerprint>/`. This lets klvk write its shader cache and UI settings beside the running binary even on a read-only installation. The user cache needs enough space for a second copy and must permit execution. Use an absolute writable `XDG_CACHE_HOME` to override it. Use absolute paths for captures so they do not end up inside that cache.

## Relocation smoke test

After packaging, run this check on a host that supports the requested graphics settings. It uses a fresh cache, an unrelated working directory and a read-only installation.

```sh
mv "$work/game" "$work/Moved game"
chmod -R a-w "$work/Moved game"
(
    cd /
    XDG_CACHE_HOME="$work/cache" "$work/Moved game/$game" --klvk run \
        --presentation offscreen --size 1280x720 --fps 60 --frames 2 \
        --capture "$work/frame.png" --capture-frame 2
)
python3 tools/package.py --verify "$work/Moved game"
```

For a dual-backend package, repeat the launch with `--api vulkan` and `--api opengl` after `--klvk run`, using separate capture paths. Inspect the capture for the intended game and check that the installation still verifies. A stale asset requires rebuilding both hosts. A missing shared object requires a matching host runtime. For a missing scene or shader, check the manifest and rebuild from source.
