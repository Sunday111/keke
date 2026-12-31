---
name: keke-engine-module
description: Add or reorganise a Keke library, select a YAE package boundary or audit C++ dependency direction.
---

# Keep modules independently usable

Start with the smallest program that needs the new code. Put game rules under `development/examples/<slug>`. For a shared library choose a single package root.

| Directory | Consumers |
| --- | --- |
| `runtime/modules` | CPU gameplay, world and data structures |
| `authoring/modules` | Scene persistence, authoring tools and CPU CLI |
| `desktop/modules` | klvk rendering, Kiki editor and graphical application hosts |
| `development` | Examples, executable entry points and focused test targets |

Match the target to the `<target>.module.json` filename. Follow a sibling manifest, with public headers in `code/public/<target>/` and implementations under `code/private/`. Declare the dependencies exposed by headers as public and keep implementation dependencies private. Keep desktop code out of the simulation. Use the package manifest to declare required external packages.

Run `yae configure` and build both the new target and a real consumer. YAE discovers local packages recursively and generates committed CMake files. Check a second configure produces the same output. A downstream project must select every needed package explicitly. Check its own configure and link from a clean tree with no development package.

For a CPU change, run the relevant test target such as `yae run keke_world_tests`. Inspect the consumer's link inputs and `readelf -d` output for unexpected desktop dependencies.
