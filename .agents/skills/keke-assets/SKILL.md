---
name: keke-assets
description: Add a Keke texture or static OBJ mesh, trace missing content or diagnose asset staging and import failures.
---

# Trace an asset from source to draw

Identify the gameplay library's `CopyDirectoriesAfterBuild` and its source `content/<slug>/` directory. Search for path references in gameplay code, authored data and packaging inputs. Paths can be assembled at runtime. Check both literals and the code constructing filenames before a rename.

Inspect `visual.asset_id` on scene objects and prefab instances. For old visual paths, import the sources and preview `scene migrate-assets --dry-run --project "$SCENE" --json`. Check the diff. Pass the reviewed scene `revision` as `--expect-revision` and `asset_revision` as `--expect-asset-revision` to commit without `--dry-run`. Recheck the preview and expect an empty diff. Never rewrite source JSON with search and replace. Reverse dependency output includes the selected scene’s resolved `scene_users`.

Use the project map's `GAME` and `SCENE`. Run `"$GAME" asset list --project "$SCENE" --json` and inspect the catalogue. Use `asset dependencies ID --reverse` for recorded dependants and `asset validate` to find invalid or stale entries. Include the source scene path on each command.

For an intended import, pass `asset import PATH --expect-revision REV`. For a move use `asset move ID PATH --expect-revision REV` so the sidecar follows the source. The CLI resolves these paths relative to the scene directory. Supply the top-level revision from the reviewed **asset list**. The scene revision is separate. Check the source diff, validate and inspect the new catalogue after each write.

- Use `Box::mesh` for a static OBJ and `Box::texture` or `Sprite::texture` for an image. Build paths relative to the content root, including the game's directory name. A file in a shared build directory may have been staged by an earlier target.
- For OBJ input, inspect `keke::ParseObj` errors by source line. Check vertex, normal and UV indices separately, preserve UV seams and triangulate troublesome polygons in the source. Confirm orientation, scale and bounds against the intended placement.
- For textures, check format, dimensions and alpha. Use klvk_image for PNG, JPEG and binary P6 PPM files. Work on the original file only when the change is intentional.

Rebuild the selected player with `yae build "${SLUG}_player"` and verify the matching file under `../build/bin/content/`. Capture an offscreen frame using the new asset. A passing CPU scenario alone cannot prove that the renderer found the file. In the engine repository run `yae run keke_import_tests` after importer changes.
