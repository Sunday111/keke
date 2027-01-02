# Lantern Vault

Follow the brass floor guides through three stone chambers. Redirect every beam into its matching receiver, then walk through the raised gate. A bright marker above a mirror indicates it is in reach.

- Walk with WASD. Drag to look, or turn with the left and right arrow keys.
- Approach and face a mirror. Press E or Space once for a 45-degree rotation.
- Press R to restore the current chamber. After victory, R starts a fresh run.

In **The Sundial**, turn Dawn once. In **Twin Rivers**, rotate West once and East twice. In **The Last Ember**, rotate Spark twice and Ember once. The final room gives you exactly three turns. Walk down the centre aisle to reach the exit.

## Editing

Keep Explorer and the three chambers enabled at the scene root. The connected chambers share the Z = 0 floor plane. Mirror stands and nested lanterns remain independently editable children.

The Explorer's speed controls walking in metres per second. Mirror orientation ranges from 0 to 3. Keep each mirror at beam height (1.5 metres). The final chamber's turns property sets its rotation allowance. The ice lantern overrides its nested lens to produce azure light.

The Light paths editor panel traces the authored orientations. Click a bounce to select the mirror. During Play the HUD reports live bounces and receiver state.

The resident panel and gameplay share the CPU library `keke_lantern_vault_optics`. Rebuild and restart the editor after changing the shared optics or panel. Gameplay edits alone can reload during Play.

## Checks

Run each scenario from the engine root, for example

```sh
yae run keke_lantern_vault_example_cli -- scenario run modules/games/lantern_vault/tests/win.json
```

| Scenario | Expected result |
| --- | --- |
| closed_gate | Forward motion cannot cross an unpowered gate. |
| wall_slide | Diagonal movement slides along the side wall before crossing the open gate. |
| failure | Spend all three turns on Spark and lose. |
| retry | Reset the failed chamber, solve it and escape. |
| win | Solve all chambers from the starting scene without resets. |
| restart | Retry the last chamber, finish and start again with zero cleared rooms. |
