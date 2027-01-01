# Static module lifetime

`keke_module` is a CPU library. Construct `keke::Engine` with an ordered list of resident factories and an optional gameplay factory. An empty engine is valid. Each factory returns one owned module with a distinct, nonzero reflected ID. The caller puts providers before consumers.

The engine constructs every module, then calls `Register` on residents. Publish interfaces with `registration.Provide<Audio>(*this)` and schemas with `registration.RegisterSchema(schema)`. The registry borrows the adjusted interface address. Keep it valid until shutdown. Registration closes before the first `Start`.

In `Start`, obtain services with `context.Require<Audio>()` and read scenes with `LoadScene(path, context.Scenes())`. A provider must have finished starting. Retain service references only while running. The registration and startup arguments are valid for the duration of their respective calls. Gameplay starts last and skips registration.

Destroy the engine after all external scene work has stopped. The engine calls `Stop` on successfully started modules in reverse order, then destroys all modules in reverse order. It removes each module’s service and schema registrations immediately before its destruction. The same sequence runs if construction, registration or startup throws. A failing module releases partially acquired resources in its destructor. Retained scenes lose access to the stopped engine's custom schema callbacks.

Run `yae run keke_module_tests` to exercise two independent engines, service lookup, scene registration and failure cleanup.
