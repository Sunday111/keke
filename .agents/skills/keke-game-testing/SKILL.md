---
name: keke-game-testing
description: Write or replay headless Keke input scenarios, reproduce rule failures and check the first failing gameplay observation.
---

# Test a game without a display

Use the project map's `GAME`, `SCENE` and `SCENARIO`. Run the game-aware binary directly for machine-readable output.

```sh
"$GAME" validate --project "$SCENE" --json
"$GAME" simulate --project "$SCENE" --ticks 60 --seed 7 --json
"$GAME" scenario run "$SCENARIO" --project "$SCENE" --json
```

Start from a passing scenario for that scene. A short test for a game starting in the running state could use

```json
{
  "version": 1,
  "ticks": 60,
  "seed": 7,
  "inputs": [{"tick": 1, "keys": ["W"]}, {"tick": 16, "keys": []}],
  "checks": [{"tick": 0, "outcome": "running"}],
  "expect": {"outcome": "running"}
}
```

A check at tick 0 observes initial state. Input events start at 1 and require strictly increasing tick numbers. Each `keys` list replaces all held keys. Include held movement when adding a press. Release between separate presses. Use `"taps": ["Space"]` for a press and release within one tick. Tap each idle key at most once per tick. The optional `cursor` value persists and `delta` lasts one tick. Both take two numbers.

Assert a game-specific result using `score`, `outcome` (running, won, lost or draw) or a stable `message`. Use chronological `checks` to narrow a regression. A mismatch identifies the first failed assertion, which may be later than the first incorrect tick. Add an earlier observation or bisect the interval. Keep the seed and scene revision fixed.
