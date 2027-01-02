"""Run with python3 tools/test_create_game.py. No compiler or graphics device needed."""

import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest


class ProjectCreation(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)

    def generate(self, *args, success=True):
        result = subprocess.run(
            [sys.executable, Path(__file__).resolve().with_name("create_game.py"), *args],
            cwd=self.root, capture_output=True, text=True,
        )
        self.assertEqual(result.returncode, 0 if success else 2, result.stderr)

    def test_templates(self):
        ids = set()
        for style in ("2d", "3d", "hybrid"):
            project = self.root / f"Beacon {style}"
            self.generate("beacon", "--template", style, "--output", project)
            manifest = json.loads((project / "game.keke.json").read_text())
            package = json.loads((project / "beacon.package.json").read_text())
            self.assertIn("keke", package["dependencies"]["packages"][0]["packages"])
            ids.add(manifest["id"])
            self.assertTrue((project / manifest["scene"]).is_file())
            rendering = project / manifest["rendering"]
            self.assertEqual(rendering, (project / manifest["scene"]).with_name("rendering.json"))
            self.assertEqual(json.loads(rendering.read_text()), {"version": 1, "backend": "auto", "features": {}})
            for target in manifest["targets"].values():
                self.assertTrue((project / "modules" / target / f"{target}.module.json").is_file())
            editor = (project / "modules/beacon_editor/code/private/main.cpp").read_text()
            self.assertIn("RunEditorProject", editor)
            self.assertEqual((manifest["version"], manifest["game"]), (2, "beacon"))
            self.assertEqual(manifest["modules"], ["beacon_schema"])
            for target, kind in (("beacon_schema", "resident"), ("beacon_gameplay", "gameplay"),
                                 ("beacon_editor_extension", "editor")):
                folder = project / "modules" / target
                self.assertEqual(json.loads((folder / f"{target}.keke.json").read_text()),
                                 {"target": target, "kind": kind})
                self.assertIn(f"Make_{target}", (folder / "code/private/game.cpp").read_text())
            code = (project / "modules/beacon_gameplay/code/private/game.cpp").read_text()
            self.assertNotIn("@", code)
            self.assertEqual("frame.boxes" in code, style != "2d")
            self.assertEqual("frame.sprites" in code, style != "3d")
            self.assertTrue((project / ".agents/skills/keke-gameplay/SKILL.md").is_file())
            self.assertTrue((project / "tests/scenarios/smoke.json").is_file())
        self.assertEqual(len(ids), 3)

    def test_invalid_names_and_existing_sources(self):
        for name in ("../wrong", "Name", "two words", "keke", "keke_world"):
            self.generate(name, success=False)
        target = self.root / "beacon"
        target.mkdir()
        self.generate("beacon")
        original = (target / "game.keke.json").read_bytes()
        self.generate("beacon", success=False)
        self.assertEqual(original, (target / "game.keke.json").read_bytes())


if __name__ == "__main__":
    unittest.main()
