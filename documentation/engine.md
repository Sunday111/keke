# Engine modules and simulation

All engine libraries live directly under [modules/engine](../modules/engine) in the `keke` package. Game code links the individual targets it uses. See the [package migration guide](migration.md) for existing games.

| Library group | Responsibility |
| --- | --- |
| [Transforms](../modules/engine/keke_transform) | Shared pose composition and inverse transforms for scene authoring and runtime hierarchies |
| [Simulation](../modules/engine/keke_world) | Game objects, typed components, [game contracts](../modules/engine/keke_game) and optional [spatial queries](../modules/engine/keke_spatial) |
| [Authoring](../modules/engine/keke_scene) | Scenes, prefabs, [asset checks](../modules/engine/keke_assets), [OBJ import](../modules/engine/keke_import), CPU image decoding through klvk_image and [CLI tools](../modules/engine/keke_cli) |
| [Graphics and UI](../modules/engine/keke_app) | [keke_klvk renderer](../modules/engine/keke_klvk), keke_app host and [keke_editor panels](../modules/engine/keke_editor) |
| [keke_games](../modules/games) | Sample gameplay, shared example helpers and per-game editor, player and CLI targets |
| [keke_tests](../modules/tests) | Engine tests, soak checks and benchmarks |

A [World](../modules/engine/keke_world/code/public/keke_world/world.hpp) owns a hierarchy of game objects. Objects own components. Use handles across lifetime changes and defer structural edits during updates. Preview prepares a world without starting gameplay. The [game interface](../modules/engine/keke_game/code/public/keke_game/game.hpp) keeps simulation independent of the graphics API. A consumer can link just `keke_world`.

## Simulation time

Play and the standalone player run at 60 simulation ticks per second. Each frame runs at most five ticks. The Profiler shows the number of whole ticks discarded during the current Play session. Pausing clears pending input and fractional time. Headless scenarios advance exactly the requested number of ticks.

Use [FixedInput](../modules/engine/keke_game/code/public/keke_game/fixed_input.hpp) to drive a game from elapsed nanoseconds. Supply key changes in chronological order relative to the frame start. A change exactly on a tick boundary applies to the following tick. A short tap sets both `Pressed` and `Released` while `Down` stays false. The desktop host samples Kiki once per frame. For reproducible gameplay, use [tick-based scenarios](../.agents/skills/keke-game-testing/SKILL.md).

## Authoring and recovery

Child visuals inherit position, rotation, scale and enabled state. Linked prefab instances support local children, reparenting within an instance, removal and restoration. The editor and CLI can [resolve conflicting overrides](schema.md#review-prefab-conflicts).

Imports are synchronous. Imported visuals use stable asset IDs. Existing path references require [explicit migration](assets.md). Save protects a single scene against stale writes. Recovery journals cover source and sidecar moves only. Treat the formats as development formats.

## Checks

The default YAE targets are small CPU checks. For the full quick suite, build the targets in the [workflow](../.github/workflows/tests.yml) and run from the engine root.

```sh
for suite in world input scene spatial editor assets import render; do
    ../build/bin/keke_${suite}_tests || exit 1
done
python3 tools/test_create_game.py
python3 tools/test_cli.py
python3 tools/test_graphics.py
python3 tools/test_desktop.py
```

The render and desktop checks work offscreen with Mesa Lavapipe for Vulkan or llvmpipe for OpenGL. Pass `--api vulkan` or `--api opengl` to `keke_render_tests` and `tools/test_desktop.py` to test each backend explicitly. Longer runs are opt-in with `python3 tools/test_desktop.py --cycles 100` and `yae run keke_soak_tests -- --cycles 100`.

See [offscreen checks](visuals.md#offscreen-checks) for image capture and [performance testing](performance.md) for benchmark and soak test procedures.
