"""Check the Switchyard player from another working directory."""

import json
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
BIN = ROOT.parent / "build/bin"
GAME = "keke_switchyard_example"
PLAYER = BIN / (GAME + "_player")


class Manifest(unittest.TestCase):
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
                result = subprocess.run([PLAYER, "--manifest", path.relative_to(root), *flags, "--klvk", "graphics", "--json"],
                                        cwd=root, text=True, capture_output=True, timeout=30)
                self.assertNotEqual(result.returncode, 0)
                self.assertIn("override" if flags else "authored", json.loads(result.stdout)["error"])

    def test_wrong_game(self):
        with tempfile.TemporaryDirectory() as cwd:
            path = Path(cwd) / "game.keke.json"
            path.write_text(json.dumps({"game": "another_game", "version": 2}))
            result = subprocess.run([PLAYER, "--manifest", path.name, "--klvk", "graphics", "--json"],
                                    cwd=cwd, text=True, capture_output=True, timeout=30)
            self.assertNotEqual(result.returncode, 0)
            self.assertIn("Project does not match", result.stdout)


if __name__ == "__main__":
    unittest.main()
