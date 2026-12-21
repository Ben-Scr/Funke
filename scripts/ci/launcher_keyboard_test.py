"""Verify that typing and submitting Rename works immediately in a packaged launcher."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile

from application_smoke_test import stage_editor_project


def check_rename(binary: Path) -> None:
    with tempfile.TemporaryDirectory(prefix="Funke Launcher ") as directory, stage_editor_project(binary) as project:
        root = Path(directory).resolve()
        registry = root / "Funke/Launcher/launcher.json"
        registry.parent.mkdir(parents=True)
        registry.write_text(json.dumps([{"name": "Original", "path": project, "lastOpened": ""}]), encoding="utf-8")
        script = root / "rename.json"
        script.write_text(json.dumps({"steps": [
            {"at": 1.0, "text": "Renamed"},
            {"at": 1.4, "key": "Enter", "action": "press"},
        ]}), encoding="utf-8")
        env = {k: v for k, v in os.environ.items() if not k.startswith("FUNKE_LAUNCHER_")}
        env.update(FUNKE_USER_DATA_ROOT=str(root), FUNKE_LAUNCHER_DIALOG="rename")
        subprocess.run([binary, "--background", f"--input-script={script}", "--quit-at=2s"],
                       env=env, cwd=root, check=True, timeout=45)
        entries = json.loads(registry.read_text(encoding="utf-8"))
        if len(entries) != 1 or entries[0]["name"] != "Renamed" or not Path(entries[0]["path"]).samefile(project):
            raise RuntimeError(f"Rename failed in {binary.name}: {entries!r}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--binary", required=True, type=Path)
    check_rename(parser.parse_args().binary.resolve(strict=True))
