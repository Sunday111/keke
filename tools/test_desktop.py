"""Exercise the actual editor and standalone entry points without a visible window."""

import argparse
import json
from pathlib import Path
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


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cycles", type=int, default=1)
    parser.add_argument("--bin", type=Path, default=ROOT / "build/bin")
    options = parser.parse_args()
    if options.cycles < 1:
        parser.error("Use a positive number of cycles")
    with tempfile.TemporaryDirectory(prefix="keke-desktop-") as scratch:
        for slug in ("drift_orchard", "lantern_vault", "switchyard"):
            scene = ROOT / "development/examples" / slug / "content" / slug / "scene.json"
            for host in ("editor", "player"):
                executable = options.bin.resolve() / f"{slug}_{host}"
                capture(executable, scene, Path(scratch), host == "editor", options.cycles)
            print(f"{slug} desktop passed")


if __name__ == "__main__":
    main()
