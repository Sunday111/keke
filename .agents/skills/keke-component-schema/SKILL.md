---
name: keke-component-schema
description: Expose Keke component values to authored scenes or extend the common Object schema, including validation and persistence checks.
---

# Editable runtime values

From the project map, use `GAME` for the CLI and `SCENE` for the source file. Query the built-in schema before deciding what needs to change.

```sh
"$GAME" schema list --json
"$GAME" schema describe Object --json
"$GAME" scene inspect --project "$SCENE" --json
```

For a new native behaviour follow the generated Spinner example. Define a stable type key with `ComponentSchema<T>`. Bind stable field keys to member pointers, describe units and validate the complete value. Keep persistent settings in a resident CPU module listed in the project’s `modules`. Register schemas through `ModuleRegistration::RegisterSchema` during `Module::Register`. Rebuild and restart when changing resident code. Keep the same keys across C++ renames. Add sequential migrations for changes of meaning.

Use `AttachComponent` and `SetObjectField` through the shared authoring service. Restore data into the matching native component when constructing the world. Return a live world position in `Game::PositionOf` for moving objects that carry visuals. In a preview use `World::PreparePreview` to avoid activation callbacks.

Verify default creation, edits, rejected bad inputs, migration and save/reload. Compare a dry run with the inspector and exercise an edited field in a scenario. See `documentation/schema.md` in the engine checkout for a complete example.
