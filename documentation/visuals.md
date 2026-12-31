# Adding a sprite or mesh to a scene

Select an object in **Hierarchy**. In **Inspector**, choose **+ Sprite** for a rectangle or **+ Mesh** for a box. Edit the scale, rotation and colour. To use an asset instead of the built-in shape, select an image or OBJ in **Content** and use **Assign to selected**. Save the scene to retain the change.

An object owns at most one visual. Use a child object for a second visual or an offset. Each child inherits its parent's translation and effective enabled state. Scale, tint and rotation affect only the visual on that object. They have no effect on collision or native movement.

## Data and coordinates

An example scene object with an image is

```json
{
  "id": "badge",
  "name": "Badge",
  "position": [2, 1, 0],
  "visual": {
    "kind": "sprite",
    "asset": "images/badge.png",
    "scale": [2, 1, 1],
    "rotation": 0.25,
    "tint": [1, 0.9, 0.75, 1]
  }
}
```

| Property | Meaning |
| --- | --- |
| `kind` | `sprite` accepts PNG, JPEG and binary P6 PPM. `mesh` accepts static OBJ. |
| `asset` | Path below the directory of the scene file. Omit or use an empty string for a built-in rectangle or unit cube. Absolute paths, parent components and symbolic links escaping the directory are rejected. |
| `scale` | Three positive finite multipliers, defaulting to one. Sprite size uses X and Y only. Imported mesh vertices remain in their authored units. |
| `rotation` | Radians about positive Z, from positive X towards positive Y. Defaults to zero. |
| `tint` | Straight RGBA multipliers in the inclusive range 0 to 1. Defaults to white at full opacity. |

A sprite's world origin maps to the centre of a 1280 × 720 canvas. Each world unit occupies 80 canvas pixels. Positive X moves right and positive Y moves up. The example sprite has centre (800, 280) and dimensions 160 × 80 before rotation. The player fits the canvas into the framebuffer while preserving its aspect ratio. Sprites overlay the depth-tested 3D scene in submission order.

Mesh visuals use the game's perspective camera and the object's world position. OBJ geometry rotates around its authored origin. The camera uses a 60-degree vertical field of view. Box picking tests oriented extents. It does not intersect individual OBJ triangles.

## Native use

Use `Object::visual` for static authored decoration. Set `VisualKind`, the resource path and local appearance on the object. `ValidateVisual` checks the kind, relative path, extension, transform and tint. The renderer resolves the actual file and decodes it on first visible use. Reimport the asset or reload its scene in the editor to refresh cached scene resources. A custom host can call `Renderer::InvalidateScene()` on the rendering thread to request the same refresh. Already recorded views keep the previous assets alive until their GPU slots become available. Staged game assets remain cached.

For a custom host, include `<keke_scene/visuals.hpp>`. After native drawing call `keke::AppendVisuals(frame, scene, scene_path.parent_path())` once for that frame. Keep a single scene asset root per frame. Native `Box` and `Sprite` submissions default to `AssetRoot::Content` relative to the application's staged content directory. Authored visuals use `AssetRoot::Scene`. The two may safely use different assets with identical filenames.

Use `yae run keke_render_tests` to exercise the offscreen Vulkan path. No desktop window is required.
