"""Exercise the actual editor and standalone entry points without a visible window."""

import argparse
import json
from pathlib import Path
from shutil import copytree, ignore_patterns
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def capture(executable, scene, directory, editor, cycles, graphics):
    events = []
    frames = [1]

    def press(frame, key):
        for i, action in enumerate(("press", "release")):
            events.append(dict(frame=frame + i, type="key", key=key, action=action))

    if editor:
        for index in range(cycles):
            base = 2 + 12 * index
            for offset, key in [(0, "f5"), (4, "f6"), (6, "f7"), (9, "f8")]:
                press(base + offset, key)
        frames.extend([base + 2, base + 5, base + 8, base + 10])
    elif scene.parent.name == "keke_snake_example":
        for frame, key in [(2, "m"), (4, "g"), (6, "2"), (8, "space"), (10, "w"), (10, "down")]:
            press(frame, key)
        events.sort(key=lambda event: event["frame"])
        frames.extend([3, 5, 7, 9, 69, 129, 189, 201])
    elif scene.parent.name == "keke_twinforge_example":
        for frame, keys in [(2, ["space"]), (4, ["e"]), (6, ["right_ctrl"]), (8, ["a", "right"]),
                            (10, ["s", "down"]), (12, ["w", "up"])]:
            for key in keys:
                press(frame, key)
            frames.append(frame + 1)
        events.sort(key=lambda event: event["frame"])
    elif scene.parent.name == "keke_emberwing_example":
        press(2, "space")
        frames.extend([3, 10])
    else:
        frames.append(3)
    shots = [directory / f"{executable.name}-{frame}.ppm" for frame in frames]
    config = {
        "version": 2,
        "presentation": "offscreen",
        "size": [1280, 720],
        "clock": {"mode": "fixed", "step_ns": 16666667},
        "input": events,
        "captures": [dict(frame=f, path=str(p), include_ui=True) for f, p in zip(frames, shots)],
        "exit": {"after_last_capture": True},
    }
    request = directory / "run.json"
    request.write_text(json.dumps(config))
    saved = scene.read_bytes()
    subprocess.run([executable, "--project", scene, "--klvk", "run", request, *graphics], check=True,
                   cwd=directory, timeout=max(60, 10 * cycles))
    if scene.read_bytes() != saved:
        raise AssertionError("Play changed the saved scene")
    images = [p.read_bytes() for p in shots]
    if any(len(image) < 1280 * 720 * 3 or len(set(image[64::193])) < 8 for image in images):
        raise AssertionError(f"Blank or incomplete frame in {executable.name}")
    if not editor and scene.parent.name == "keke_snake_example":
        if any(a == b for a, b in zip(images, images[1:])):
            raise AssertionError("Snake ignored a mode, grid, style, start or movement input")
        before, after = (shot[-1280 * 720 * 3:] for shot in images[-2:])
        for x, y in [(520, 336), (760, 384)]:
            offset = (1280 * y + x) * 3
            if before[offset:offset+3] == after[offset:offset+3]:
                raise AssertionError("Snake duel failed to steer both heads independently")
    if not editor and scene.parent.name == "keke_twinforge_example":
        def falling(image, x):
            pixels = image[-1280 * 720 * 3:]
            return b"".join(pixels[(row * 1280 + x) * 3:(row * 1280 + x + 256) * 3] for row in range(72, 230))

        for x, rotation in [(384, 2), (640, 3)]:
            steps = [falling(image, x) for image in images]
            for i in range(2, 7):
                if (steps[i] != steps[i-1]) != (i == rotation or i >= 4):
                    raise AssertionError(f"Unexpected Twinforge piece movement at x={x}, frame {frames[i]}")
    if not editor and scene.parent.name == "keke_emberwing_example":
        if images[0][:1280*200*3] == images[1][:1280*200*3]:
            raise AssertionError("Emberwing ignored the launch input")
    if editor:
        # The mode label lives in the second toolbar row.
        def toolbar(image):
            pixels = image[-1280 * 720 * 3:]
            return b"".join(pixels[(y*1280+110)*3:(y*1280+315)*3] for y in range(30, 55))

        start, playing, paused, stepped, stopped = map(toolbar, images)
        if len({start, playing, paused}) != 3 or start != stopped or paused != stepped:
            raise AssertionError(f"Unexpected Play, Pause, Step or Stop transition in {executable.name}")


