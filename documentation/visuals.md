# Adding a sprite or mesh to a scene

Select an object in **Hierarchy**. In **Inspector**, choose **+ Sprite** for a rectangle or **+ Mesh** for a box. Edit the scale, rotation and colour. To use an asset instead of the built-in shape, select an image or OBJ in **Content**, click **Import** and use **Assign to selected**. See [asset migration and recovery](assets.md) for existing paths. Save the scene to retain the change.

An object owns at most one visual. Use a child object for a second visual or an offset. Children inherit the parent’s position, rotation, scale and effective enabled state. Use **Transform → Local rotation and scale** for the entire subtree. The Inspector shows rotation in radians about X, Y and Z. Sprites must remain in the XY plane. The Sprite and Mesh sections control only the artwork. Gameplay code owns collision shapes.

Authored objects accept a local `rotation` quaternion in `[x,y,z,w]` order and `scale` in `[x,y,z]` order. Both default to identity. For example, `"rotation":[0,0,1,1]` turns a group a quarter turn about Z after normalisation. The engine applies scale, then rotation, then translation. Keep world pose rejects singular parents and changes that would require local shear. Disable it to preserve the child’s local fields instead.

## Data and coordinates

An example scene object with an image is

```json
{
  "id": "badge",
  "name": "Badge",
  "position": [2, 1, 0],
  "visual": {
    "kind": "sprite",
    "asset_id": "71480a60-c1a5-4215-b809-55fa64c2f912",
    "scale": [2, 1, 1],
    "rotation": 0.25,
    "tint": [1, 0.9, 0.75, 1]
  }
}
```

| Property | Meaning |
| --- | --- |
| `kind` | `sprite` accepts PNG, JPEG and binary P6 PPM. `mesh` accepts static OBJ. |
| `asset_id` | UUID of a matching imported texture or mesh. Use the ID returned by import. Supply at most one of `asset_id` and `asset`. |
| `asset` | Path below the directory of the scene file. Omit or use an empty string for a built-in rectangle or unit cube. Absolute paths, parent components and symbolic links escaping the directory are rejected. |
| `scale` | Three positive finite multipliers, defaulting to one. Sprite size uses X and Y only. Imported mesh vertices remain in their authored units. |
| `rotation` | Radians about positive Z, from positive X towards positive Y. Defaults to zero. |
| `tint` | Straight RGBA multipliers in the inclusive range 0 to 1. Defaults to white at full opacity. |

A sprite's world origin maps to the centre of a 1280 × 720 canvas. Each world unit occupies 80 canvas pixels. Positive X moves right and positive Y moves up. The example sprite has centre (800, 280) and dimensions 160 × 80 before rotation. The player fits the canvas into the framebuffer while preserving its aspect ratio. Sprites overlay the depth-tested 3D scene in submission order.

Mesh visuals use the game's perspective camera and the object's world position. OBJ geometry rotates around its authored origin. The camera uses a 60-degree vertical field of view. Box picking tests oriented extents. It does not intersect individual OBJ triangles.

## Drawing a grid in gameplay

In `Game::Draw`, specify a centre, length, colour and optional thickness in canvas units. This draws a grid with 40-unit cells.

```cpp
const keke::Color ink{0.2f, 0.6f, 0.4f, 1};
for (int x = 40; x < 1280; x += 40) frame.VerticalLine({static_cast<float>(x), 360}, 720, ink);
for (int y = 40; y < 720; y += 40) frame.HorizontalLine({640, static_cast<float>(y)}, 1280, ink);
```

Thickness defaults to one canvas unit. Each view rounds the projected thickness to whole render-target pixels, with a minimum of one, and snaps the edges across the line. Length and clipping follow the ordinary canvas transform. Non-positive lengths or thicknesses draw nothing. Lines share sprite draw order, so draw the board first and the pieces last. Use ordinary sprites for artwork that needs fractional edges. A fixed-resolution image may still lose detail when displayed at a smaller size.

