---
name: keke-visual-debugging
description: Capture a Keke player offscreen, investigate visual regressions and distinguish rendering faults from simulation errors.
---

# Reproduce a frame

Use the project map's `SLUG`, `GAME` and `SCENE`. Check the gameplay result first. Capture needs a host with Vulkan or desktop OpenGL 4.5 Core and the matching player beside the CLI. Set an absolute output in a fresh directory.

```sh
yae build "${SLUG}_player"
"$GAME" simulate --project "$SCENE" --ticks 60 --seed 7 --json
output=$(mktemp -d)
"$GAME" capture --project "$SCENE" --ticks 60 --seed 7 --output "$output/frame.png" --json
```

Pass `--api vulkan` or `--api opengl` to `capture` to override the project. For framebuffer and frame controls, run the player directly. Probe the same project and API first. Application parameters precede the klvk namespace.

```sh
api=opengl
"../build/bin/${SLUG}_player" --project "$SCENE" --klvk graphics --api "$api" --json
"../build/bin/${SLUG}_player" --project "$SCENE" --seed 7 --klvk run --api "$api" \
    --presentation offscreen --size 1280x720 --fps 60 --frames 60 \
    --capture "$output/player.png" --capture-frame 60
```

Repeat with `api=vulkan` and a different output path for a backend comparison. If the project graphics settings prevent startup, add `--safe-graphics` after the klvk subcommand to isolate the issue. Record that override in your report.

Verify the image exists, has the requested size and shows the expected object or overlay. Compare like-for-like captures using matching GPU, driver, scene revision, inputs and clock. A presentation frame number alone does not establish the simulation tick. If the scene is blank, check camera, instance transforms, activated ancestors, staged assets and draw counts. For editor-only failures also check the displayed viewport origin, size, clipping and pointer conversion.

If graphics are unavailable, report that limitation separately from the CPU scenario result.
