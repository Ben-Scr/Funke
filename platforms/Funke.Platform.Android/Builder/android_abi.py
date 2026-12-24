"""Which Android architectures (ABIs) this builder can produce, and the check that nothing else gets packaged.

SUPPORTED lists only ABIs whose exported game has run on a device. The others are known names with the reason they
are refused, so a wrong setting ends before the first compile instead of as a crash on the phone.
"""

from __future__ import annotations

import struct
from dataclasses import dataclass
from pathlib import Path

from funke_platform_sdk import BuilderError


@dataclass(frozen=True)
class Abi:
    name: str           # folder under lib/ in the APK and under jni/ in an AAR
    rid: str            # .NET runtime identifier of the Mono runtime pack
    triple: str         # clang / Mono AOT target
    bolt: str           # target name of the Bolt emitter
    elf_machine: int    # e_machine of its shared libraries
    elf_bits: int


SUPPORTED = {
    "arm64-v8a": Abi("arm64-v8a", "android-arm64", "aarch64-linux-android", "android-arm64", 183, 64),
}
DEFAULT = "arm64-v8a"

_UNSUPPORTED = {
    "x86_64": "it has not been built or run yet (Android emulators on PCs use it)",
    "armeabi-v7a": "the engine and its .NET runtime are built for 64-bit devices only",
    "x86": "the engine and its .NET runtime are built for 64-bit devices only",
    "riscv64": "there is no .NET runtime pack for it",
}
_MACHINES = {3: "x86", 40: "armeabi-v7a", 62: "x86_64", 183: "arm64-v8a", 243: "riscv64"}


def resolve(requested: str) -> Abi:
    """The ABI of the build profile's `abi` option (empty = default)."""
    names = [part.strip() for part in (requested or DEFAULT).split(",") if part.strip()]
    supported = ", ".join(SUPPORTED)
    for name in names:
        if name in SUPPORTED:
            continue
        reason = _UNSUPPORTED.get(name)
        raise BuilderError(f"Android architecture '{name}' is not supported" + (f": {reason}." if reason else ".")
                           + f" Set the build option 'abi' to {supported} or remove it.")
    if len(set(names)) != 1:
        raise BuilderError(f"The Android build option 'abi' must name one architecture ({supported}).")
    return SUPPORTED[names[0]]


def library_abi(path: Path) -> str:
    """The ABI an ELF shared library was built for, or a description of what the file is instead."""
    with path.open("rb") as file:
        header = file.read(20)
    if len(header) < 20 or header[:4] != b"\x7fELF":
        return "not an ELF library"
    machine = struct.unpack_from("<H" if header[5] == 1 else ">H", header, 18)[0]
    return _MACHINES.get(machine, f"ELF machine {machine}")


def verify_libraries(libraries: dict[str, Path], abi: Abi) -> None:
    """Every packaged library must match the folder it goes into; the loader only reports "not found" otherwise."""
    wrong = [f"{name} is {found} ({path})" for name, path in sorted(libraries.items())
             if (found := library_abi(path)) != abi.name]
    if wrong:
        raise BuilderError(f"Native libraries do not match the Android architecture {abi.name}:\n- " + "\n- ".join(wrong))
