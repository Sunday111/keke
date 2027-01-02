"""Exercise configure-time project selection with a small synthetic target inventory."""

import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "modules/engine/keke_module"))
from resolve import configure, resolve


class Modules(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.inventory = self.root / "targets.tsv"
        self.scene = self.root / "scene.json"
        self.scene.write_text("{}")
        self.project()
        self.module("sample", kind="gameplay")
        for name, modes in [("silent", ["cli"]), ("desktop", ["player"])]:
            self.module(name, provides={"demo::Audio": "demo/audio.hpp"}, modes=modes)
        self.module("clock")
        self.graph()

    def graph(self, resident="", host=""):
        entries = {"sample": "cpu", "cpu": "", "clock": resident, "desktop": "clock",
                   "silent": "cpu", "sample_cli": host, "sample_player": ""}
        with self.inventory.open("w") as stream:
            for target, deps in entries.items():
                kind = "EXECUTABLE" if target.startswith("sample_") else "STATIC_LIBRARY"
                print(target, kind, self.root, deps, sep="\t", file=stream)

    def project(self, *modules):
        data = dict(version=2, game="sample", modules=modules, editorModules=[], scene="scene.json")
        (self.root / "game.keke.json").write_text(json.dumps(data))

    def module(self, target, kind="resident", **options):
        path = self.root / f"{target}.keke.json"
        path.write_text(json.dumps(dict(target=target, kind=kind, **options)))

    def test_selection(self):
        configure(self.inventory)
        commands = self.root / "projects.cmake"
        self.assertNotIn("desktop", commands.read_text())
        self.module("sample", kind="gameplay", requires=["demo::Audio"])
        configure(self.inventory)
        self.assertIn("sample_cli PRIVATE sample silent)", commands.read_text())
        self.assertIn("sample_player PRIVATE sample clock desktop)", commands.read_text())
        header = (self.root / "sample_player/keke_project.hpp").read_text()
        self.assertLess(header.index("{Make_clock"), header.index("{Make_desktop"))
        self.assertNotIn("silent", header)
        self.assertIn(str(self.scene), (self.root / "sample_cli/keke_project.hpp").read_text())
        self.module("clock", provides={"demo::Audio": "demo/audio.hpp"})
        with self.assertRaisesRegex(ValueError, "one provider"):
            configure(self.inventory)

    def test_project_names_are_not_library_names(self):
        for name in ("x11_racer", "llvm_game"):
            game, schema, host = name + "_gameplay", name + "_schema", name + "_cli"
            modules = {game: {"kind": "gameplay"}, schema: {"kind": "resident"}}
            links = {game: [schema]}
            self.assertEqual(resolve(game, [], "cli", modules, links, host), [schema])
            for dep in ("X11::X11", "LLVM"):
                links[schema] = [dep]
                with self.assertRaisesRegex(ValueError, "dependency"):
                    resolve(game, [], "cli", modules, links, host)

    def test_host_boundaries(self):
        for backend in ("ALSA::ALSA", "OpenGL::OpenGL", "SDL2::SDL2", "SDL2::SDL2-static", "PulseAudio::PulseAudio", "PkgConfig::libpulse-simple", "libjack.so", "/usr/lib/libGL.so.1",
                        "-l:libasound.so", "OpenGL::GLES2", "libGLESv2.so", "libpipewire-0.3.so.0", "X11::X11", "LLVM",
                        "$<$<PLATFORM_ID:Linux>:glfw>"):
            self.graph(host=backend)
            with self.assertRaises(ValueError):
                configure(self.inventory)
        self.graph(host="/opt/klvk/clock/libcpu.so")
        configure(self.inventory)
        self.assertNotIn("Make_clock", (self.root/"sample_cli/keke_project.hpp").read_text())
        self.graph()
        self.project("clock", "cpu")
        for target in ("clock", "cpu"):
            self.module(target, provides={"demo::Audio": "demo/audio.hpp"})
        with self.assertRaisesRegex(ValueError, "Duplicate service"):
            configure(self.inventory)
        self.project()
        self.module("clock")
        self.module("cpu")
        self.module("sample", kind="gameplay", requires=["demo::Audio"])
        path = self.root / "game.keke.json"
        path.write_text(json.dumps(json.loads(path.read_text()) | {"editorModules": ["silent"]}))
        with self.assertRaisesRegex(ValueError, "one provider"):
            configure(self.inventory)

    def test_imported_wrapper(self):
        self.graph(host="PkgConfig::SOUND")
        with self.inventory.open("a") as stream:
            print("PkgConfig::SOUND", "IMPORTED", self.root, "/usr/lib/libpulse.so", sep="\t", file=stream)
        with self.assertRaisesRegex(ValueError, "Device"):
            configure(self.inventory)

    def test_import_scope_and_fallback(self):
        script = Path(__file__).resolve().parents[1] / "modules/engine/keke_module/projects.cmake"
        (self.root / "CMakeLists.txt").write_text(f"""
cmake_minimum_required(VERSION 3.22)
project(sample C)
set(Python3_EXECUTABLE "{sys.executable}")
include("{script}")
add_library(sample STATIC main.c)
add_subdirectory(child)
""")
        (self.root / "main.c").touch()
        child = self.root / "child"
        child.mkdir()
        (child / "CMakeLists.txt").write_text("""
add_library(Sound::Wrapper UNKNOWN IMPORTED ${scope})
set_target_properties(Sound::Wrapper PROPERTIES IMPORTED_CONFIGURATIONS RELEASE
    IMPORTED_LOCATION_RELEASE "/usr/lib/libpulse.so")
add_executable(sample_cli ../main.c)
target_link_libraries(sample_cli PRIVATE Sound::Wrapper)
""")
        for scope, diagnostic in [("", "GLOBAL imported"), ("GLOBAL", "Device dependency")]:
            result = subprocess.run(["cmake", "-S", self.root, "-B", self.root / "build",
                                     "-DCMAKE_BUILD_TYPE=Debug", "-Dscope=" + scope],
                                    text=True, capture_output=True)
            self.assertNotEqual(result.returncode, 0)
            self.assertIn(diagnostic, result.stderr)

    def test_editor(self):
        cpu = self.root / "ordinary"
        cpu.mkdir()
        (cpu / "cpu.module.json").write_text("{}")
        self.inventory.write_text(self.inventory.read_text().replace(
            f"cpu\tSTATIC_LIBRARY\t{self.root}\t", f"cpu\tSTATIC_LIBRARY\t{cpu}\t"))
        self.module("sample_editor_extension", kind="editor")
        self.module("tools", kind="editor")
        self.project()
        path = self.root / "game.keke.json"
        path.write_text(json.dumps(json.loads(path.read_text()) | {"editorModules": ["tools"]}))
        with self.inventory.open("a") as stream:
            for target in ("sample_editor_extension", "tools"):
                print(target, "STATIC_LIBRARY", self.root, "clock", sep="\t", file=stream)
            print("sample_editor", "EXECUTABLE", self.root, "", sep="\t", file=stream)
        configure(self.inventory)
        commands = (self.root / "projects.cmake").read_text()
        self.assertIn("cpu.module.json", commands)
        self.assertIn("add_custom_target(sample_dev DEPENDS sample_player sample_editor)", commands)
        self.assertIn("sample_editor PRIVATE sample clock sample_editor_extension tools)", commands)
        for mode in ("cli", "player", "editor"):
            source = (self.root / ("sample_" + mode) / "keke_project.hpp").read_text()
            for target in ("tools", "sample_editor_extension"):
                self.assertEqual("extensions.Bind(Make_" + target + ")" in source, mode == "editor")

    def test_invalid_graph(self):
        self.project("missing")
        with self.assertRaisesRegex(ValueError, "Missing module"):
            configure(self.inventory)
        self.project("clock")
        for dep, reason in [("clock", "cycle"), ("sample", "gameplay"), ("klvk", "Device")]:
            self.graph(dep)
            with self.assertRaisesRegex(ValueError, reason):
                configure(self.inventory)
        self.graph(host="keke_app")
        with self.assertRaisesRegex(ValueError, "Device"):
            configure(self.inventory)
        self.graph()
        self.module("clock", requires=["demo::Missing"])
        with self.assertRaisesRegex(ValueError, "one provider"):
            configure(self.inventory)


if __name__ == "__main__":
    unittest.main()
