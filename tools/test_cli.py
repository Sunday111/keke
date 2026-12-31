"""Verify CLI protocols and scenarios against built hosts without a graphics device."""

import argparse
import json
from pathlib import Path
import shutil
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parents[1]
EXAMPLES = ROOT / "development/examples"
GAMES = ("keke_drift_orchard_example", "keke_lantern_vault_example", "keke_switchyard_example", "keke_snake_example", "keke_emberwing_example", "keke_twinforge_example")


def run(cli, *args, status=0):
    process = subprocess.run([cli, *args, "--json"], capture_output=True, text=True, timeout=30)
    reply = json.loads(process.stdout)
    if process.returncode != status or reply["success"] != (status == 0) or reply["version"] != 1:
        raise AssertionError((process.args, process.returncode, reply, process.stderr))
    if status and not reply["diagnostics"]:
        raise AssertionError(f"Missing diagnostics for {process.args}")
    return reply


def scenarios(bin_dir):
    for game in GAMES:
        cli = bin_dir / f"{game}_cli"
        project = EXAMPLES / game / "content" / game / "scene.json"
        run(cli, "validate", "--project", project)
        files = sorted((EXAMPLES / game / "tests").glob("*.json"))
        if not files:
            raise AssertionError(f"No scenarios for {game}")
        for scenario in files:
            run(cli, "scenario", "run", scenario, "--project", project)
        alternate = sorted((EXAMPLES / game / "tests/alternate").glob("*.json"))
        for scenario in alternate:
            run(cli, "scenario", "run", scenario, "--project", project.with_name(scenario.name))
        print(f"{game} passed {len(files) + len(alternate)} scenarios")


def transactions(bin_dir, temp):
    cli = bin_dir / "keke_drift_orchard_example_cli"
    scene = temp / "scene.json"
    request = temp / "changes.json"
    shutil.copyfile(EXAMPLES / "keke_drift_orchard_example/content/keke_drift_orchard_example/scene.json", scene)

    def call(*args, status=0):
        return run(cli, *args, "--project", scene, status=status)

    def prepare(value, status=0):
        op = {"op": "set_field", "object": "player", "field": "speed", "value": value}
        request.write_text(json.dumps({"version": 1, "operations": [op]}))
        return call("scene", "apply", request, "--dry-run", status=status)

    before = scene.read_bytes()
    revision = call("scene", "inspect")["revision"]
    call("schema", "describe", "Object")
    call("scene", "validate")
    call("project", "inspect")
    call("simulate", "--ticks", "0")
    prepare("invalid", status=3)
    preview = prepare(2.5)
    call("scene", "apply", request, status=2)
    if not preview["data"]["diff"] or scene.read_bytes() != before:
        raise AssertionError("Invalid or mutating preview")
    commit = call("scene", "apply", request, "--expect-revision", revision)
    if commit["data"]["diff"] != preview["data"]["diff"] or commit["revision"] == revision:
        raise AssertionError("Commit did not match preview")
    saved = scene.read_bytes()
    call("scene", "apply", request, "--expect-revision", revision, status=4)
    objects = call("scene", "inspect")["data"]["objects"]
    if next(obj for obj in objects if obj["id"] == "player")["speed"] != 2.5 or scene.read_bytes() != saved:
        raise AssertionError("Stale write modified the scene or failed to preserve the speed")

    visual = {"op": "set_field", "object": "player", "field": "visual", "value": {"kind": "sprite"}}
    scale = {"op": "set_field", "object": "player", "field": "visual.scale", "value": [2, 1, 1]}
    request.write_text(json.dumps({"version": 1, "operations": [visual, scale]}))
    call("scene", "apply", request, "--expect-revision", commit["revision"])
    objects = call("scene", "inspect")["data"]["objects"]
    if next(obj for obj in objects if obj["id"] == "player")["visual"]["scale"] != [2, 1, 1]:
        raise AssertionError("Visual edit lost its scale")
    visual["value"]["asset"] = "../outside.png"
    request.write_text(json.dumps({"version": 1, "operations": [visual]}))
    call("scene", "apply", request, "--dry-run", status=3)

    visual["value"]["asset"] = "missing.png"
    request.write_text(json.dumps({"version": 1, "operations": [visual]}))
    call("scene", "apply", request, "--dry-run", status=3)
    request.write_text('{"ticks":2,"checks":[{"tick":1,"outcome":"lost"}],"expect":{"outcome":"lost"}}')
    if call("scenario", "run", request, status=5)["data"]["tick"] != 1:
        raise AssertionError("Did not identify the first failed assertion")
    request.write_text('{"ticks":1,"ticks":2,"expect":{"outcome":"lost"}}')
    call("scenario", "run", request, status=3)
    for change in ({"taps": "W"}, {"taps": ["W", "w"]}, {"keys": ["W"], "taps": ["W"]}):
        request.write_text(json.dumps({"ticks": 1, "inputs": [{"tick": 1, **change}]}))
        call("scenario", "run", request, status=3)
    call("simulate", "--ticks", "-1", status=2)
    call("scenario", "run", temp / "missing.json", status=6)
    invalid = json.loads(before)
    invalid["objects"].append({"id": "group", "parent": "orchard", "name": "Group", "scale": [0, 1, 1]})
    next(item for item in invalid["objects"] if item["id"] == "player")["parent"] = "group"
    scene.write_text(json.dumps(invalid))
    if "invertible parent" not in str(call("validate", status=3)["diagnostics"]):
        raise AssertionError("Singular player ancestry passed validation")
    print("Transaction and diagnostic checks passed")


