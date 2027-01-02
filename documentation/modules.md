# Static module lifetime

`keke_module` is a CPU library. Construct `keke::Engine` with a `Composition` containing ordered residents and an optional gameplay factory. An empty engine is valid. Each factory returns one owned module with a distinct, nonzero reflected ID. The caller puts providers before consumers.

The engine constructs every module, then calls `Register` on residents. Publish interfaces with `registration.Provide<Audio>(*this)` and schemas with `registration.RegisterSchema(schema)`. The registry borrows the adjusted interface address. Keep it valid until shutdown. Registration closes before the first `Start`.

In `Start`, obtain services with `context.Require<Audio>()` and read scenes with `LoadScene(path, context.Scenes())`. A provider must have finished starting. Retain service references only while running. The registration and startup arguments are valid for the duration of their respective calls. Gameplay starts last and skips registration.

Destroy the engine after all external scene work has stopped. The engine calls `Stop` on successfully started modules in reverse order, then destroys all modules in reverse order. It removes each module’s service and schema registrations immediately before its destruction. The same sequence runs if construction, registration or startup throws. A failing module releases partially acquired resources in its destructor. Retained scenes lose access to the stopped engine's custom schema callbacks.

Run `yae run keke_module_tests` to exercise two independent engines, service lookup, scene registration and failure cleanup.

## Static projects

A version 2 `game.keke.json` uses `game` as the executable prefix and `gameplay` as the gameplay target (defaulting to `game`). It names the scene relative to the manifest in `scene` and lists explicit resident roots in `modules` and editor roots in `editorModules`. Switchyard is the reference project. The CLI uses the source scene. Keep the standalone default in `content/<game>/scene.json`.

Place `<target>.keke.json` beside a configured static library's YAE manifest. Use `{"kind": "gameplay", "target": "my_game"}` for gameplay. Export `extern "C" keke::GameModule* Make_my_game()` returning a new module owned by the engine. A resident factory named `keke::Make_<target>()` returns `std::unique_ptr<keke::Module>`.

For example, a CPU provider could declare

```json
{
    "kind": "resident",
    "target": "silent",
    "modes": ["cli"],
    "provides": {"demo::Audio": "demo/audio.hpp"}
}
```

Declare `"requires": ["demo::Audio"]` on the consumer. The public header supplies the interface and its reflection with the full name and stable GUID. Exactly one configured provider must match each requested service in each mode. Modes are `player`, `cli` and `editor`. Omit `modes` for portable CPU modules. Limit device providers to desktop modes. Ordinary libraries need no companion. Link interface headers through YAE so gameplay can compile against them without linking to a specific backend.

Use the generated `keke_project.hpp` in the host entry point. Keep the engine alive throughout use of its host and sessions. Only services listed in the consumer's requirements are available in startup and session contexts. Run `python3 tools/test_modules.py` to check provider selection.

The resolver checks configured target edges and recognised desktop libraries. It rejects unresolved CMake generator expressions in the selected graph. Mark any new device provider with explicit desktop modes. Library names alone cannot identify every third-party device implementation.

## Development executables

From the Keke checkout run

```sh
yae build keke_switchyard_example_dev
../build/bin/keke_switchyard_example_editor
../build/bin/keke_switchyard_example_player --manifest modules/games/switchyard/game.keke.json
```

Both executables accept `--manifest`. The editor defaults to the project selected at build time. The default scene is relative to the manifest. Explicit scene and snapshot paths are relative to the caller. A packaged player uses its external content without a manifest.

## Session lifetime

Creating a game prepares a private session. Publish it with the host activation callback only after its resources are ready. Activation hooks run in startup order, deactivation in reverse order while the retiring game is still alive. Validation, pause, single steps and redraws need no activation. Hooks borrow their context and must not throw. Keep external effects out of preparation.

The engine keeps each replacement module and its LLVM instance alive until its games and service views are gone. Gameplay may consume resident services by reflected name and GUID across reloads. It cannot register persistent callbacks or schemas.

For an opt-in LLVM check, enable `KEKE_HOT_RELOAD` and build `keke_switchyard_example_editor` and `keke_editor_tests` together. Change the status message in Switchyard’s `Inspect` without rebuilding. From the Keke checkout run

```sh
../build/bin/keke_editor_tests --reload modules/games/switchyard/gameplay/content/keke_switchyard_example/scene.json
```

The host rejects a draft missing the yard, then publishes two successive replacements. Restore the status message and rebuild both executables afterwards.

## Editor modules and gameplay reload

The development target builds the player and editor. Build the CLI separately for headless use.

Every version 2 project has a static `<game>_editor_extension` implementing `EditorExtension`. Its factory returns `std::unique_ptr<EditorExtension>`. Register panels in `Configure(Editor&)`, once per editor instance. The project may select further resident modules in `editorModules`. Editor callbacks belong to the editor and expire before module shutdown.

With hot reload enabled the editor watches gameplay sources and retries on the next edit or **Reload C++**. Successful reload refreshes Preview. During Play the default policy restarts from the draft and current seed, preserving pause. Rebuild and restart for resident code, persistent component changes and module configuration changes.

## Replay during Play

Choose Replay only for deterministic gameplay driven by the starting scene, seed
and fixed-tick inputs. Keep external files unchanged. Avoid wall clocks, mutable
globals, asynchronous work and direct I/O. Code loading, construction, tick
replay and disposal of a candidate must leave the live game untouched. Defer
effects such as audio and saves until activation. Activation, drawing, inspection
and position queries must never change simulation results.

With LLVM reload enabled, the editor records the exact gameplay input at each
tick from the start of Play, even with Restart selected. It retains the starting
scene and content root separately. The input limit is 32 MiB per run. A full
or incomplete recording disables replay until the next fresh start. Replay
also requires the source watcher and gameplay without declared service
dependencies, since providers are shared with the live game.

The engine advances a private candidate in batches with a 3 ms budget checked
between ticks. A single slow tick can take longer. The editor prepares the HUD
and authored visuals at the target tick, then checks resident dependencies
asynchronously before activation. New edits supersede pending results. Cancel
or a recoverable failure leaves the old game and recording available. A successful
replay extends the same recording, so the next edit runs from the same starting
point. There are no state snapshots or guarantees against native crashes.

To try this, open a second game window, start Play in Switchyard and move
while saving a change to movement speed. Pause, change the speed again and
use **Reload C++**. Check both views at the same tick, then step once.
