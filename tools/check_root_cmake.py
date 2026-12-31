"""Check YAE declarations across checkouts with different discovery orders."""

from pathlib import Path
import subprocess


def declarations(text):
    # Keep each module's setup and each conditional dependency intact.
    # The staging preamble also starts with set(YAE_). A dependency may
    # start with a URL comment, so keep that comment with its module.
    modules, staging = text.split("\n\nif(TARGET yae_reconcile_staging AND TARGET ", 1)
    prefix, modules = modules.rsplit("\n\n\n", 1)
    staging, suffix = staging.split("\n\n", 1)
    return (prefix, sorted(modules.split("\n\n")),
            sorted(staging.split("\nif(TARGET yae_reconcile_staging AND TARGET ")), suffix)


if __name__ == "__main__":
    expected = subprocess.check_output(["git", "show", "HEAD:CMakeLists.txt"], text=True)
    if declarations(expected) != declarations(Path("CMakeLists.txt").read_text()):
        raise SystemExit("Root CMake declarations changed. Review git diff after yae configure.")