def prefabs(bin_dir, temp):
    cli = bin_dir / "keke_lantern_vault_example_cli"
    scene = temp / "scene.json"
    request = temp / "changes.json"
    for operation in ("revert", "apply_override", "unpack"):
        shutil.copyfile(EXAMPLES / "keke_lantern_vault_example/content/keke_lantern_vault_example/scene.json", scene)
        request.write_text(json.dumps({"version": 1, "operations": [{"op": operation, "object": "ice/case"}]}))
        run(cli, "prefab", "inspect", "Lantern", "--project", scene)
        apply = ("scene", "apply", request, "--project", scene)
        preview = run(cli, *apply, "--dry-run")
        commit = run(cli, *apply, "--expect-revision", preview["revision"])
        if commit["revision"] == preview["revision"] or commit["data"]["diff"] != preview["data"]["diff"]:
            raise AssertionError(f"Invalid prefab change for {operation}")
        run(cli, "validate", "--project", scene)
    source = EXAMPLES / "keke_lantern_vault_example/content/keke_lantern_vault_example/scene.json"
    doc = json.loads(source.read_text())
    properties = doc["prefabs"]["Lens"]["objects"][0]["properties"]
    properties["intensity"] = 2
    scene.write_text(json.dumps(doc))
    inspect = ("scene", "inspect", "--project", scene)
    occurrence = "ice/lens/glass"
    sibling = "sun/lens/glass"

    def lenses():
        return {item["id"]: item for item in run(cli, *inspect)["data"]["objects"]}

    objects = lenses()
    if objects[occurrence]["properties"] != {"azure": 1, "intensity": 2} or objects[sibling]["properties"]["azure"] != 0:
        raise AssertionError("A local colour edit masked an inherited change")
    for kind, expected in (("revert", 0), ("apply_override", 1)):
        scene.write_text(json.dumps(doc))
        op = {"op": kind, "object": occurrence, "field": "properties.azure"}
        request.write_text(json.dumps({"version": 1, "operations": [op]}))
        preview = run(cli, *apply, "--dry-run")
        run(cli, *apply, "--expect-revision", preview["revision"])
        objects = lenses()
        if objects[occurrence]["name"] != "Azure lens" or objects[sibling]["name"] != "Amber lens":
            raise AssertionError("Single-field operation changed the name")
        for key in (occurrence, sibling):
            if objects[key]["properties"] != {"azure": expected, "intensity": 2}:
                raise AssertionError((kind, key, objects[key]))
    properties["azure"] = 2
    scene.write_text(json.dumps(doc))
    before = scene.read_bytes()
    conflict = run(cli, *apply, "--dry-run", status=3)
    if scene.read_bytes() != before or "ice/lens/glass.properties.azure" not in str(conflict["diagnostics"]):
        raise AssertionError(conflict)
    print("Prefab operations passed")


