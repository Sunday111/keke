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


def viewport_run(binary, scene, directory, graphics, name, frames, events=(), size=(1280, 720), fixed=None):
    targets = {f: directory / f"{name}-{f}.ppm" for f in frames}
    application = dict(viewport_captures=[dict(frame=f, path=str(p)) for f, p in targets.items()])
    if fixed:
        application["viewport_size"] = fixed
    config = dict(version=2, presentation="offscreen", size=size, input=events, initial_cursor_position=[0, 0],
                  clock=dict(mode="fixed", step_ns=16666667), application=application,
                  exit=dict(frame=max(frames)))
    request = directory / f"{name}.json"
    request.write_text(json.dumps(config))
    subprocess.run([binary, "--project", scene, "--klvk", "run", request, *graphics],
                   cwd=directory, check=True, timeout=60)
    result = {}
    for frame, path in targets.items():
        info = json.loads(Path(str(path) + ".json").read_text())
        if info["frame"] != frame or info["view"] != "Viewport":
            raise AssertionError(info)
        result[frame] = (info, path.read_bytes().split(b"\n", 3)[3])
    return result


def compare_player(expected, actual, api):
    if actual == expected:
        return True
    # OpenGL uses opposite clip origins on the display and texture. A primitive
    # exactly on a pixel centre can therefore cover the other row of pixels.
    if api != "opengl" or len(actual) != len(expected):
        return False
    changed = [i for i in range(0, len(actual), 3) if actual[i:i+3] != expected[i:i+3]
               and any(abs(actual[j] - expected[j]) > 1 for j in range(i, i + 3))]
    if len(changed) > 3200:
        return False
    for source, other in ((expected, actual), (actual, expected)):
        unmatched = 0
        for i in changed:
            offsets = [-3840, 3840]
            if i % 3840:
                offsets.append(-3)
            if i % 3840 < 3837:
                offsets.append(3)
            if not any(i+d >= 0 and source[i:i+3] == other[i+d:i+d+3] for d in offsets):
                unmatched += 1
        if unmatched > 8:
            return False
    return True


def check_viewport(editor, scene, directory, graphics):
    events = [dict(frame=f+i, type="key", key=key, action=action)
              for f, key in [(2, "f5"), (6, "f6"), (8, "f7"), (11, "f8")]
              for i, action in enumerate(("press", "release"))]
    targets = viewport_run(editor, scene, directory, graphics, "play", range(1, 13), events, fixed=(1280, 720))
    ticks = [info["tick"] for info, _ in targets.values()]
    if ticks != [0, 0, 1, 2, 3, 3, 3, 4, 4, 4, 0, 0]:
        raise AssertionError(f"Pause or single step advanced incorrectly {ticks}")
    player = editor.with_name(editor.name.removesuffix("_editor") + "_player")
    reference = {i: directory / f"player-{i}.ppm" for i in range(1, 5)}
    config = dict(version=2, presentation="offscreen", size=[1280, 720],
                  clock=dict(mode="fixed", step_ns=16666667),
                  captures=[dict(frame=f, path=str(path), include_ui=True) for f, path in reference.items()],
                  exit=dict(after_last_capture=True))
    request = directory / "reference.json"
    request.write_text(json.dumps(config))
    subprocess.run([player, "--project", scene, "--klvk", "run", request, *graphics],
                   cwd=directory, check=True, timeout=60)
    for info, pixels in targets.values():
        if info["tick"] and not compare_player(reference[info["tick"]].read_bytes().split(b"\n", 3)[3], pixels, info["api"]):
            raise AssertionError(f"Player and viewport disagree at {info}")
    if targets[1][1] != targets[11][1]:
        raise AssertionError("Stop retained gameplay")
    # Resize the floating Fit target, then return it to the centre strip.
    scratch = copytree(scene.parent, directory / "layout-fixture", ignore=ignore_patterns(".keke"))
    drag = []
    for f, start, end in [(2, [285, 75], [410, 180]), (6, [700, 495], [790, 540]),
                          (10, [440, 220], [540, 75])]:
        drag.extend([dict(frame=f, type="mouse_move", position=start),
                     dict(frame=f, type="mouse_button", button="left", action="press"),
                     dict(frame=f+1, type="mouse_move", position=end),
                     dict(frame=f+2, type="mouse_button", button="left", action="release")])
    layout = viewport_run(editor, scratch / scene.name, directory, graphics, "layout", [1, 5, 9, 13], drag)
    dock, floating, resized, restored = [data["size"] for data, _ in layout.values()]
    if not floating[0] < resized[0] < dock[0] or dock != restored:
        raise AssertionError(f"Viewport docking or resizing failed {dock, floating, resized, restored}")
    check_scene_view(editor, scratch / scene.name, directory, graphics)
    invalid = viewport_run(editor, scene, directory, graphics, "oversize", [1], fixed=(2**32+1280, 720))
    if invalid[1][0]["size"] == [1280, 720] or not any(invalid[1][1]):
        raise AssertionError("Invalid fixed size wrapped or cleared the image")
    check_multiple_views(editor, scene, directory, graphics)
    return targets[3][0]["bounds"]


