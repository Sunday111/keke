# Migrating an existing game

In the game package's dependency list replace the three Keke packages with `["keke"]`.
In player and editor module dependencies replace `keke_desktop` with `keke_app` and include
`<keke_app/host.hpp>` at the entry points. Run `yae configure` to regenerate the build.
