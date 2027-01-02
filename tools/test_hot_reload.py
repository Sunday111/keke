"""Exercise source discovery with a real Ninja graph and a resident editor process."""

from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

EDITOR = Path(__file__).resolve().parents[1] / "modules/engine/keke_editor"


class HotReloadTest(unittest.TestCase):
    def test_source_changes(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            build = root / "build"
            game = root / "gameplay"
            game.mkdir()
            (root / "game.keke.json").write_text('{"version":2,"game":"sample","gameplay":"sample_gameplay"}')
            (root / "CMakeLists.txt").write_text(f"""
cmake_minimum_required(VERSION 3.29)
project(reload LANGUAGES C CXX)
add_library(keke_editor STATIC resident.cpp)
include("{EDITOR}/hot_reload.cmake")
add_subdirectory(gameplay)
add_executable(sample_editor main.cpp)
target_link_libraries(sample_editor PRIVATE keke_editor sample_gameplay)
""")
            (root / "resident.cpp").write_text("int resident() { return 1; }")
            (root / "main.cpp").write_text("#include <cstdio>\nint main() { std::getchar(); }")
            (game / "CMakeLists.txt").write_text("add_library(sample_gameplay STATIC game.cpp)")
            (game / "game.cpp").write_text("int game() { return 1; }")

            def run(*args):
                return subprocess.check_output(args, text=True, stderr=subprocess.STDOUT, cwd=root)

            run("cmake", "-S", root, "-B", build, "-G", "Ninja", "-DKEKE_HOT_RELOAD=ON")
            run("ninja", "-C", build, "sample_editor")
            with subprocess.Popen([build / "sample_editor"], stdin=subprocess.PIPE) as editor:
                def reload(*, succeeds=True, check_only=False):
                    result = subprocess.run(
                        [sys.executable, EDITOR / "rebuild.py", "sample", str(editor.pid),
                         *(["--check-only"] if check_only else [])],
                        cwd=build, text=True, capture_output=True,
                    )
                    if not succeeds:
                        self.assertNotEqual(result.returncode, 0)
                        self.assertEqual(result.stdout, "")
                        return
                    self.assertEqual(result.returncode, 0, result.stderr)
                    return {Path(line[8:]).name for line in result.stdout.splitlines() if line.startswith("object: ")}

                try:
                    self.assertEqual(reload(), {"game.cpp.o"})
                    output = build / f"gameplay-{editor.pid}.o"
                    output.unlink()
                    (game / "game.cpp").write_text("invalid C++")
                    self.assertEqual(reload(check_only=True), set())
                    self.assertFalse(output.exists())
                    (game / "game.cpp").write_text("int game() { return 1; }")
                    nested = game / "nested"
                    nested.mkdir()
                    extra = nested / "extra.cpp"
                    extra.write_text('#include "extra.hpp"\nint extra() { return value; }')
                    reload(succeeds=False)
                    (nested / "extra.hpp").write_text("constexpr int value = 2;")
                    self.assertEqual(reload(), {"game.cpp.o", "extra.cpp.o"})
                    extra.rename(nested / "renamed.cpp")
                    self.assertEqual(reload(), {"game.cpp.o", "renamed.cpp.o"})
                    (nested / "renamed.cpp").unlink()
                    self.assertEqual(reload(), {"game.cpp.o"})
                    (game / "game.cpp").rename(game / "moved.cpp")
                    self.assertEqual(reload(), {"moved.cpp.o"})
                    manifest = root / "game.keke.json"
                    manifest.write_text('{"version":2,"game":"sample","gameplay":"sample_gameplay","scene":"changed"}')
                    reload(succeeds=False)
                    editor.communicate()
                    run("ninja", "-C", build, "sample_editor")
                    editor = subprocess.Popen([build / "sample_editor"], stdin=subprocess.PIPE)
                    self.assertEqual(reload(), {"moved.cpp.o"})
                    (root / "resident.cpp").write_text("int resident() { return 2; }")
                    reload(succeeds=False, check_only=True)
                    reload(succeeds=False)
                finally:
                    editor.communicate()


if __name__ == "__main__":
    unittest.main()