def check_diagnostics(executable, scene, directory, graphics):
    events = []

    def move(frame, x, y):
        events.append(dict(frame=frame, type="mouse_move", position=[x, y]))

    def button(frame, action):
        events.append(dict(frame=frame, type="mouse_button", button="left", action=action))

    def click(frame, x, y):
        move(frame, x, y)
        button(frame, "press")
        button(frame + 1, "release")

    # Float Diagnostics over Switchyard's second lever, then enter Play.
    move(2, 275, 578)
    button(2, "press")
    move(3, 480, 175)
    button(4, "release")
    for frame, action in ((6, "press"), (7, "release")):
        events.append(dict(frame=frame, type="key", key="f5", action=action))
    # Default centre panel at 1280 x 720, with the 16:9 canvas fitted inside it.
    scale = 709 / 1280
    lever = round(260 + 652 * scale), round(60 + 498 / 2 + (550 - 360) * scale)
    click(9, *lever)
    move(12, 550, 187)
    button(12, "press")
    move(13, 970, 187)
    button(14, "release")
    click(16, 1240, 100)  # Exposed Inspector
    click(19, 990, 243)  # Collapse CPU profiler above Inspector
    click(22, *lever)  # Same lever, now exposed
    gameplay = (8, 11, 24)
    shots = {f: directory / f"diagnostics-{f}.ppm" for f in (*gameplay, 15, 18, 21)}
    config = dict(version=2, presentation="offscreen", size=[1280, 720], initial_cursor_position=[0, 0],
                  clock=dict(mode="fixed", fps=60), show_diagnostic_window=True, input=events,
                  captures=[dict(frame=f, path=str(p), include_ui=f not in gameplay) for f, p in sorted(shots.items())],
                  exit=dict(after_last_capture=True))
    request = directory / "diagnostics.json"
    request.write_text(json.dumps(config))
    subprocess.run([executable, "--project", scene, "--klvk", "run", request, *graphics],
                   cwd=directory, check=True, timeout=60)
    layout = (scene.parent / ".keke/local/editor.layout").read_text()
    if '"Diagnostics" Float 0 900 175 ' not in layout:
        raise AssertionError(f"Diagnostics failed to float over Inspector\n{layout}")

    def region(frame, x, y, width, height):
        pixels = shots[frame].read_bytes()[-1280 * 720 * 3:]
        return b"".join(pixels[(row*1280+x)*3:(row*1280+x+width)*3] for row in range(y, y+height))

    title = (980, 176, 180, 22)
    contents = (980, 257, 150, 70)
    if region(15, *title) != region(18, *title):
        raise AssertionError("Clicking Inspector obscured Diagnostics")
    if region(18, *contents) == region(21, *contents):
        raise AssertionError("CPU profiler no longer responds above Inspector")
    before, covered, exposed = (region(f, lever[0] - 24, lever[1] - 20, 48, 40) for f in gameplay)
    if before != covered or covered == exposed:
        raise AssertionError("Switchyard should respond only to the exposed lever click")


