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

The editor selects one object at a time. A Play snapshot excludes external files and binaries. Edit source content in [modules/games](../modules/games). The build may replace staged files under `../build/bin/content`.

## Default editor scene

Each editor is built with the path to its game's `game.keke.json`. At launch it
reads the `scene` field relative to that manifest, independently of the working
directory. For [Switchyard](../modules/games/switchyard/game.keke.json), set
`scene` to `gameplay/content/keke_switchyard_example/reversal.json` to open
Reversal Point by default. Changing the field takes effect at the next launch
without rebuilding. Use `--project FILE` for a one-off override.

## Reload gameplay C++

Hot reload is optional. Use Linux x86-64, Ninja and an LLVM development installation
with GNU binutils (`ld.bfd`), the shared LLVM library and its CMake package (tested with LLVM 23).
From the Keke checkout, configure once and launch the editor.

```sh
yae configure -- -DKEKE_HOT_RELOAD=ON
yae run keke_switchyard_example_editor
```

Save a gameplay source file such as
`modules/games/switchyard/gameplay/code/private/draw.cpp`. The editor watches
the gameplay module recursively for `.cpp` and `.hpp` files. You can add, edit,
rename or remove files, including files in new subdirectories. CMake updates the
gameplay target when its source list changes. The toolbar shows
**Reload pending** until 500 ms after the last detected edit, then **Building C++...**
while Ninja rebuilds affected objects and LLVM links the whole game in memory.
Saving again during a build discards its result and queues one fresh build.
Automatic builds wait for the standalone player to exit and prefab conflicts to
be resolved. **Reload C++** remains available for manual retries when idle.
Keep the build directory and source checkout available.

Preview refreshes from the unsaved draft. The scene **Reload** button still
reads the saved scene. For Play, click the policy beside **Reload C++** while
idle. The choice applies to automatic and manual gameplay reloads.

- **Restart** (default) starts at tick zero with the current draft and seed.
- **Use Replay** runs the changed code from the original Play scene and seed
  with the inputs recorded through the last completed tick. Changed rules can
  change earlier outcomes. Check the [replay assumptions](modules.md#replay-during-play)
  before enabling it.

Both policies keep the pause setting. Play continues during compilation. During
replay, all views hold the last frame while the toolbar shows progress. **Cancel**
keeps the old game. **Stop** returns to Preview. Once replay finishes, a paused
game shows the new frame immediately and **Step** advances one tick. If replay
is unavailable, **Reload and Restart** applies to just one reload.

Failed builds, missing symbols and rejected game construction leave the previous
game active. See the launching terminal for diagnostics. Only load trusted code.
A native crash can terminate the editor. Game-owned threads and callbacks must
finish before their game is destroyed. Keep persistent state in the game instance.

Rebuild and restart for engine, editor, registered schema or panel changes,
including helpers used by panels. Ninja dependency timestamps guard shared
headers and resident objects. They cannot detect changed authoring logic inside
a gameplay-only file. Call new code from gameplay explicitly. An unreferenced
object file may never run its global initialisers. Use YAE to regenerate the
committed CMake files after changing the source list. The CLI and standalone
player require their own rebuilds.

Run `python3 tools/test_hot_reload.py` from the Keke checkout to test source
discovery and removal with a small Ninja build.
To disable hot reload, run `yae configure -- -DKEKE_HOT_RELOAD=OFF` and rebuild.

## Editor layout

**Viewport** starts in **Scene**. Select **Game** to see the draft through the game camera. Use **Add Viewport** to open another view beside it. Each view has its own resolution and Scene camera. **Fit** follows the panel’s available pixels. **720p** and **1080p** set a fixed render size and scale the image proportionally.

The editor filters fixed-resolution images as it shrinks them. Fine lines may look fainter than in the render target. Below half size even a full target pixel can disappear. Use **Fit** in small panels for a grid drawn at the available resolution.

All views share one simulation. Play focuses the most recently used visible Game view. If necessary, it reveals your last view and temporarily switches it to Game until Stop. Click a Game image to control it. Click a Scene image to inspect the live geometry with the camera while the simulation keeps running. Draft editing resumes after Stop.

Use **Detach** to move a Scene or Game view into its own native window. **New Game Window** opens another Game view directly, even before Play. Press F5 to play, F6 to pause or resume, F7 to step while paused and F8 to stop from the focused window. The main editor handles save prompts. **Run player** still launches a separate process.

Use **Reattach** in the view or choose its name from **Reattach** in the main toolbar. The system close button also returns a detached view to its dock. It removes an extra window created with **New Game Window** if you have never docked it. The last view always returns to the editor. On restart, all surviving views open docked.

**X** closes a view when there is more than one. The local layout remembers tabs, modes and resolutions. **Reset layout** returns to one view. Panel extensions should avoid the reserved names **Viewport** and **Viewport** followed by a space and a number.

Drag the Viewport tab into the middle to float it. Drag the title bar to move the window or its lower-right corner to resize it. Drop its tab on the top strip of the centre to dock it again. A click through a covering panel or a letterbox bar never starts a gameplay drag.

Open **Diagnostics** beside **Profiler** in the bottom dock for klvk CPU recording and Speedscope export. Drag the tab into the centre to float it. Drag its title bar to move it, or drag the tab back to a dock. **Reset layout** restores the default positions. Scripted runs omit the panel unless `show_diagnostic_window` is enabled.

See [example games](examples.md) for controls, editor styles and custom panels.

## Editor commands

Type `:` in the focused window or click **: Commands** on the main toolbar. Try `:play`, `:pause` and then `:step`. Type the start of a command, use ↑ or ↓ to select a match and Tab to complete it. Press Enter to run it or Escape to cancel. The selected row explains why an unavailable command cannot run. Text fields keep punctuation. Release and press held movement keys again after dismissal.

| Where | Commands |
| --- | --- |
| Either window | `:play` (F5), `:pause` (F6, also resumes), `:step` (F7 while paused), `:stop` (F8) |
| Main window | `:save` (Ctrl+S), `:reload` (scene), `:undo` (Ctrl+Z), `:redo` (Ctrl+Y), `:close` (Ctrl+Q), `:run-player` |
| Main window with gameplay reload enabled | `:reload-code`, `:cancel-replay` |
| Main layout | `:add-view`, `:new-window`, `:reset-layout` |
| Most recently used visible view in the focused window | `:detach`, `:reattach`, `:close-view` |

An editor extension can register commands during `EditorExtension::Configure`. Use a unique lowercase ID with letters, digits, dots, hyphens or underscores. The editor owns the callbacks for its lifetime. An optional `unavailable` callback returns an empty string when enabled or an explanation otherwise. Treat its context as borrowed and keep availability checks free of side effects.

```cpp
editor.RegisterCommand({
    .id = "tools.clear-selection",
    .name = "Clear selection",
    .execute = [](const keke::CommandContext& context) { context.editor.Select({}); },
});
```

The default scope is `CommandScope::Main`. Use `AnyWindow` for shared actions or `View` for commands requiring a live target in `context.view`. Optional default shortcuts accept a letter or function key with or without Ctrl.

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
../build/bin/keke_drift_orchard_example_cli scenario run modules/games/drift_orchard/tests/win.json --json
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
