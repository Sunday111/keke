"""Check backend negotiation for dual and single-API Mesa builds."""
import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
GAME = "keke_drift_orchard_example"
APIS = ("vulkan", "opengl")


def probe(host, scene, *options, accepted=True, **environment):
    result = subprocess.run(
        [host, "--project", scene, "--klvk", "graphics", "--json", *options],
        env={**os.environ, **environment}, capture_output=True, text=True, timeout=30,
    )
    report = json.loads(result.stdout)
    if (result.returncode == 0) != accepted or report["accepted"] != accepted:
        raise AssertionError((options, report, result.stderr))
    return report


def reject_capture(cli, scene, expected, *options):
    output = scene.with_name("rejected.png")
    result = subprocess.run(
        [cli, "capture", "--project", scene, "--ticks", "1", "--output", output, "--json", *options],
        capture_output=True, text=True, timeout=30,
    )
    report = json.loads(result.stdout)
    assert result.returncode == 6 and not report["success"] and not output.exists(), report
    diagnostic, = report["diagnostics"]
    assert diagnostic["code"] == "host.io" and expected in diagnostic["message"], report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bin", type=Path, default=ROOT.parent / "build/bin")
    parser.add_argument("--api", choices=(*APIS, "both"), default="both", help="APIs built into the hosts")
    args = parser.parse_args()
    enabled = APIS if args.api == "both" else (args.api,)
    player = args.bin / f"{GAME}_player"
    editor = args.bin / f"{GAME}_editor"
    cli = args.bin / f"{GAME}_cli"
    for host in (player, editor):
        apis = subprocess.check_output([host, "--built-apis"], text=True, timeout=15)
        assert json.loads(apis) == list(enabled), apis
    with tempfile.TemporaryDirectory() as directory:
        manifest = ROOT / "modules/games/drift_orchard/game.keke.json"
        for command in ([editor.resolve()], [editor.resolve(), "--manifest", manifest], [player.resolve(), "--manifest", manifest]):
            default = subprocess.check_output(
                [*command, "--klvk", "graphics", "--json", "--api", enabled[0]],
                cwd=directory, text=True, timeout=30,
            )
            assert json.loads(default)["accepted"], default
        # A partial rebuild can leave a player from an earlier configuration.
        stale = Path(directory) / "stale"
        stale.mkdir()
        (stale / "bin").symlink_to(args.bin.resolve(), target_is_directory=True)
        (stale / "klvk-backends.txt").write_text("opengl\n" if enabled == ("vulkan",) else "vulkan\n")
        destination = stale / "package"
        rejected = subprocess.run(
            [sys.executable, ROOT / "tools/package.py", GAME, "--build", stale, "--output", destination],
            capture_output=True, text=True, timeout=30,
        )
        assert rejected.returncode and "Graphics configuration changed" in rejected.stderr, rejected
        assert not destination.exists()
        scene = Path(directory) / "scene.json"
        shutil.copyfile(ROOT / "modules/games/drift_orchard/gameplay/content" / GAME / "scene.json", scene)
        settings = scene.with_name("rendering.json")
        for backend in enabled:
            report = probe(player, scene, "--api", backend, "--features", "wireframe=disabled")
            assert report["backend"] == backend
            assert not report["features"]["wireframe"]["enabled"]
            assert report["features"]["depth"]["enabled"]
            rejection = probe(player, scene, "--api", backend, "--features", "depth=disabled", accepted=False)
            assert "depth" in rejection["error"]

        missing = str(Path(directory) / "missing-icd.json")
        blocked = {"VK_DRIVER_FILES": missing, "VK_ICD_FILENAMES": missing}
        probe(player, scene, "--api", "vulkan", accepted=False, **blocked)
        if "opengl" in enabled:
            assert probe(player, scene, "--api", "auto", **blocked)["backend"] == "opengl"
        else:
            probe(player, scene, "--api", "auto", accepted=False, **blocked)

        settings.write_text(json.dumps({"version": 1, "features": {"depth": "disabled"}}))
        reject_capture(cli, scene, "depth")
        for backend in set(APIS) - set(enabled):
            settings.write_text(json.dumps({"version": 1, "backend": backend}))
            for host in (editor, player):
                error = probe(host, scene, "--safe-graphics", "--api", backend, accepted=False)["error"]
                assert "built without" in error and backend in error.lower(), error
                assert probe(host, scene, accepted=False)["error"] == error
                assert probe(host, scene, "--api", "auto")["backend"] == args.api
            reject_capture(cli, scene, error, "--safe-graphics", "--api", backend)
            reject_capture(cli, scene, error)
    print("Graphics selection and feature policies passed")


if __name__ == "__main__":
    main()
