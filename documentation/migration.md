# Migrating an existing game

In the game package's dependency list replace the three Keke packages with `["keke"]`.
In player and editor module dependencies replace `keke_desktop` with `keke_app` and include
`<keke_app/host.hpp>` at the entry points. Follow [workspace setup](getting-started.md#workspace-setup) and run `yae lock` from the game directory to pin the updated dependencies. Run `yae configure` to regenerate the build. For standalone packages, copy the current [packaging tool](../tools/package.py) into the game's `tools/` directory.
