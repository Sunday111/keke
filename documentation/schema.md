# Native component schemas

The `keke_scene` module maps authored field keys to native C++ members. A component can be used in code without a schema. Declare a schema to expose selected fields to scene files, the inspector and the CLI. The starter project's [Spinner schema](../templates/schema.hpp.in) defines the editable fields. Its [gameplay implementation](../templates/game.cpp.in) attaches the component and updates it each tick.

Declare each component with `KEKE_COMPONENT(Type, Parent, "GUID")` in its public section. Supply its direct component base and a unique, nonzero GUID. Keep the GUID stable across renames and gameplay reloads. The world uses the reflected hierarchy for component lookup. The serialised schema key is independent of this C++ identifier.

## Declare the authored surface

```cpp
#include <keke_scene/schema.hpp>
#include <keke_world/world.hpp>

struct Lantern final : keke::Component
{
    KEKE_COMPONENT(Lantern, keke::Component, "B9306611-F39F-4A25-9C56-BFD7FAE361AD")
    bool lit = true;
    float intensity = 2.f;
    std::string caption = "Entrance";
    float elapsed = 0.f;
};

keke::ComponentSchema<Lantern> LanternSchema()
{
    keke::ComponentSchema<Lantern> schema("lantern");
    schema.Field<&Lantern::lit>("lit", "Lit")
        .Field<&Lantern::intensity>("power", "Intensity", {.unit = "lm"})
        .Field<&Lantern::caption>("caption", "Caption")
        .Check([](const Lantern& item)
        {
            if (item.intensity < 0.f) throw std::invalid_argument("Negative light intensity");
        });
    return schema;
}
```

Use a stable, nonempty key for each type and field. Dots separate CLI path segments and cannot appear in a key. Keep the same key when renaming a C++ member or a display label. The member pointer supplies the type. Here `elapsed` is runtime-only because the declaration omits it.

Register the same definitions once at startup in the editor, player and CLI, before loading scenes, querying metadata or starting worker threads.

```cpp
keke::SceneRegistration registration;
registration.Register(LanternSchema());
auto context = registration.Finish();
return keke::RunPlayer(argc, argv, "lantern", {.factory = keke::CreateGame, .context = context});
```

Each host supplies its factory and completed scene context. Pass the same context to `LoadScene`, `SceneFromJson` and `ReviewPrefabs` for that host. Scenes share the host’s bindings for validation and subsequent prefab operations. Complete these operations before shutting down a [module engine](modules.md). Its shutdown removes custom bindings even from retained scenes. Omitting the context selects an empty schema set. Registration rejects duplicate types, duplicate field keys and invalid defaults. Use default-constructible components whose constructors initialise local values without accessing an owner. Noncopyable components are supported. Schema checks must depend only on authored state.

## Store and restore

Scene objects carry one record per attached type. Defaults fill omitted optional fields. Set `FieldOptions::required` for a required field and `editable = false` for a persisted value that generic edits cannot change.

```json
{
  "version": 1,
  "name": "Hall",
  "objects": [
    {
      "id": "east",
      "name": "East lantern",
      "components": {
        "lantern": {
          "type": "lantern",
          "version": 1,
          "fields": {"lit": true, "power": 3.5, "caption": "Entrance"}
        }
      }
    }
  ]
}
```

When constructing the runtime world, bind the authored `keke::Object` to the game's `keke::GameObject` before starting it.

```cpp
if (source.components.contains("lantern"))
{
    auto& lamp = object.AddComponent<Lantern>();
    LanternSchema().Restore(lamp, source);
}
```

Use `schema.Store(source, lamp)` to explicitly write the registered members to an authored object. Keep live Play edits isolated. Use `AttachComponent(source, "lantern", context)` for defaults, `DetachComponent` for removal and `SetObjectField(source, "components.lantern.power", 4.f, context)` for a single authored change. Query `ObjectSchema(context)` for descriptors and `ComponentFields(source)` for values. Simulation updates access ordinary members directly.

A CLI edit file for the existing lantern is

```json
{
  "version": 1,
  "scene": "Hall",
  "operations": [
    {"op": "set_field", "object": "east", "field": "components.lantern.power", "value": 4.0}
  ]
}
```