def check_settings(executable, scene, directory, graphics):
    settings = scene.with_name("rendering.json")
    original = settings.read_bytes()
    command = [executable, "--project", scene, "--klvk", "run", "--presentation", "offscreen",
               "--size", "640x480", "--frames", "1", "--fps", "60", *graphics]
    try:
        # Explicit CLI selection should not silently ignore a broken project.
        settings.write_text(json.dumps(dict(version=1, backend="unknown")))
        probe = [executable, "--project", scene, "--klvk", "graphics", "--json", *graphics]
        rejected = subprocess.run(probe, cwd=directory, timeout=60, capture_output=True, text=True)
        report = json.loads(rejected.stdout)
        if not rejected.returncode or report["accepted"] or "rendering.json" not in report["error"]:
            raise AssertionError(f"Invalid settings must return a JSON rejection: {report}")
        result = subprocess.run(command, cwd=directory, timeout=60, capture_output=True, text=True)
        if not result.returncode or "rendering.json" not in result.stderr:
            raise AssertionError(f"{executable.name} did not diagnose invalid project settings: {result.stderr}")
        subprocess.run([*command, "--safe-graphics"], cwd=directory, timeout=60, check=True)
        if json.loads(settings.read_text())["backend"] != "unknown":
            raise AssertionError("Safe mode rewrote the project file")
        if executable.name.endswith("_editor"):
            default_probe = [executable, "--klvk", "graphics", "--json", *graphics]
            default = subprocess.check_output(default_probe, cwd=directory, timeout=60, text=True)
            if not json.loads(default)["accepted"]:
                raise AssertionError("The editor must resolve its manifest scene without --project")
            settings.write_bytes(scene.read_bytes())
            result = subprocess.run([executable, "--project", settings, "--klvk", "graphics", "--json",
                                     "--safe-graphics", *graphics], cwd=directory, timeout=60,
                                    capture_output=True, text=True)
            report = json.loads(result.stdout)
            if (not result.returncode or report["accepted"] or "reserved" not in report["error"]
                    or settings.read_bytes() != scene.read_bytes()):
                raise AssertionError("Editor must protect scenes named rendering.json")
            authored = directory / "content" / scene.parent.name
            authored.mkdir(parents=True)
            (authored / "scene.json").write_bytes(scene.read_bytes())
            (authored / "rendering.json").write_text(json.dumps(
                dict(version=1, features=dict(wireframe="disabled"))))
            implicit = subprocess.check_output(default_probe, cwd=directory, timeout=60, text=True)
            if json.loads(implicit)["features"] != json.loads(default)["features"]:
                raise AssertionError("Working directory content overrode the manifest scene")
            result = subprocess.run([executable, "--project", authored / "scene.json", "--klvk", "graphics", "--json", *graphics], cwd=directory,
                                    timeout=60, check=True, capture_output=True, text=True)
            if json.loads(result.stdout)["features"]["wireframe"]["reason"] != "Disabled by configuration":
                raise AssertionError("Editor probe ignored authored settings")
    finally:
        settings.write_bytes(original)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--api", choices=["auto", "vulkan", "opengl"], help="Override project API")
    parser.add_argument("--cycles", type=int, default=1)
    parser.add_argument("--bin", type=Path, default=ROOT.parent / "build/bin")
    options = parser.parse_args()
    graphics = ["--api", options.api] if options.api else []
    if options.cycles < 1:
        parser.error("Use a positive number of cycles")
    with tempfile.TemporaryDirectory(prefix="keke-desktop-") as scratch:
        for name in ("drift_orchard", "lantern_vault", "switchyard", "snake", "emberwing", "twinforge"):
            slug = f"keke_{name}_example"
            source = ROOT / "modules/games" / name / "gameplay/content" / slug
            scene = copytree(source, Path(scratch) / slug, ignore=ignore_patterns(".keke")) / "scene.json"
            for host in ("editor", "player"):
                executable = options.bin.resolve() / f"{slug}_{host}"
                capture(executable, scene, Path(scratch), host == "editor", options.cycles, graphics)
                if slug == "keke_drift_orchard_example":
                    check_settings(executable, scene, Path(scratch), graphics)
            if slug == "keke_switchyard_example":
                check_diagnostics(options.bin.resolve() / "keke_switchyard_example_editor", scene, Path(scratch), graphics)
            print(f"{slug} desktop passed")


if __name__ == "__main__":
    main()
