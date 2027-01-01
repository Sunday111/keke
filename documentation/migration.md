# Migrating an existing game

In the game package's dependency list replace the three Keke packages with `["keke"]`.
In player and editor module dependencies replace `keke_desktop` with `keke_app` and include
`<keke_app/host.hpp>` at the entry points. Follow [workspace setup](getting-started.md#workspace-setup) and run `yae lock` from the game directory to pin the updated dependencies. Run `yae configure` to regenerate the build. For standalone packages, copy the current [packaging tool](../tools/package.py) into the game's `tools/` directory.

Declare each component in its public section with `KEKE_COMPONENT(Type, Parent, "GUID")`.
Give each type its own nonzero GUID. Keep it stable across rebuilds. Use the
[scene registration example](schema.md) to build a context before loading scenes.

Pass a `keke::GameHost` as the fourth argument to `RunPlayer` and `RunCli`.
Use `{.factory = keke::CreateGame}` for a game without custom schemas or
`{.factory = keke::CreateGame, .context = context}` for a game with registered schemas.

For `RunEditor`, pass `KEKE_PROJECT_MANIFEST` fourth, the same host fifth and
the optional panel configuration callback sixth. The
build locates the nearest `game.keke.json` above the editor module. Set its
`scene` field to the source scene path relative to the manifest.
