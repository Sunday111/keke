---
name: keke-editor-extension
description: Register a Kiki panel in a Keke editor host, inspect the selected object and keep the extension out of player builds.
---

# Extend the editor

In the editor entry point, pass `KEKE_PROJECT_MANIFEST` fourth, the game host fifth and the configuration function sixth to `keke::RunEditor`. Register a uniquely titled panel once. The draw callback receives the current scene and selected ID each time it draws.

```cpp
#include <keke_editor/editor.hpp>
#include <kiki/ui.hpp>

void ConfigurePanels(keke::Editor& editor)
{
    editor.RegisterPanel("Selection", [](kiki::Context& ui,
                                         const keke::Scene& scene,
                                         std::string_view selected) {
        ui.Text(scene.name);
        if (!selected.empty()) ui.Text(selected);
    });
}
```

Treat the scene as read-only. Resolve a selection by object ID each draw. Handle an empty or missing ID after reload or undo. Keep callback state owned by the panel or a longer-lived editor object. Never retain the borrowed string view. Route actual edits through the editor's history and validation code.

Link the panel implementation only from the editor target. Test no selection, changing selection, reload, Play and Stop. Build the player separately and check its target dependencies exclude `keke_editor`. Shared game calculations can remain in the CPU gameplay library.
