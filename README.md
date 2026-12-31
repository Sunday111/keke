# Keke

A C++23 game engine for small 2D and 3D games. A game supplies a native gameplay library and an editable scene. Its Kiki editor, player and headless command line all run the same rules.

## Start with Drift Orchard

The desktop build targets Linux x86-64. Install [YAE](https://github.com/Sunday111/yae), uv, a recent Clang with C++23 explicit object parameters, CMake, Ninja and Python 3.12+. The klvk build needs Vulkan and OpenGL development headers, the Wayland and X11 development packages for GLFW, pkg-config and the FFmpeg development libraries. See the [Linux build](.github/workflows/tests.yml) for the package list.

From this directory, build the separate player first so **Run** can find it beside the editor.

```sh
yae build keke_drift_orchard_example_player
yae run keke_drift_orchard_example_editor
```

Select an object in **Hierarchy**, change its position in **Inspector**, then press **F5**. Play takes a snapshot including unsaved changes. **F6** pauses or resumes, **F7** advances one tick while paused and **F8** stops. The authored state survives Stop. **Run** launches a separate player process. Use trusted native code in either mode.

Use the wheel to zoom, middle-drag to pan, right-drag to orbit in 3D, **F** to focus and **Home** to reset the camera. Use **Content** to assign an image or OBJ to a selected object. Save with **Ctrl+S**, undo with **Ctrl+Z** and redo with **Ctrl+Y**. If you cancel a window close with unsaved work, use **Ctrl+Q** to request it again.

| Target prefix | Game | Controls |
| --- | --- | --- |
| `keke_snake_example` | Retro Snake with solo, local duel and CPU rival modes | M mode, G grid, Space start, WASD and arrows, 1–3 palette |
| `keke_twinforge_example` | Shared falling-block board, solo or with a human or AI partner | WASD and E, arrows and Right Ctrl, P pause, R reset |
| `keke_emberwing_example` | Fly through a moonlit mountain pass | Space or click to flap, E pause, R reset |
| `keke_drift_orchard_example` | Gather drifting seeds in a 2D orchard | WASD to steer, Space to reverse polarity, R to replay |
| `keke_lantern_vault_example` | Redirect light through 3D puzzle chambers | WASD to walk, drag to look, E to rotate, R to reset |
| `keke_switchyard_example` | Route trains with a 2D switchboard and 3D railway | Click or use 1–3 to switch, A/D to pan, R to restart |

Open **Diagnostics** beside **Profiler** in the bottom dock for klvk CPU recording and Speedscope export. Drag the tab into the centre to float it. Drag its title bar to move it, or drag the tab back to a dock. **Reset layout** restores the default positions. Scripted runs omit the panel unless `show_diagnostic_window` is enabled.

Run `yae run keke_snake_example_player` or `yae run keke_emberwing_example_player`. Both games support E to pause and R to reset. In a Snake duel, player one uses WASD and player two uses the arrows. See [Snake controls](development/examples/keke_snake_example/content/keke_snake_example/controls.md) and [Emberwing controls](development/examples/keke_emberwing_example/content/keke_emberwing_example/controls.md) for scoring and editable settings.

Run `yae run keke_twinforge_example_player` to build rows together. In Twinforge and Snake, press **M** before starting to choose solo, local multiplayer or a computer in the second seat. Press **Space** to start. See [Twinforge controls](development/examples/keke_twinforge_example/content/keke_twinforge_example/controls.md) for drop keys and scoring.

The editor loads an optional [Kiki style override](development/examples/keke_snake_example/content/keke_snake_example/editor.style.json) beside the scene. The Snake editor uses green phosphor colours. The game draws its own pixel lettering and scanlines through the [arcade drawing helpers](development/keke_example_support/code/public/keke_example_support/canvas.hpp). Change the cabinet's palette and scanlines in the Inspector to compare styles before Play.

Append `_editor`, `_player` or `_cli` to a prefix. Lantern Vault registers a custom light paths panel. The examples live in [development/examples](development/examples). Edit source content there. The build may replace staged files under `build/bin/content`.

## Choose a renderer

The editor and player support Vulkan and desktop OpenGL 4.5 Core in the same executable. Automatic selection tries hardware Vulkan, hardware OpenGL, software Vulkan, then software OpenGL. Use **Project Settings** → **Rendering** to inspect the current device and save a project preference. See [graphics settings and recovery](documentation/visuals.md#graphics-settings) for feature policies and restart options.

To inspect a device or try a specific API for one launch, use the player built above.

```sh
./build/bin/keke_drift_orchard_example_player --klvk graphics --json
./build/bin/keke_drift_orchard_example_player --klvk run --api opengl
```

An explicit API requires a compatible device for that API. Use `--api auto` to restore automatic selection for one launch.

## Work without a window

```sh
yae build keke_drift_orchard_example_cli
./build/bin/keke_drift_orchard_example_cli --help
./build/bin/keke_drift_orchard_example_cli scenario run development/examples/keke_drift_orchard_example/tests/win.json --json
```

The CLI reads saved files. Use revision checks when applying changes. [AGENTS.md](AGENTS.md) indexes the repository skills for authors and agents, including scene editing, testing and visual debugging.

Generate an independent project in a new directory outside this checkout. Choose `2d`, `3d` or `hybrid`. YAE must be able to resolve the engine reference in the generated package.

```sh
python3 tools/create_game.py beacon --template hybrid --output ../beacon
cd ../beacon
yae build beacon_cli
./build/bin/beacon_cli scenario run tests/scenarios/smoke.json --json
```

## Simulation time

Play and the standalone player run at 60 simulation ticks per second. Each frame runs at most five ticks. The Profiler shows the number of whole ticks discarded during the current Play session. Pausing clears pending input and fractional time. Headless scenarios advance exactly the requested number of ticks.

Use [FixedInput](modules/keke_game/code/public/keke_game/fixed_input.hpp) to drive a game from elapsed nanoseconds. Supply key changes in chronological order relative to the frame start. A change exactly on a tick boundary applies to the following tick. A short tap sets both `Pressed` and `Released` while `Down` stays false. The desktop host samples Kiki once per frame. For reproducible gameplay, use [tick-based scenarios](.agents/skills/keke-game-testing/SKILL.md).

## Module boundaries

All engine libraries live directly under [modules](modules) in the `keke` package. Game code links the individual targets it uses. See the [package migration guide](documentation/migration.md) for existing games.

| Library group | Responsibility |
| --- | --- |
| [Transforms](modules/keke_transform) | Shared pose composition and inverse transforms for scene authoring and runtime hierarchies |
| [Simulation](modules/keke_world) | Game objects, typed components, game contracts, optional spatial queries and OBJ import |
| [Authoring](modules/keke_scene) | Scenes, prefab resolution, asset checks, CPU image decoding through klvk_image and CLI tools |
| [Graphics and UI](modules/keke_app) | keke_klvk renderer, keke_app host and keke_editor panels |
| [keke_dev](development) | Sample games, executables, tests and benchmarks |

A [World](modules/keke_world/code/public/keke_world/world.hpp) owns a hierarchy of game objects. Objects own components. Use handles across lifetime changes and defer structural edits during updates. Preview prepares a world without starting gameplay. The [game interface](modules/keke_game/code/public/keke_game/game.hpp) keeps simulation independent of the graphics API. A consumer can link just `keke_world`.

See the [scene schema](documentation/schema.md), [visual authoring guide](documentation/visuals.md), [asset migration and recovery](documentation/assets.md), [Linux packaging instructions](documentation/packaging.md) and [performance guide](documentation/performance.md).

## Checks

The default YAE targets are small CPU checks. For the full quick suite, build the targets in the [workflow](.github/workflows/tests.yml) and run from the engine root.

```sh
for suite in world input scene spatial editor assets import render; do
    ./build/bin/keke_${suite}_tests || exit 1
done
python3 tools/test_create_game.py
python3 tools/test_cli.py
python3 tools/test_desktop.py
```

The render and desktop checks work offscreen with Mesa Lavapipe for Vulkan or llvmpipe for OpenGL. Pass `--api vulkan` or `--api opengl` to `keke_render_tests` and `tools/test_desktop.py` to test each backend explicitly. Longer runs are opt-in with `python3 tools/test_desktop.py --cycles 100` and `yae run keke_soak_tests -- --cycles 100`.

## Current limits

The editor supports edge docking, tabs, floating panels and single selection. Child visuals inherit position, rotation, scale and enabled state. Individual structural changes to prefab instances require unpacking. Imports are synchronous. Imported visuals use stable asset IDs. Existing path references require explicit migration. Play snapshots do not freeze external files or binaries. Save protects a single scene against stale writes. Recovery journals cover source and sidecar moves only. Treat the formats as development formats.