def check_multiple_views(editor, scene, directory, graphics):
    scratch = copytree(scene.parent, directory / "views", ignore=ignore_patterns(".keke"))
    layout = scratch / ".keke/local/editor.layout"
    layout.parent.mkdir(parents=True)
    views = [dict(id=1, game=True, size=[640, 360]), dict(id=2, game=True, size=[320, 180]),
             dict(id=3, game=False, size=[480, 270])]
    tabs = ['"Viewport" Center', '"Viewport 2" Right', '"Viewport 3" Left']

    def run(count, ns, hide=False):
        layout.write_text("views1 " + json.dumps(views[:count]) + "\nlayout1 0.2 0.24 0.24\n" +
                          ('"Console" Center 0 40 80 295 320\n' if hide else '') +
                          "".join(tab + " 1 40 80 295 320\n" for tab in tabs[:count]))
        events = [dict(frame=2, type="key", key="f5", action="press"),
                  dict(frame=3, type="key", key="f5", action="release"),
                  dict(frame=4, type="mouse_move", position=[625, 420] if count == 1 else [1128, 240]),
                  dict(frame=4, type="mouse_button", button="left", action="press"),
                  dict(frame=5, type="mouse_button", button="left", action="release")]
        if hide:
            # Select Console in the centre and Inspector on the right.
            for f, x in [(6, 290), (8, 1010)]:
                events.extend([dict(frame=f, type="mouse_move", position=[x, 75]),
                               dict(frame=f, type="mouse_button", button="left", action="press"),
                               dict(frame=f+1, type="mouse_button", button="left", action="release")])
        else:
            events.extend([dict(frame=7, type="mouse_move", position=[128, 180]),
                           dict(frame=7, type="mouse_button", button="right", action="press"),
                           dict(frame=8, type="mouse_move", position=[158, 205]),
                           dict(frame=9, type="mouse_button", button="right", action="release")])
        paths = {(frame, i): directory / f"multi-{count}-{ns}-{hide}-{frame}-{i}.ppm"
                 for frame in range(2, 11) for i in range(count)}
        captures = [dict(frame=f, view="Viewport" if not i else f"Viewport {i+1}", path=str(p))
                    for (f, i), p in paths.items()]
        config = dict(version=2, presentation="offscreen", size=[1280, 720], input=events,
                      initial_cursor_position=[0, 0], clock=dict(mode="fixed", step_ns=ns),
                      application=dict(viewport_captures=captures), exit=dict(frame=10))
        request = directory / "multiple.json"
        request.write_text(json.dumps(config))
        subprocess.run([editor, "--project", scratch / scene.name, "--klvk", "run", request, *graphics],
                       cwd=directory, check=True, timeout=60)
        result = {}
        for (frame, i), path in paths.items():
            if hide and i != 2 and frame >= 6:
                if frame == 10 and path.exists():
                    raise AssertionError("Hidden Game tab rendered")
                continue
            info = json.loads(Path(str(path) + ".json").read_text())
            tick = (frame - 2) * ns * 60 // 1000000000
            if (info["size"] != views[i]["size"] or info["game"] != views[i]["game"] or
                    info["tick"] != tick or info["draws"] != 1 + min(frame - 2, tick)):
                raise AssertionError(info)
            result[frame, i] = path.read_bytes()
        return result

    run(3, 16666667, hide=True)
    for ns in [8000000, 42000000]:
        one, three = run(1, ns), run(3, ns)
        def lever(image):
            rgb = image[-640*360*3:]
            return b"".join(rgb[(y*640+314)*3:(y*640+338)*3] for y in range(265, 285))

        if lever(one[2, 0]) == lever(one[10, 0]):
            raise AssertionError("Replay missed the lever")
        if any(one[key] != three[key] for key in one):
            raise AssertionError("Extra views changed gameplay")
        if ns == 8000000 and three[7, 2] == three[8, 2]:
            raise AssertionError("Scene camera did not move during Play")
    capture = viewport_run(editor, scratch / scene.name, directory, graphics, "override", [1], fixed=(800, 450))
    if capture[1][0]["size"] != [800, 450]:
        raise AssertionError("Saved view size overrode an explicit capture size")


