"""Package the Godot projects with the matching official editor and release templates."""
import argparse
from pathlib import Path
import shutil
import subprocess
import zipfile


def pack(editor, templates, scenes, out):
    project = scenes.resolve() / "godot"
    out = out.resolve()
    out.mkdir(parents=True, exist_ok=False)
    targets = {"windows": "Windows Desktop", "web": "Web", "linux": "Linux"}
    presets = []
    for i, (name, platform) in enumerate(targets.items()):
        presets.append(f"""[preset.{i}]
name="{name}"
platform="{platform}"
runnable=true
export_filter="all_resources"
include_filter=""
exclude_filter=""
script_export_mode=2
[preset.{i}.options]
variant/thread_support=false
""")
    (project / "export_presets.cfg").write_text("\n".join(presets))
    def run(*options):
        with (out / "export.log").open("ab") as log:
            subprocess.run([editor, "--headless", "--path", project, *options], stdout=log,
                           stderr=subprocess.STDOUT, timeout=180, check=True)
    # Export performs the editor scan. These scenes use only built-in resources.
    for name in targets:
        folder = out / name
        template = templates / {"web":"web_nothreads_release.zip","windows":"windows_release_x86_64.exe",
                                "linux":"linux_release.x86_64"}[name]
        if not template.exists():
            continue
        folder.mkdir()
        if name == "web":
            with zipfile.ZipFile(template) as archive:
                for file in ("godot.js", "godot.wasm", "godot.audio.worklet.js", "godot.audio.position.worklet.js"):
                    if file in archive.namelist():
                        archive.extract(file, folder)
        else:
            target = folder / ("godot.exe" if name == "windows" else "godot.x86_64")
            shutil.copyfile(template, target)
            target.chmod(0o755)
        run("--export-pack", name, folder / "godot.pck")
        if (folder / "godot.pck").stat().st_size < 1024:
            raise RuntimeError(f"Empty {name} pack")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    for arg in ("editor","templates","scenes","output"):
        parser.add_argument(arg, type=Path)
    args = parser.parse_args()
    pack(args.editor.resolve(), args.templates, args.scenes, args.output)
