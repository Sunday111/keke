---
name: keke-scene-editing
description: Inspect or update an authored Keke scene through the game CLI, including property changes, reparenting and stale revision recovery.
---

# Reversible scene edits

Use the project map's `GAME` and `SCENE`. Confirm `SCENE` points to the intended source file. A staged copy is disposable. Check local edits and account for any unsaved editor draft before touching the same scene.

```sh
"$GAME" scene inspect --project "$SCENE" --json
"$GAME" scene apply --help
```

Select the object by its returned ID. Store the change request in a scratch file and set `CHANGE` to that path. This example updates the Drift Orchard basket.

```json
{
  "version": 1,
  "operations": [
    {"op": "set_field", "object": "player", "field": "speed", "value": 6}
  ]
}
```

Use `properties.radius` for an existing numeric custom field. In a `reparent` operation set `parent` to a target ID or an empty string for a root. Specify `keep_world` explicitly. Check for changed effective activation when moving a child.

```sh
"$GAME" scene apply "$CHANGE" --project "$SCENE" --dry-run --json
```

Inspect `source` and `data.diff`. If the request and preview agree, set `REVISION` to the dry run's top-level `revision` and keep the change file unchanged.

```sh
"$GAME" scene apply "$CHANGE" --project "$SCENE" --expect-revision "$REVISION" --json
"$GAME" scene inspect --project "$SCENE" --json
"$GAME" validate --project "$SCENE" --json
```

Check the source diff and rerun the affected scenario. On a stale base, inspect the intervening changes, reconcile the intended edit and review a fresh dry run. Never blindly replace the revision token. Leave unrelated changes intact.