def check_scene_view(editor, scene, directory, graphics):
    events = []

    def drag(frame, start, end=None, button="left"):
        events.extend([dict(frame=frame, type="mouse_move", position=start),
                       dict(frame=frame, type="mouse_button", button=button, action="press"),
                       dict(frame=frame+1, type="mouse_move", position=end or start),
                       dict(frame=frame+2, type="mouse_button", button=button, action="release")])

    drag(2, [530, 226], [560, 226])  # Move Clay works
    drag(5, [180, 15])  # Undo
    drag(8, [540, 290], [600, 290], "right")
    for frame, key in [(11, "f5"), (14, "f8"), (16, "home")]:
        for i, action in enumerate(("press", "release")):
            events.append(dict(frame=frame+i, type="key", key=key, action=action))
    drag(19, [1100, 469])  # Delete the selected station
    drag(23, [470, 354])  # Confirm, making the draft unplayable
    drag(27, [180, 15])  # Undo
    drag(31, [285, 75], [410, 180])
    drag(35, [678, 15])  # Reset layout
    frames = [1, 4, 7, 10, 12, 14, 16, 25, 29, 34, 38]
    shots = viewport_run(editor, scene, directory, graphics, "camera", frames, events)
    pixels = {frame: image for frame, (_, image) in shots.items()}
    if pixels[1] == pixels[4] or pixels[1] != pixels[7]:
        raise AssertionError("Scene picking or undo failed")
    if (pixels[1] == pixels[10] or pixels[10] == pixels[12] or pixels[10] != pixels[14]
            or pixels[16] != pixels[1]):
        raise AssertionError("Play or Stop lost the Scene camera")
    if any(pixels[25]) or pixels[29] != pixels[1]:
        raise AssertionError("Invalid draft retained a stale image or undo failed to restore it")
    if shots[34][0]["size"] == shots[1][0]["size"] or pixels[38] != pixels[1]:
        raise AssertionError("Reset did not restore the docked viewport")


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
    left, top, width, height = check_viewport(executable, scene, directory, graphics)
    lever = round(left + 652 * width / 1280), round(top + 550 * height / 720)
    click(9, *lever)
    move(12, 550, 187)
    button(12, "press")
    move(13, 970, 187)
    button(14, "release")
    click(16, 1240, 100)  # Exposed Inspector
    click(19, 990, 243)  # Collapse CPU profiler above Inspector
    click(22, *lever)  # Same lever, now exposed
    gameplay = (8, 11, 24)
    shots = {f: directory / f"diagnostics-{f}.ppm" for f in (*gameplay, 7, 15, 18, 21)}
    config = dict(version=2, presentation="offscreen", size=[1280, 720], initial_cursor_position=[0, 0],
                  clock=dict(mode="fixed", fps=60), show_diagnostic_window=True, input=events,
                  captures=[dict(frame=f, path=str(p), include_ui=f not in gameplay) for f, p in sorted(shots.items())],
                  exit=dict(after_last_capture=True))
    targets = {f: directory / f"lever-{f}.ppm" for f in gameplay}
    config["application"] = dict(viewport_size=[1280, 720],
                                 viewport_captures=[dict(frame=f, path=str(p)) for f, p in targets.items()])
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
    if region(7, 560, 176, 180, 22) != region(15, *title):
        raise AssertionError("The game image obscured the floating Diagnostics title")
    if region(7, 845, 255, 40, 60) != region(15, 845, 255, 40, 60):
        raise AssertionError("Diagnostics painted outside its floating window")
    if region(15, *title) != region(18, *title):
        raise AssertionError("Clicking Inspector obscured Diagnostics")
    if region(18, *contents) == region(21, *contents):
        raise AssertionError("CPU profiler no longer responds above Inspector")
    if len(set(shots[8].read_bytes()[-1280 * 720 * 3:])) > 3:
        raise AssertionError("include_ui=false captured the editor UI")
    shots.update(targets)
    before, covered, exposed = (region(f, 628, 530, 48, 40) for f in gameplay)
    if before != covered or covered == exposed:
        raise AssertionError("Switchyard should respond only to the exposed lever click")


