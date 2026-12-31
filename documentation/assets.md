# Moving imported visuals safely

In **Content**, select a source, click **Import**, then **Assign to selected** or drag it into the viewport. Keep the adjacent `.meta.json` file in version control. Keke records its UUID in `visual.asset_id`. Select **Move**, enter a destination relative to Content including the original extension and confirm. Moving an asset changes its catalogue revision. It leaves ID-based scene and prefab documents untouched.

A source used by native code through `required-assets.json` must stay at its declared path. Keke cannot discover arbitrary filenames constructed in C++. For a path-based scene, migrate it first. Save or discard outstanding edits in other clients before starting a migration. A draft or undo entry still using a path can prevent an editor move. Save, reload and check the draft before retrying.

## Migrate one document

Use a source scene and its matching game CLI. Import each referenced image or OBJ first. The import path is relative to the selected scene directory. Use the revision returned by the latest catalogue listing.

```sh
"$GAME" asset list --project "$SCENE" --json
"$GAME" asset import images/lamp.png --project "$SCENE" --expect-revision "$CATALOGUE" --json
"$GAME" scene migrate-assets --project "$SCENE" --dry-run --json
```

Inspect `data.diff`, including prefab definitions, variants and the base and value of overrides. Set `REV` and `ASSETS` from the preview's top-level `revision` and `asset_revision`. Commit only the reviewed pair.

```sh
"$GAME" scene migrate-assets --project "$SCENE" --expect-revision "$REV" --expect-asset-revision "$ASSETS" --json
"$GAME" validate --project "$SCENE" --json
"$GAME" scene migrate-assets --project "$SCENE" --dry-run --json
```

The second preview should have an empty diff. Missing imports, invalid kinds and stale generations block migration. A changed revision requires a new preview. Opening a scene or listing a catalogue never generates sidecars.

## Trace and move

Set `ID` and `CATALOGUE` from a fresh `asset list`. Reverse lookup reports asset dependants in `data` and resolved object IDs from the chosen scene in `scene_users`.

```sh
"$GAME" asset dependencies "$ID" --reverse --project "$SCENE" --json
"$GAME" asset move "$ID" images/lantern.png --project "$SCENE" --expect-revision "$CATALOGUE" --json
"$GAME" asset validate --project "$SCENE" --json
```

Nested scenes share the outer entry scene's catalogue lock. Each scene can reference only assets below its own directory. A move cannot strand references outside that directory. The CLI uses scene-relative paths. The editor shows the Content root. Use **Refresh** after an outside edit. Import changed dependencies before reimporting their dependants. A failed reimport keeps already loaded preview resources in that editor session and marks the preview stale. On a fresh launch, repair the source or assign a replacement. Rebuild staged players before packaging.

## Recovery

Keke locks the catalogue directory while publishing the source and sidecar. A pending move rolls back on the next catalogue access. A committed move retains the destination. A missing file, unexpected bytes or conflicting locations stop automatic recovery. Preserve the two locations and the hidden `.keke-move.pending` or `.keke-move.committed` file before manual reconciliation. These journals contain the original bytes. Never distribute them. The disposable `.keke/imported` cache can be rebuilt by importing the same source again.

The journal covers a single move and its sidecar. Scene writes use single-file replacement. External tools can bypass directory locks. Stop editing in other clients and keep the conflicting copies when resolving a conflict.