## Graphics settings

In **Project Settings** → **Rendering**, check the active device and the reason each feature is enabled or disabled. The panel validates your draft against the current device. A different backend may support a different set of features.

**Apply...** offers two ways to save. **Save and Restart** saves any dirty scene and relaunches the idle editor with the project settings, dropping temporary graphics options. **Apply on Next Launch** writes only the settings. The active editor and its Play session continue with the existing device. **Reload** discards the draft and reads the saved file. **Defaults** resets the draft. Each scene directory retains its own unsaved settings while the editor is open. Close and restart prompt before discarding unsaved settings from other directories.

To build only one backend, set `"build_options": {"KLVK_ENABLE_OPENGL": false}` for Vulkan alone or `"build_options": {"KLVK_ENABLE_VULKAN": false}` for OpenGL alone at the top level of `yae_project.json`. Run `yae configure` and rebuild the hosts. Automatic selection uses the compiled APIs. An explicit request for an omitted API reports a build error at launch. See [klvk build options](https://github.com/Sunday111/klvk/blob/main/documentation/rendering.md#building-a-subset-of-the-backends) for local CMake overrides.

Each scene directory can contain a shared `rendering.json`. The examples and generated games start with automatic selection. Missing settings use defaults. A project that needs stencil and wants to disable compute could use the following file.

```json
{
  "version": 1,
  "backend": "auto",
  "features": {
    "stencil": "required",
    "compute": "disabled"
  }
}
```

| Setting | Behaviour |
| --- | --- |
| Backend `auto` | Try hardware Vulkan, hardware OpenGL, software Vulkan and software OpenGL in order at startup. |
| Backend `vulkan` or `opengl` | Only consider that API. OpenGL requires desktop 4.5 Core. |
| Feature `auto` or omitted | Enable when supported. |
| Feature `required` | Reject devices that lack this capability. |
| Feature `disabled` | Keep the feature off. A conflict with an application requirement prevents startup. |

Keke requires `depth` for its scene renderer. Other policy keys are `wireframe`, `compute`, `geometry`, `tessellation`, `stencil`, `float_accumulation`, `large_points` and `cuda_interop`. Enabling a capability makes it available to rendering code. For example, enabling wireframe alone leaves the default filled scene unchanged.

A recorded run can supply its own rendering settings. Command-line overrides take priority. To recover from an invalid file or an unavailable device, launch with `--safe-graphics` and repair the project settings in the panel. Safe mode ignores saved graphics settings for this session and still honours explicit options.

```sh
scene=modules/games/drift_orchard/gameplay/content/keke_drift_orchard_example/scene.json
../build/bin/keke_drift_orchard_example_editor --project "$scene" --klvk run --safe-graphics
../build/bin/keke_drift_orchard_example_player --project "$scene" --klvk graphics --api opengl --json
../build/bin/keke_drift_orchard_example_cli capture --project "$scene" --api opengl --output frame.png --json
../build/bin/keke_drift_orchard_example_player --project "$scene" --klvk run --api vulkan --features compute=disabled
```

## Native use

Use `Object::visual` for static authored decoration. Set `VisualKind`, the imported `AssetId` and local appearance on the object. `ValidateVisual` checks the kind, relative path, extension, transform and tint. The renderer resolves the actual file and decodes it on first visible use. Reimport the asset or reload its scene in the editor to refresh cached scene resources. A custom host can call `Renderer::InvalidateScene()` on the rendering thread to request the same refresh. Already recorded views keep the previous assets alive until their GPU slots become available. Staged game assets remain cached.

For a custom host, return `keke::Renderer::Requirements()` from `GetGraphicsRequirements()` and link `keke_scene_assets`. Include `<keke_scene/visuals.hpp>` and `<keke_scene_assets/resolver.hpp>`. At load time set `auto paths = keke::ResolveVisualAssets(scene, root);` where `root` is the scene directory. Refresh the table whenever scene membership, order, visual references or catalogue entries change. After native drawing call `keke::AppendVisuals(frame, scene, root, nullptr, paths)` once for that frame. Keep a single scene asset root per frame. Native `Box` and `Sprite` submissions default to `AssetRoot::Content` relative to the application's staged content directory. Authored visuals use `AssetRoot::Scene`. The two may safely use different assets with identical filenames.

Treat a completed `Frame` as read-only. For a player window, pass `FitCanvas(framebuffer)` to `Renderer::Display` once per `Tick`. For an embedded game image, create a `klvk::rhi::Target::RGBA8Depth` texture and call `Renderer::DrawTarget` in `BeforeSwapchainRender`. Reuse it until the requested resolution changes. Both paths draw the HUD. The lower-level `Draw` method draws geometry into a supplied rectangle.

Each view may supply its own `ViewTransform`. Display the image proportionally and use the same transform for projection and picking. If stretching an image, project in the original target coordinates and scale the resulting positions along with the image. To map a pointer, pass the complete displayed image rectangle and the target dimensions to `MapCanvas(targetSize, image)`. Check the panel clip separately. `CanvasPoint` returns no position outside the fitted canvas, including the letterbox bars.

## Offscreen checks

The capture test checks projection, depth, texture orientation, blended instances, asset reload and multiple views in one frame. Build once and run the available backends without a desktop window.

```sh
yae build keke_render_tests
../build/bin/keke_render_tests --api vulkan
../build/bin/keke_render_tests --api opengl
```

Omit `--api` for automatic selection. Add `--capture check.png` to retain the image for inspection. Choose a fresh filename. To exercise Mesa software OpenGL explicitly, run `LIBGL_ALWAYS_SOFTWARE=1 ../build/bin/keke_render_tests --api opengl`.

## Editor target captures

The editor accepts an optional `application` object in the klvk run configuration. For example, this captures the tenth presentation frame at a fixed resolution.

```json
{
  "version": 2,
  "presentation": "offscreen",
  "size": [1280, 720],
  "clock": {"mode": "fixed", "step_ns": 16666667},
  "application": {
    "viewport_size": [1280, 720],
    "viewport_captures": [{"frame": 10, "path": "/tmp/view.ppm"}]
  },
  "exit": {"frame": 10}
}
```

Omit `viewport_size` to use the saved setting (Fit by default). Set `"view": "Viewport 2"` in a capture request to select another view. The default is `Viewport`. Hidden tabs produce no capture. On a visible viewport the editor writes a binary PPM of the game image with its HUD before editor gizmos. The adjacent `.ppm.json` records the view, selected graphics API, presentation frame, simulation tick, cumulative live gameplay draw count, Game mode, Play state, target size and displayed bounds in framebuffer pixels (left, top, width, height). Tick zero is the initial state. Display captures with `include_ui=false` omit the entire widget. Target captures are independent and require their own exit condition.

Run `python3 tools/test_desktop.py --api vulkan` or `--api opengl` to compare the Switchyard player with the Game view at matching ticks. The OpenGL comparison allows small differences in colour rounding and edge coverage between the two framebuffer origins.

## Native window check

Run the Switchyard editor interactively with `--klvk run --api vulkan`, then repeat with `--api opengl`. Keep one Scene tab, add a Game viewport, press Play and detach Game. Open two more Game windows. To compare the HUD and tick, set a common capture size and request the same frame for each view by name. Keep each window visible during the capture. A compositor can suspend fully covered windows.

Switch focus during a drag, detach Scene and minimise the main window. Try F6, F7 and F8 from different windows. Restore the main editor and reattach by name. Close an extra window and a detached tab with their system close buttons. Check that only the latter returns to the dock. With an unsaved edit, cancel closing the editor and verify the windows survive. Restart to check the docked layout, then reset it to one view. Offscreen runs omit native controls.