def check_grid(editor, source, directory, graphics):
    """Check Snake dividers in the composited window, including a floating half-size image."""
    root = directory / "grid"
    local = root / ".keke/local"
    local.mkdir(parents=True)
    scene = root / "scene.json"
    data = json.loads(source.read_text())
    data["objects"][0]["properties"].update(grid=2, scanlines=0, palette=1)
    scene.write_text(json.dumps(data))
    request = root / "request.json"
    for width in (1280, 1920):
        reference = None
        for shown in (width, 1042, 1043, width // 2, width // 2 + 1, width // 2 + 2):
            target = root / f"board-{width}-{shown}.ppm"
            display = root / f"display-{width}-{shown}.ppm"
            # The floating window's two six-pixel margins surround the game image.
            layout = ('views1 [{"id":1,"game":true}]\nlayout1 0.2 0.24 0.24\n'
                      f'"Viewport" Float 1 100.75 130.75 {shown + 12} {shown * 9 // 16 + 120}\n')
            (local / "editor.layout").write_text(layout)
            size = [width, width * 9 // 16]
            window = [shown + 200, shown * 9 // 16 + 320]
            config = dict(version=2, presentation="offscreen", size=window, exit=dict(frame=3),
                          input=[dict(frame=2, type="key", key="f5", action="press")],
                          clock=dict(mode="fixed", step_ns=16666667),
                          captures=[dict(frame=3, path=str(display), include_ui=True)],
                          application=dict(viewport_size=size, viewport_captures=[dict(frame=3, path=str(target))]))
            request.write_text(json.dumps(config))
            subprocess.run([editor, "--project", scene, "--klvk", "run", request, *graphics],
                           cwd=root, check=True, timeout=60)
            info = json.loads(Path(str(target) + ".json").read_text())
            left, top, w, h = info["bounds"]
            if info["size"] != size or abs(w - shown) > .01 or abs(h - shown * 9 / 16) > .01:
                raise AssertionError(info)
            pixels = target.read_bytes()
            if reference is not None and pixels != reference:
                raise AssertionError("Resizing changed the fixed render target")
            reference = pixels
            rgb = display.read_bytes().split(b"\n", 3)[3]

            # Sample the green channel in the first row and column, away from pieces and text.
            def green(x, y):
                return rgb[3 * (int(top + y * h / 720) * window[0] + int(left + x * w / 1280)) + 1]

            background = green(136, 108)
            for x in range(154, 1162, 36):
                if min(green(x + i, 108) for i in (-1, 0, 1)) >= background - 1:
                    raise AssertionError(("Missing vertical divider", x, info))
            for y in range(126, 630, 36):
                if min(green(136, y + i) for i in (-1, 0, 1)) >= background - 1:
                    raise AssertionError(("Missing horizontal divider", y, info))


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
            if name == "snake":
                check_grid(options.bin.resolve() / f"{slug}_editor", scene, Path(scratch), graphics)
            print(f"{slug} desktop passed")


if __name__ == "__main__":
    main()
