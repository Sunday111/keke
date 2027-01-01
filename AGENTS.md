# Working with Keke

## Mandatory reading

Use the YAE project root for commands. Edit source content under `modules/games/`. The staged copies under `../build/bin/content/` can be overwritten by a build. A CLI reads saved files and cannot see unsaved editor state. Only build and run trusted game code.

Follow [workspace setup](documentation/getting-started.md#workspace-setup) for a fresh checkout. Use the committed `yae.lock.json` for ordinary builds.

For the skill examples, choose the relevant game and scenario. This setup targets Drift Orchard.

```sh
SLUG=keke_drift_orchard_example
GAME="../build/bin/${SLUG}_cli"
SCENE="modules/games/drift_orchard/gameplay/content/$SLUG/scene.json"
SCENARIO="modules/games/drift_orchard/tests/win.json"
yae build "${SLUG}_cli"
"$GAME" --help
```

## Context-dependent reading

| Task | Skill |
| --- | --- |
| Generate an independent project | [Create a game](.agents/skills/keke-create-game/SKILL.md) |
| Add a reusable C++ library or change dependencies | [Engine modules](.agents/skills/keke-engine-module/SKILL.md) |
| Implement native behaviour or hierarchy changes | [Gameplay](.agents/skills/keke-gameplay/SKILL.md) |
| Expose a persistent property | [Component schema](.agents/skills/keke-component-schema/SKILL.md) |
| Change an authored scene with revision checks | [Scene editing](.agents/skills/keke-scene-editing/SKILL.md) |
| Trace source definitions and local overrides | [Prefabs](.agents/skills/keke-prefabs/SKILL.md) |
| Add or diagnose mesh and texture files | [Assets](.agents/skills/keke-assets/SKILL.md) |
| Register a game-specific Kiki panel | [Editor extensions](.agents/skills/keke-editor-extension/SKILL.md) |
| Verify game rules without rendering | [Scenario testing](.agents/skills/keke-game-testing/SKILL.md) |
| Capture and compare offscreen images | [Visual debugging](.agents/skills/keke-visual-debugging/SKILL.md) |
| Investigate frame time and simulation cost | [Performance](.agents/skills/keke-performance/SKILL.md) |
| Assemble and relocate a Linux player | [Packaging](.agents/skills/keke-packaging/SKILL.md) |

## Reference material

The gameplay contract is in [game.hpp](modules/engine/keke_game/code/public/keke_game/game.hpp). The [world API](modules/engine/keke_world/code/public/keke_world/world.hpp) describes object and component lifetime. [Scene operations](modules/engine/keke_scene/code/public/keke_scene/scene.hpp) apply to authored data.
