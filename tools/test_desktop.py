"""Exercise the actual editor and standalone entry points without a visible window."""

import argparse
import json
from pathlib import Path
from shutil import copytree, ignore_patterns
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def capture(executable, scene, directory, editor, cycles):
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
    subprocess.run([executable, "--project", scene, "--klvk", "run", request], check=True,
                   cwd=directory, timeout=max(60, 10 * cycles))
    if scene.read_bytes() != saved:
        raise AssertionError("Play changed the saved scene")
    images = [p.read_bytes() for p in shots]
    if any(len(image) < 1280 * 720 * 3 or len(set(image[64::193])) < 8 for image in images):
        raise AssertionError(f"Blank or incomplete frame in {executable.name}")
    if editor:
        # The mode label lives in the second toolbar row.
        def toolbar(image):
            pixels = image[-1280 * 720 * 3:]
            return b"".join(pixels[(y*1280+110)*3:(y*1280+315)*3] for y in range(30, 55))

        start, playing, paused, stepped, stopped = map(toolbar, images)
        if len({start, playing, paused}) != 3 or start != stopped or paused != stepped:
            raise AssertionError(f"Unexpected Play, Pause, Step or Stop transition in {executable.name}")


def check_diagnostics(executable, scene, directory):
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
    click(9, 621, 440)
    move(12, 550, 187)
    button(12, "press")
    move(13, 970, 187)
    button(14, "release")
    click(16, 1240, 100)  # Exposed Inspector
    click(19, 990, 243)  # Collapse CPU profiler above Inspector
    click(22, 621, 440)  # Same lever, now exposed
    gameplay = (8, 11, 24)
    shots = {f: directory / f"diagnostics-{f}.ppm" for f in (*gameplay, 15, 18, 21)}
    config = dict(version=2, presentation="offscreen", size=[1280, 720], initial_cursor_position=[0, 0],
                  clock=dict(mode="fixed", fps=60), show_diagnostic_window=True, input=events,
                  captures=[dict(frame=f, path=str(p), include_ui=f not in gameplay) for f, p in sorted(shots.items())],
                  exit=dict(after_last_capture=True))
    request = directory / "diagnostics.json"
    request.write_text(json.dumps(config))
    subprocess.run([executable, "--project", scene, "--klvk", "run", request],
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
    before, covered, exposed = (region(f, 598, 420, 48, 40) for f in gameplay)
    if before != covered or covered == exposed:
        raise AssertionError("Switchyard should respond only to the exposed lever click")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cycles", type=int, default=1)
    parser.add_argument("--bin", type=Path, default=ROOT / "build/bin")
    options = parser.parse_args()
    if options.cycles < 1:
        parser.error("Use a positive number of cycles")
    with tempfile.TemporaryDirectory(prefix="keke-desktop-") as scratch:
        for slug in ("drift_orchard", "lantern_vault", "switchyard"):
            source = ROOT / "development/examples" / slug / "content" / slug
            scene = copytree(source, Path(scratch) / slug, ignore=ignore_patterns(".keke")) / "scene.json"
            for host in ("editor", "player"):
                executable = options.bin.resolve() / f"{slug}_{host}"
                capture(executable, scene, Path(scratch), host == "editor", options.cycles)
            if slug == "switchyard":
                check_diagnostics(options.bin.resolve() / "switchyard_editor", scene, Path(scratch))
            print(f"{slug} desktop passed")


if __name__ == "__main__":
    main()