def assets(bin_dir, temp):
    cli = bin_dir / "keke_lantern_vault_example_cli"
    content = temp / "content" / "keke_lantern_vault_example"
    content.mkdir(parents=True)
    source = EXAMPLES / "keke_lantern_vault_example/content/keke_lantern_vault_example"
    scene = content / "scene.json"
    shutil.copyfile(source / "scene.json", scene)
    shutil.copyfile(source / "arch.obj", content / "arch.obj")

    def asset(*args, status=0):
        return run(cli, "asset", *args, "--project", scene, status=status)

    base = asset("list")["revision"]
    imported = asset("import", "arch.obj", "--expect-revision", base)
    asset_id = imported["data"]["id"]
    asset("validate")
    asset("dependencies", asset_id)
    asset("move", asset_id, "tower.obj", "--expect-revision", base, status=4)
    manifest = content / "required-assets.json"
    manifest.write_text('["arch.obj"]')
    asset("move", asset_id, "tower.obj", "--expect-revision", asset("list")["revision"], status=3)
    manifest.unlink()
    moved = asset("move", asset_id, "tower.obj", "--expect-revision", imported["revision"])
    if moved["data"]["id"] != asset_id or not (content / "tower.obj").exists():
        raise AssertionError("Move lost the asset identity or destination")
    asset("validate")
    print("Asset workflow passed")


