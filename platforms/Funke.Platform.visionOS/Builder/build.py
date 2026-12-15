"""visionOS uses the Apple player and Xcode project generator from the iOS package."""

from pathlib import Path
import runpy
import sys


def main():
    shared = Path(__file__).resolve().parents[2] / "Funke.Platform.iOS/Builder/build.py"
    if not shared.is_file():
        sys.exit("Install Funke.Platform.iOS alongside Funke.Platform.visionOS.")
    apple = runpy.run_path(str(shared))
    return apple["run_builder"](
        lambda: dict(apple["describe"](), platform="visionOS", displayName="visionOS (C++ preview)"),
        lambda root: apple["check"](root, vision=True),
        lambda request: apple["build"](request, vision=True))


if __name__ == "__main__":
    sys.exit(main())
