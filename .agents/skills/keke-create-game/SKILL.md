---
name: keke-create-game
description: Generate an independent Keke C++ game project with the 2D, 3D or hybrid starter and verify its first scene.
---

# Create a project outside the engine

Choose a lowercase snake_case name outside the reserved `keke` and `keke_*` names. Select `2d` for sprites, `3d` for boxes or `hybrid` for both. The engine root discovers local YAE packages recursively, so the target must be outside the engine checkout. Use the requested location. For a disposable check, use a new temporary directory.

```sh
workspace=$(mktemp -d)
python3 tools/create_game.py beacon_walk --template hybrid --output "$workspace/beacon_walk"
yae workspace create "$workspace" --project_dir "$workspace/beacon_walk"
cd "$workspace/beacon_walk"
yae lock
yae build beacon_walk_dev beacon_walk_cli
scene=modules/beacon_walk_gameplay/content/beacon_walk/scene.json
../build/bin/beacon_walk_cli validate --project "$scene" --json
../build/bin/beacon_walk_cli scenario run tests/scenarios/smoke.json --project "$scene" --json
```

If the parent is a compatible workspace without the engine as a member, replace the creation command with `(cd "$workspace" && yae workspace add ./beacon_walk)`. The initial `yae lock` pins the new game's dependencies. Keep `yae.lock.json` and generated CMake files in the project. Use the committed lock for repeat builds.

Expect the starter scenario to reach the beacon with a score of one. Check `game.keke.json` for target names and the source scene. Build the generated player and editor separately. Confirm the gameplay library owns the rule and the three entry points use it. Keep future game changes in this independent tree.

The generated package selects the `keke` package without development examples. Verify that YAE can resolve that ref in the consumer environment. Keep fixture manifests ending in `.in` while stored inside the engine source tree.