def migrate_assets(bin_dir, temp):
    cli = bin_dir / "keke_lantern_vault_example_cli"
    source = EXAMPLES / "keke_lantern_vault_example/content/keke_lantern_vault_example"
    content = temp / "migration" / "content" / source.name
    content.mkdir(parents=True)
    scene = content / "scene.json"
    shutil.copyfile(source / "arch.obj", content / "arch.obj")
    for name, rgb in (("amber.ppm", b"ABC"), ("blue.ppm", b"XYZ")):
        (content / name).write_bytes(b"P6\n1 1\n255\n" + rgb)

    def call(*args, status=0):
        return run(cli, *args, "--project", scene, status=status)

    def import_asset(path):
        revision = call("asset", "list")["revision"]
        return call("asset", "import", path, "--expect-revision", revision)["data"]["id"]

    doc = json.loads((source / "scene.json").read_text())
    player = next(obj for obj in doc["objects"] if obj["id"] == "player")
    player["visual"] = {"kind": "mesh", "asset": "arch.obj"}
    amber = {"kind": "sprite", "asset": "amber.ppm"}
    blue = {"kind": "sprite", "asset": "blue.ppm", "rotation": 1}
    prefabs = doc["prefabs"]
    prefabs["Lens"]["objects"][0]["visual"] = amber
    prefabs["Lantern"]["instances"][0]["overrides"] = {"glass": {"visual": {"base": amber, "value": blue}}}
    prefabs["Autumn"] = {"base": "Lantern", "objects": [], "overrides": {
        "lens/glass": {"visual": {"base": blue, "value": amber}}}}
    instances = {instance["id"]: instance for instance in doc["instances"]}
    instances["sun"]["prefab"] = "Autumn"
    instances["ice"]["overrides"]["lens/glass"]["visual"] = {"base": blue, "value": amber}
    scene.write_text(json.dumps(doc))
    migrate = ("scene", "migrate-assets")
    call(*migrate, "--dry-run", status=3)
    mesh = import_asset("arch.obj")
    first = import_asset("amber.ppm")
    second = import_asset("blue.ppm")
    # The existing ID and path become identical after migration. Drop that override.
    same_blue = {"kind": "sprite", "asset_id": second, "rotation": 1}
    instances["fire"]["overrides"] = {"lens/glass": {"visual": {"base": blue, "value": same_blue}}}
    scene.write_text(json.dumps(doc))
    original = scene.read_bytes()
    call("validate")
    preview = call(*migrate, "--dry-run")
    if not preview["data"]["diff"] or scene.read_bytes() != original:
        raise AssertionError("Expected a non-mutating migration preview")
    save = (*migrate, "--expect-revision", preview["revision"])
    call(*save, status=2)
    commit = (*save, "--expect-asset-revision", preview["asset_revision"])
    mesh_path = content / "arch.obj"
    old_mesh = mesh_path.read_bytes()
    mesh_path.write_bytes(old_mesh + b"\n# modified\n")
    call(*commit, status=4)
    call(*migrate, "--dry-run", status=3)
    mesh_path.write_bytes(old_mesh)
    if scene.read_bytes() != original:
        raise AssertionError("Rejected migration modified the scene")
    migrated = call(*commit)
    if migrated["data"]["diff"] != preview["data"]["diff"]:
        raise AssertionError("Migration did not match the preview")
    call(*commit, status=4)
    if call(*migrate, "--dry-run")["data"]["diff"]:
        raise AssertionError("Migration was not idempotent")
    saved = scene.read_bytes()
    if any(name in saved for name in (b"amber.ppm", b"blue.ppm", b"arch.obj")):
        raise AssertionError("Unconverted asset in scene, definition or override")
    if any("overrides" in item for item in json.loads(saved)["instances"] if item["id"] != "ice"):
        raise AssertionError("Migration introduced redundant overrides")
    objects = {obj["id"]: obj["visual"] for obj in call("scene", "inspect")["data"]["objects"]}
    for key, identity, rotation in (("sun", first, 0), ("ice", first, 0), ("river", second, 1), ("fire", second, 1)):
        visual = objects[f"{key}/lens/glass"]
        if visual["asset_id"] != identity or visual["rotation"] != rotation:
            raise AssertionError((key, visual))
    reverse = call("asset", "dependencies", first, "--reverse")
    if reverse["data"] != [] or sorted(reverse["scene_users"]) != ["ice/lens/glass", "sun/lens/glass"]:
        raise AssertionError(reverse)
    call("asset", "move", mesh, "models/tower.obj", "--expect-revision", preview["asset_revision"])
    call("validate")
    if scene.read_bytes() != saved or objects["player"]["asset_id"] != mesh:
        raise AssertionError("Move rewrote the scene or failed to preserve the mesh ID")
    tower = content / "models/tower.obj"
    tower.write_bytes(old_mesh + b"\n# changed\n")
    call("validate", status=3)
    call("simulate", "--ticks", "1", status=3)
    if import_asset("models/tower.obj") != mesh:
        raise AssertionError("Reimport changed the ID")
    call("validate")
    packaged = temp / "relocated" / "content" / source.name
    shutil.copytree(content, packaged)
    run(cli, "validate", "--project", packaged / "scene.json")
    run(cli, "asset", "validate", "--project", packaged / "scene.json")
    request = temp / "wrong-kind.json"
    for invalid in (second, "11111111-1111-4111-8111-111111111111"):
        op = {"op": "set_field", "object": "player", "field": "visual.asset_id", "value": invalid}
        request.write_text(json.dumps({"version": 1, "operations": [op]}))
        call("scene", "apply", request, "--expect-revision", migrated["revision"], status=3)
    if scene.read_bytes() != saved:
        raise AssertionError("Failed validation changed the scene")
    # A nested scene shares the project lock but resolves visual paths within its directory.
    nested = content / "levels"
    nested.mkdir()
    subscene = nested / "chamber.json"
    del instances["fire"]["overrides"]
    subscene.write_text(json.dumps(doc))
    for name in ("amber.ppm", "blue.ppm"):
        shutil.copyfile(content / name, nested / name)
    shutil.copyfile(tower, nested / "arch.obj")
    scene = subscene
    local_mesh = import_asset("arch.obj")
    import_asset("amber.ppm")
    import_asset("blue.ppm")
    preview = call(*migrate, "--dry-run")
    scene = content / "scene.json"
    move_out = ("asset", "move", local_mesh, "outside.obj", "--expect-revision", preview["asset_revision"])
    call(*move_out, status=3)
    scene = subscene
    call(*migrate, "--expect-revision", preview["revision"], "--expect-asset-revision", preview["asset_revision"])
    scene = content / "scene.json"
    call(*move_out, status=3)
    call("asset", "move", local_mesh, "levels/moved.obj", "--expect-revision", preview["asset_revision"])
    scene = subscene
    call("validate")
    print("Asset migration, move and relocation passed")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bin", type=Path, default=ROOT / "build/bin", help="Built CLI directory")
    bin_dir = parser.parse_args().bin.resolve()
    scenarios(bin_dir)
    with tempfile.TemporaryDirectory(prefix="keke-cli-") as folder:
        transactions(bin_dir, Path(folder))
        prefabs(bin_dir, Path(folder))
        assets(bin_dir, Path(folder))
        migrate_assets(bin_dir, Path(folder))


if __name__ == "__main__":
    main()
