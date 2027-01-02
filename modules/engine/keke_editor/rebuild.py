"""Rebuild the gameplay archive only if the running editor's dependencies are current."""

import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile


def ninja(*args):
    return subprocess.check_output(["ninja", *args], text=True)


def targets(slug):
    editor = slug + "_editor"
    graph = ninja("-t", "graph", editor)
    objects = set(re.findall(r'label="([^"]+\.o)"', graph))
    config = Path(editor + ".sources").read_text().splitlines()
    game = config[1]
    if not any(f"/CMakeFiles/{game}.dir/" in obj for obj in objects):
        raise RuntimeError("Cannot identify the gameplay target. Rebuild and restart the editor.")
    gameplay = {obj for obj in objects if f"/CMakeFiles/{game}.dir/" in obj}
    return game, objects - gameplay, gameplay


def rebuild(slug, pid, check_only=False):
    game, resident, _ = targets(slug)
    built = Path(f"/proc/{pid}/exe").stat().st_mtime_ns

    def check():
        records = {block.split(": #deps ", 1)[0]: block.splitlines()
                   for block in ninja("-t", "deps").split("\n\n") if ": #deps " in block}
        config = Path(slug + "_editor.sources")
        inputs = {"CMakeCache.txt", config, *config.read_text().splitlines()[2:]}
        for obj in resident:
            record = records.get(obj)
            if not record or "(VALID)" not in record[0]:
                raise RuntimeError(f"Missing build information for {obj}. Rebuild and restart the editor.")
            inputs.add(obj)
            inputs.update(line.strip() for line in record[1:])
        for path in inputs:
            if not os.path.isfile(path) or os.stat(path).st_mtime_ns > built:
                raise RuntimeError(f"Rebuild and restart the editor. Changed input: {path}")

    check()
    if check_only:
        return
    subprocess.run(["ninja", game], stdout=sys.stderr, check=True)
    # Ninja may regenerate its graph when sources are added, removed or renamed.
    current_game, current_resident, gameplay = targets(slug)
    if current_game != game or current_resident != resident:
        raise RuntimeError("Editor dependencies changed. Rebuild and restart the editor.")
    check()
    # Give the unwinder one set of non-overlapping records for the generation.
    with tempfile.TemporaryDirectory(dir=".") as directory:
        output = Path(directory) / "gameplay.o"
        subprocess.run(["ld.bfd", "-r", "-o", output, *sorted(gameplay)], check=True)
        check()
        output.replace(f"gameplay-{pid}.o")
    for obj in sorted(gameplay):
        print("object:", Path(obj).resolve())


if __name__ == "__main__":
    try:
        rebuild(sys.argv[1], int(sys.argv[2]), sys.argv[3:] == ["--check-only"])
    except (OSError, RuntimeError, subprocess.CalledProcessError) as error:
        sys.exit(str(error))
