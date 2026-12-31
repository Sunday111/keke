---
name: keke-performance
description: Profile a Keke simulation or rendering bottleneck, compare allocation and timing traces, and test a focused optimisation.
---

# Measure a specific workload

Start with a deterministic input trace and a concrete slow operation. Use `GAME`, `SCENE` and `SCENARIO` from the project map.

In the engine checkout, opt in to `yae run keke_benchmarks -- --suite world` for component updates and hierarchy changes or `--suite editor` for scene validation, reparenting and revision costs. Run `yae run keke_soak_tests -- --cycles 100` for repeated native game lifetimes. See `documentation/performance.md` there for measurement boundaries.

```sh
"$GAME" scenario run "$SCENARIO" --project "$SCENE" --json
```

- For CPU rule changes, isolate `Game::Tick` or the offending component in a warmed process. Timing the command above also includes process startup, scene parsing and game construction. Keep setup costs separate. Match the same seed, actions, fixture and build configuration.
- For hierarchy costs, compare a static tree and one moving subtree at the same depth. Count transform invalidations, active callbacks and allocations. Inspect generated code before benchmarking a small arithmetic change.
- For rendering, separate CPU extraction in `Game::Draw`, upload bytes, draw calls, GPU work and fence waits. Keep the graphics API, framebuffer size, GPU and driver constant. Leave capture and video encoding off during timings.

Report sample count, warm-up, median and high-percentile timings with matched builds. Repeat the original scenario and compare outcomes. Keep expensive measurements opt-in. Prefer batching within the measured component or service before complicating every game object's public API.
