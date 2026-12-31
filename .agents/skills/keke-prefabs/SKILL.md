---
name: keke-prefabs
description: Author Keke prefab instances or diagnose nested object addresses, inherited values, local overrides and conflicting source edits.
---

# Follow an occurrence back to its source

Inspect the saved scene with `"$GAME" scene inspect --project "$SCENE" --json` and compare its resolved IDs with the source file's `prefabs` and `instances`. The project map defines the variables.

Each definition must resolve to one root. For example, this fragment belongs alongside the scene's `name` and `objects`.

```json
{
  "prefabs": {
    "lamp": {"objects": [{"id": "lens", "name": "Lens", "speed": 2}]}
  },
  "instances": [
    {"id": "left", "prefab": "lamp", "overrides": {"lens": {"speed": {"base": 2, "value": 4}}}},
    {"id": "right", "prefab": "lamp"}
  ]
}
```

- Address the left occurrence as `left/lens` and the sibling as `right/lens`. For nested instances follow each slash-separated segment. Override keys are relative to the enclosing instance.
- A variant can set `base` to another definition, use `overrides` for inherited fields and list inherited IDs under `removed`. Keep an `objects` array for local additions, even when empty. Check that removing an inherited parent leaves no orphaned children.
- For a local edit, apply a revision-checked `set_field` to the resolved occurrence. Verify the saved source retains both links and only the intended override. Setting the inherited value clears that difference. Compare individual properties, component fields and visual settings. Vectors and colours each count as one field.
- For an inherited change, inspect all users of the definition and compare each overridden field's stored base, new inherited value and local choice. An unresolved address or divergent change can block loading. Run `"$GAME" prefab conflicts --project "$SCENE" --json`. Use the returned revision and ordered fields to [preview a resolution](../../../documentation/schema.md#review-prefab-conflicts). If an earlier choice changes the remaining list, review the new values before retrying. Never infer consent to discard local edits.
- Use `"$GAME" prefab inspect lamp --project "$SCENE" --json` to read the definition. Replace `lamp` with the actual definition key, independent of the instance ID.
- For a revision-checked scene edit, `{"op":"revert","object":"left/lens"}` resets all the occurrence's overrides. `apply_override` promotes them to the shared definition, potentially affecting siblings. Add `"field":"properties.intensity"` to either operation to affect only that override. Preview and check sibling values before committing.
- Use `create` to attach a local child. Use `reparent` to move an inherited child within its instance. Revert its `parent` separately from any local pose change. Use `delete` on a leaf and `restore` with its full ID to recover the inherited version. Deleting the root removes the instance. Use `unpack` only when deliberately severing the whole link. Check the complete source diff before committing.
- Do not replace authored data with a flattened `SceneJson` result. In C++ preserve source metadata with `LoadScene` and `SaveScene`.

Validate both occurrences and load the saved scene again. New objects also need a gameplay binding if the game recognises specific IDs.
