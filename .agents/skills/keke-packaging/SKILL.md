---
name: keke-packaging
description: Assemble, verify and smoke-test a relocatable Keke Linux x86-64 player with the matching game content and Slang runtime.
---

# Package a trusted player build

Use `SLUG` from the project map. Check the source scene and build both hosts so YAE stages the current assets. Package into a fresh destination. The build's `yae-repositories.json` maps each enabled repository to its checkout for licence collection. If the map is missing, run `yae configure` in the workspace and rebuild. Keep all mapped checkouts available until packaging finishes.

```sh
yae build "${SLUG}_cli"
yae build "${SLUG}_player"
work=$(mktemp -d)
python3 tools/package.py "$SLUG" --output "$work/game"
mv "$work/game" "$work/Moved game"
python3 tools/package.py --verify "$work/Moved game"
```

Inspect `manifest.json` for the entry point, packaged scene, content inventory, optional `rendering` path, `graphics_loaders` and required host libraries. Verify that the intended game, shaders, styles and applicable notices are present. Inventory verification alone cannot prove that all host requirements are installed or a frame can be rendered.

On a host supporting the packaged graphics settings, start the launcher from a different working directory with a fresh writable cache.

```sh
(
    cd "$work"
    XDG_CACHE_HOME="$work/cache" "$work/Moved game/$SLUG" --klvk run \
        --presentation offscreen --size 1280x720 --fps 60 --frames 2 \
        --capture "$work/first.png" --capture-frame 1
)
python3 tools/package.py --verify "$work/Moved game"
```

Repeat the launch with `--api vulkan` and `--api opengl` after `--klvk run` when testing both backends. Use distinct output files. Inspect the capture and confirm the inventory remains unchanged. Exercise a read-only installation in the release environment. Diagnose missing shared objects separately from missing game files using `readelf -d` on the packaged player and the declared host library list.
