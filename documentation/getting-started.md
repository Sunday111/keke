# Getting started

The desktop build targets Linux x86-64. Install [YAE](https://github.com/Sunday111/yae), uv, a recent Clang with C++23 explicit object parameters, CMake, Ninja and Python 3.12+. Install the Wayland and X11 development packages for GLFW, pkg-config and the FFmpeg development libraries. Both rendering APIs are enabled by default. OpenGL builds need OpenGL development headers. YAE fetches the Vulkan headers for Vulkan builds. See [backend selection](visuals.md#graphics-settings) to build with just one API. See the [Linux build](../.github/workflows/tests.yml) for the package list.

## Workspace setup

Place the Keke checkout in a dedicated parent directory. If the parent already contains `yae_workspace.json`, run `yae workspace add .` from the checkout unless it is already registered. Otherwise run this once from the Keke checkout.

```sh
yae workspace create .. --project_dir .
```

Build Keke with its committed `yae.lock.json`. Run `yae lock` when setting up a new project or deliberately changing dependency pins. Review changes to the lockfile alongside the project manifests and generated CMake files.

## Start with Drift Orchard

From the engine root, build the separate player first so **Run** can find it beside the editor.

```sh
yae build keke_drift_orchard_example_player
yae run keke_drift_orchard_example_editor
```

Select an object in **Hierarchy**, change its position in **Inspector**, then press **F5**. Play takes a snapshot including unsaved changes. **F6** pauses or resumes, **F7** advances one tick while paused and **F8** stops. The authored state survives Stop. **Run** launches a separate player process. Use trusted native code in either mode.

Use the wheel to zoom, middle-drag to pan, right-drag to orbit in 3D, **F** to focus and **Home** to reset the camera. Use **Content** to assign an image or OBJ to a selected object. Save with **Ctrl+S**, undo with **Ctrl+Z** and redo with **Ctrl+Y**. If you cancel a window close with unsaved work, use **Ctrl+Q** to request it again.

The editor selects one object at a time. A Play snapshot excludes external files and binaries. Edit source content in [development/examples](../development/examples). The build may replace staged files under `../build/bin/content`.

## Editor layout

Open **Diagnostics** beside **Profiler** in the bottom dock for klvk CPU recording and Speedscope export. Drag the tab into the centre to float it. Drag its title bar to move it, or drag the tab back to a dock. **Reset layout** restores the default positions. Scripted runs omit the panel unless `show_diagnostic_window` is enabled.

See [example games](examples.md) for controls, editor styles and custom panels.

## Choose a renderer

Use **Project Settings** → **Rendering** to inspect the current device and save a project preference. See [graphics settings and recovery](visuals.md#graphics-settings) for backend selection, feature policies and restart options.

To inspect a device or try a specific API for one launch, use the player built above.

```sh
../build/bin/keke_drift_orchard_example_player --klvk graphics --json
../build/bin/keke_drift_orchard_example_player --klvk run --api opengl
```

An explicit API requires a compatible device for that API. Use `--api auto` to restore automatic selection for one launch.

## Work without a window

```sh
yae build keke_drift_orchard_example_cli
../build/bin/keke_drift_orchard_example_cli --help
../build/bin/keke_drift_orchard_example_cli scenario run development/examples/keke_drift_orchard_example/tests/win.json --json
```

The CLI reads saved files. Use revision checks when applying changes. [AGENTS.md](../AGENTS.md) indexes the repository skills for authors and agents, including scene editing, testing and visual debugging.

## Create a game

Generate an independent project in a new directory outside this checkout. Choose `2d`, `3d` or `hybrid`. The example creates a fresh workspace for the game. For a compatible workspace without the engine as a member, replace the creation command with `(cd "$workspace" && yae workspace add ./beacon)`.

```sh
workspace="$HOME/games/beacon-workspace"
python3 tools/create_game.py beacon --template hybrid --output "$workspace/beacon"
yae workspace create "$workspace" --project_dir "$workspace/beacon"
cd "$workspace/beacon"
yae lock
yae build beacon_cli
../build/bin/beacon_cli scenario run tests/scenarios/smoke.json --json
```

See [engine modules and simulation](engine.md) to extend the project, or [package a standalone player](packaging.md).
