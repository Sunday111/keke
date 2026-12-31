# CPU benchmarks and session soak

These targets are opt-in. Run from the engine root with the same compiler, optimisation flags and CPU configuration for each comparison.

```sh
yae run keke_benchmarks -- --suite world
yae run keke_benchmarks -- --suite editor
yae run keke_soak_tests -- --cycles 100
```

## Reading a run

The benchmark reports wall time in nanoseconds from a steady clock. Repeated cases discard five warm-up iterations, then report nearest-rank p50, p95 and p99 over 100 samples. Use `--samples 500` for a longer run. Small sample counts are useful for a quick functional check, but the upper percentiles can all select the slowest sample.

| Case | Work inside the timer |
| --- | --- |
| `tick` | Advance every moving component once at a fixed 60 Hz simulation step. The normalised median divides by the number of movers. |
| `disable_enable` | Disable and re-enable their common parent, including inherited activation transitions. |
| `keep_world` | Transfer the group between two transformed parents, then resolve and check the final descendant's world position. |
| `lifetime` | One creation pass and one destruction pass per population. World startup is outside the timer. |
| `validate` | Validate a synthetic 10,000-object scene with two roots. |
| `edit_subtree` | Reparent a subtree between the roots, including copying and validating the candidate document. |
| `revision` | Serialise and compute the revision of the in-memory scene. |

The world cases use 1,000, 10,000 and 100,000 movers in chains of up to 16. The editor suite exercises CPU authoring operations independently of Kiki layout, graphics submission and disk I/O. The timings measure elapsed work, regardless of how much simulated time advances.

## Repeated Play sessions

The soak test loads the staged Drift Orchard scene beside the test executable. To check a source copy, add `--project development/examples/keke_drift_orchard_example/content/keke_drift_orchard_example/scene.json`. The test expects the standard basket and seed layout.

It changes the basket's speed in memory, starts a fresh native game from a snapshot, moves for 60 ticks, checks collection and sprite extraction, restarts and discards the game. Each iteration checks the snapshot and draft revisions. The saved file's revision must match after the run. Failures return a nonzero exit status.

On Linux, `peak_rss_kib` reports the process-wide resident high-water mark. Compare repeated runs of different lengths and verify suspicious growth with an allocation trace or sanitizer build. A single high-water mark cannot establish a leak or prove allocation-free ticks. The CPU soak does not exercise graphics resource retirement or editor subscriptions.

Record the revision, build flags, machine, command, output and repeated measurements together. Investigate an outlier with the same inputs before changing an API or accepting a regression threshold.
