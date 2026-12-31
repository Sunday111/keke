"""Check backend negotiation with Mesa Vulkan and OpenGL installed."""
import json
import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
PLAYER = ROOT / "build/bin/keke_drift_orchard_example_player"


def probe(*options, accepted=True, **environment):
    result = subprocess.run(
        [PLAYER, "--klvk", "graphics", "--json", *options],
        env={**os.environ, **environment}, capture_output=True, text=True, timeout=30,
    )
    report = json.loads(result.stdout)
    if (result.returncode == 0) != accepted or report["accepted"] != accepted:
        raise AssertionError((options, report, result.stderr))
    return report


def main():
    for backend in ("vulkan", "opengl"):
        report = probe("--api", backend, "--features", "wireframe=disabled")
        assert report["backend"] == backend
        assert not report["features"]["wireframe"]["enabled"]
        assert report["features"]["depth"]["enabled"]
        rejection = probe("--api", backend, "--features", "depth=disabled", accepted=False)
        assert "depth" in rejection["error"]
    with tempfile.TemporaryDirectory() as directory:
        missing = str(Path(directory) / "missing-icd.json")
        blocked = {"VK_DRIVER_FILES": missing, "VK_ICD_FILENAMES": missing}
        probe("--api", "vulkan", accepted=False, **blocked)
        assert probe("--api", "auto", **blocked)["backend"] == "opengl"
    print("Graphics selection and feature policies passed")


if __name__ == "__main__":
    main()
