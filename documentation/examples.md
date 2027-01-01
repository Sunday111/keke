# Example games

Each [game](../modules/games) has a gameplay library, player, editor, headless CLI and scenario tests. For example, [Switchyard](../modules/games/switchyard) keeps its source content in [gameplay/content](../modules/games/switchyard/gameplay/content). Append `_player`, `_editor` or `_cli` to its target prefix. See [getting started](getting-started.md) for build requirements.

```sh
yae run keke_snake_example_player
yae run keke_emberwing_example_player
yae run keke_twinforge_example_player
```

## Targets and controls

| Target prefix | Game | Controls |
| --- | --- | --- |
| `keke_snake_example` | Retro Snake with solo, local duel and CPU rival modes | M mode, G grid, Space start, WASD and arrows, 1–3 palette |
| `keke_twinforge_example` | Shared falling-block board, solo or with a human or AI partner | WASD and E, arrows and Right Ctrl, P pause, R reset |
| `keke_emberwing_example` | Fly through a moonlit mountain pass | Space or click to flap, E pause, R reset |
| `keke_drift_orchard_example` | Gather drifting seeds in a 2D orchard | WASD to steer, Space to reverse polarity, R to replay |
| `keke_lantern_vault_example` | Redirect light through 3D puzzle chambers | WASD to walk, drag to look, E to rotate, R to reset |
| `keke_switchyard_example` | Route trains with a 2D switchboard and 3D railway | Click or use 1–3 to switch, A/D to pan, R to restart |

In Snake and Twinforge, press **M** before starting to choose solo, local multiplayer or a computer in the second seat. Press **Space** to start. In a Snake duel, player one uses WASD and player two uses the arrows. Snake and Emberwing use **E** to pause and **R** to reset.

See [Snake controls](../modules/games/snake/gameplay/content/keke_snake_example/controls.md), [Emberwing controls](../modules/games/emberwing/gameplay/content/keke_emberwing_example/controls.md) and [Twinforge controls](../modules/games/twinforge/gameplay/content/keke_twinforge_example/controls.md) for scoring and editable settings.

## Editor customisation

Lantern Vault registers a custom light paths panel. The editor loads an optional [Kiki style override](../modules/games/snake/gameplay/content/keke_snake_example/editor.style.json) beside the scene. The Snake editor uses green phosphor colours. The game draws its own pixel lettering and scanlines through the [arcade drawing helpers](../modules/games/keke_example_support/code/public/keke_example_support/canvas.hpp). Change the cabinet's palette and scanlines in the Inspector to compare styles before Play.
