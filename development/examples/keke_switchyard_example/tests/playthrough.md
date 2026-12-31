# Switchyard

Deliver six loads before sending three to the wrong depot. Match the stripes on the freight car with the stripes on the depot. The board shows the current manifest and next load. The highlighted rail shows the route that the next car reaching that switch will take.

Use 1, 2 and 3 or click a numbered lever. Red levers are locked until the car clears them. A and D pan the camera. R restarts the shift.

## Copper Basin

For the first load, send the Salt car to the right branch with key 1. The right-hand turnout already points to Salt. When the Pine car appears, press 1 and 2. Keep the switches in their existing positions between cars and toggle the following switches on each new load.

| Load | Switches |
| --- | --- |
| Salt | 1 |
| Pine | 1 and 2 |
| Gold | 1 and 3 |
| Clay | 1 and 2 |
| Pine | 2 |
| Salt | 1 and 3 |

Run the regression checks from the repository root.

```sh
example=development/examples/keke_switchyard_example
yae run keke_switchyard_example_cli -- scenario run "$example/tests/win.json"
yae run keke_switchyard_example_cli -- scenario run "$example/tests/loss.json"
yae run keke_switchyard_example_cli -- scenario run "$example/tests/restart.json"
```

The first scenario clicks the board and attempts to change the occupied fork at tick 84. It must deliver the first car at tick 240.

## Reversal Point

The eastern turnout starts reversed and carries a marker and a diamond signal. Press 1 and 3 to deliver the first load. The longer track takes 258 ticks.

```sh
example=development/examples/keke_switchyard_example
yae run keke_switchyard_example_cli -- scenario run "$example/tests/alternate/reversal.json" --project "$example/content/keke_switchyard_example/reversal.json"
yae run keke_switchyard_example_player -- --scene "$example/content/keke_switchyard_example/reversal.json"
```