Preview the change before saving against the inspected revision. Prefab overrides retain the original and edited snapshots on disk. On load, Keke compares individual properties, component fields and visual settings after schema migration. Vectors and colours are each one value. A source edit to capacity can coexist with a local charge edit if the combined values pass validation. Equal edits collapse. Divergent edits to the same field or deletion of an edited component block loading and report the path and all three values.

In the Inspector, expand **Local overrides** to apply or revert one field. **Apply all** and **Revert all** affect the selected object. Applying changes the enclosing prefab and may affect siblings. For the CLI, supply the same field path as in `set_field`, for example `{"op":"apply_override","object":"ice/lens/glass","field":"properties.azure"}`. Use `revert` to restore the inherited value. Omit `field` for the whole object. Preview the resulting source diff with `--dry-run`. If related fields must change together to pass validation, use the whole-object operation.

## Validation and evolution

Supported field types include booleans, fixed-width integers, float and double, strings, `V2`, `V3`, `Color` and string-to-float maps. Numeric conversion checks finite values and range. Integer fields reject fractional inputs. Unknown types, unknown fields and future versions fail loading. Validators run on a candidate before any bound member is updated. Use `schema.Edit(item, changes)` to validate multiple related fields together. Individual CLI set operations validate one field at a time.

Increment the type version when units or meaning change. For example, replace the declaration with `keke::ComponentSchema<Lantern> schema("lantern", 2);` and register the following step if version 1 stored power in millilumens.

```cpp
schema.Migrate(1, [](nlohmann::json& fields)
{
    const double old = fields.value("power", 2000.0);
    fields["power"] = old / 1000.0;
});
```

Each migration consumes one version and produces the next on a private copy. A missing step rejects the record. Saving emits the current version. Loading does not rewrite source files. Retain fixtures covering defaults, invalid input, previous versions and round trips. Run `yae run keke_scene_tests` from the engine root.

## Review prefab conflicts

When opening or reloading a conflicted scene, the editor shows each field with its original, inherited and local values. Choose **Keep local** or **Use inherited**. Use **Back** to reconsider a choice. **Resolve conflicts** updates the draft. Save and Play stay disabled until resolution. Undo can reopen the review until you save.

For a headless review, start with the exact source revision returned by the first command. Put the choices in review order in `choices.json`, for example `{"version":1,"choices":[{"field":"ice/lens/glass.name","choice":"local"}]}`. The other choice is `"inherited"`. Copy each `field` string exactly as returned by `prefab conflicts`. Keke escapes literal dots and backslashes in names to distinguish them from field separators.

```sh
"$GAME" prefab conflicts --project "$SCENE" --json
# Set REV to the reported revision and inspect the proposed changes.
"$GAME" prefab resolve choices.json --project "$SCENE" --expect-revision "$REV" --dry-run --json
# After reviewing the diff, commit against the same revision.
"$GAME" prefab resolve choices.json --project "$SCENE" --expect-revision "$REV" --json
```

Resolving a variant can change which instance fields conflict. If the ordered list changes, inspect the returned fields and update the choices. A stale revision requires a fresh review. An invalid hierarchy or component combination cannot be saved. A missing source address still requires repairing the source document.

## Edit one linked instance

- Add local children using the full parent ID. They remain scene objects.
- Move inherited children between inherited parents within the same top-level instance. The stored `parent` override uses relative addresses for both `base` and `value`. Keeping the world pose can create additional local transform overrides. Revert those separately or revert the entire object. Parent changes cannot be promoted to the definition.
- Deleting a subtree in the editor removes its local objects and records inherited addresses in the instance's `removed` array. CLI `delete` accepts leaves only. Removing the root deletes the whole instance.
- Select a surviving object and choose **Restore** beside the removed address, or use `{"op":"restore","object":"ice/lens/glass"}` in a scene edit. Restore parents first. Restore uses the current inherited values. Use Undo to recover deleted local edits and local descendants.

## Lifetime

The editor owns its object ID generator, callbacks, draft history and preview. The host retains its game factory until its games have been destroyed. Keep schema callbacks in resident code when gameplay reload is enabled.

The world library keeps one process-wide atomic counter for world and spatial handle domains. Handles may outlive their original owner and reach another host or a recreated world. Reusing the domain would make an old handle valid again when slots and generations coincide. The counter stays in resident code across LLVM reloads. The built-in object descriptor and component type tokens are immutable.
