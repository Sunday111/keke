"""Run after building keke_launcher and the Switchyard player."""

import json
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
BIN = ROOT.parent / "build/bin"
LAUNCHER = BIN / "keke_launcher"
GAME = "keke_switchyard_example"
MANIFEST = ROOT / "modules/games/switchyard/game.keke.json"


class Launcher(unittest.TestCase):
    def test_scene_choice(self):
        # Invalid settings identify which scene was selected before opening a device.
        with tempfile.TemporaryDirectory() as cwd:
            root = Path(cwd)
            project = root / "source"
            project.mkdir()
            (project / "nested").mkdir()
            (root / "config").mkdir()
            (root / "config/linked").symlink_to(project / "nested")
            for folder, marker in [(project, "authored"), (root, "override")]:
                (folder / "scene.json").touch()
                (folder / "rendering.json").write_text(json.dumps(dict(version=1, backend=marker)))
            path = root / "config/game.keke.json"
            path.write_text(json.dumps(dict(version=2, game=GAME, scene="linked/../scene.json")))
            for flags in [[], ["--scene", "scene.json"], ["--snapshot", "scene.json"]]:
                result = subprocess.run([LAUNCHER, "--game", path.relative_to(root), *flags, "--klvk", "graphics", "--json"],
                                        cwd=root, text=True, capture_output=True, timeout=30)
                self.assertNotEqual(result.returncode, 0)
                self.assertIn("override" if flags else "authored", json.loads(result.stdout)["error"])

    def test_dispatch(self):
        with tempfile.TemporaryDirectory() as cwd:
            def run(*args):
                return subprocess.run(args, cwd=cwd, text=True, capture_output=True, timeout=30)

            direct = run(BIN / (GAME + "_player"), "--built-apis")
            self.assertEqual(direct.returncode, 0, direct.stderr)
            launched = run(LAUNCHER, "--game", MANIFEST, "--built-apis")
            self.assertEqual(launched.returncode, 0, launched.stderr)
            self.assertEqual(launched.stdout, direct.stdout)
            path = Path(cwd) / "game.keke.json"
            for target in ("missing", "../bad", "/abs", "bad-name", "42"):
                path.write_text(json.dumps({"game": target, "version": 2}))
                failure = run(LAUNCHER, "--game", path.name)
                self.assertNotEqual(failure.returncode, 0)
                self.assertIn("missing_player" if target == "missing" else "valid game", failure.stderr)


if __name__ == "__main__":
    unittest.main()
