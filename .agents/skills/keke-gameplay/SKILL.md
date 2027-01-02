---
name: keke-gameplay
description: Implement Keke game rules, component callbacks, input handling or runtime parent and child relationships in native C++.
---

# Native behaviour

Find the game's `GameModule::CreateGame` and its `Game` subclass. Match the scene's stable object IDs to the actual factory. Adding JSON alone does not attach arbitrary native code.

- Attach a behaviour with `object.AddComponent<T>()`. During construction, initialise local data only. In `OnStart` resolve required neighbours with `Owner().GetComponent<T>()`. Use `FindComponent<T>()` for an optional neighbour. Attach all required components before `world.Start()`.
- Drive time-dependent rules from `OnFixedUpdate(const keke::FixedStep& step)` and `step.Seconds()`. Use `Input::Pressed` for one-shot actions, `Released` for releases and `Down` for continuous input. Keep `Draw(Frame&) const` observational so the CPU CLI and player advance identically.
- Pair subscriptions in `OnEnable` and `OnDisable` so toggling a parent cannot duplicate a listener. Check inherited activation with `IsActive()`. Reparent with an explicit `ReparentPolicy::KeepLocal` or `KeepWorld`.
- During callbacks, queue structural edits through `World::Defer`. Capture handles by value and resolve with `world.Find(handle)` inside the deferred callback. A removed component may already be gone. Never retain a reference into a previous Play session.

Verify the rule with a fixed-tick scenario. For a hierarchy change also test disabling and restoring a parent, removing the owner during an update and reparenting with a nonzero local pose.
