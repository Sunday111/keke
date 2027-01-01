---
name: keke-engine-module
description: Add or reorganise a Keke library, select a YAE package boundary or audit C++ dependency direction.
---

# Keep modules independently usable

Start with the smallest program that needs the new code. Put game rules under `modules/games/<name>/gameplay`. Place reusable libraries under `modules/engine/` in the `keke` package.

| Directory | Consumers |
| --- | --- |
| `modules/engine/<target>` | Engine libraries including simulation, authoring, rendering and editor |
| `modules/games/<name>` | Gameplay, editor, player, CLI and scenarios in the `keke_games` package |
| `modules/tests` | Engine tests and benchmarks in the `keke_tests` package |

Match the target to the `<target>.module.json` filename. Follow a sibling manifest, with public headers in `code/public/<target>/` and implementations under `code/private/`. Declare the dependencies exposed by headers as public and keep implementation dependencies private. Keep graphical code out of the simulation. Use the package manifest to declare required external packages.

Use the project’s YAE workspace and committed `yae.lock.json`. When changing dependencies, run `yae lock` and review the resulting pins. Run `yae configure` and build both the new target and a real consumer. YAE discovers local packages recursively and generates committed CMake files. Check a second configure produces the same output. A downstream project must select every needed package explicitly. Check its own configure and link from a clean tree with only the `keke` package selected.

For a CPU change, run the relevant test target such as `yae run keke_world_tests`. Inspect the consumer's link inputs and `readelf -d` output for unexpected presentation dependencies.
