"""Derives the redesign copy's two build projects from the generated ones, so it never writes to the real editor's outputs.

Run again after premake regenerated the originals. Outputs: bin/Release-windows-x86_64/Funke-Editor-Redesign and
Pkg.Funke.UI.Native-Redesign.
"""
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent


def swap(text, old, new, at_least=1):
    count = text.count(old)
    if count < at_least:
        raise SystemExit(f"expected '{old}' in the generated project")
    return text.replace(old, new)


def read(path):
    return path.read_bytes().decode("utf-8-sig").replace("\r\n", "\n")


def write(path, text):
    path.write_bytes(b"\xef\xbb\xbf" + text.replace("\n", "\r\n").encode("utf-8"))


package = read(ROOT / "premake/generated/Pkg.Funke.UI.Native/Pkg.Funke.UI.Native.vcxproj")
package = swap(package, "..\\..\\..\\packages\\Funke.UI\\", "")
package = swap(package, "..\\..\\..\\", "..\\..\\")
package = swap(package, "../../../", "../../")
package = swap(package, "/packages/Funke.UI\"", "/Funke-UIEditor-Redesign/Funke.UI\"")
package = swap(package, "\\Pkg.Funke.UI.Native\\", "\\Pkg.Funke.UI.Native-Redesign\\")
package = swap(package, "/Pkg.Funke.UI.Native/", "/Pkg.Funke.UI.Native-Redesign/")
package = swap(package, "\\Pkg.Funke.UI.Native$(FunkeIntDirSuffix)", "\\Pkg.Funke.UI.Native-Redesign$(FunkeIntDirSuffix)")
package = swap(package, "{0F175082-7B78-2D90-04E6-73427046644F}", "{0F175082-7B78-2D90-04E6-73427046D351}")
# References in the generated project are relative to premake/generated/<name>.
package = package.replace('ProjectReference Include="..\\..\\..\\', 'ProjectReference Include="..\\..\\')
package = package.replace('ProjectReference Include="..\\', 'ProjectReference Include="..\\..\\premake\\generated\\') \
    .replace('premake\\generated\\..\\', '')
write(HERE / "Funke.UI/Pkg.Funke.UI.Native.vcxproj", package)

editor = read(ROOT / "Funke-UIEditor/Funke-Editor.vcxproj")
editor = swap(editor, "\\Funke-Editor\\", "\\Funke-Editor-Redesign\\")
editor = editor.replace("/Funke-Editor\\", "/Funke-Editor-Redesign\\").replace("/Funke-Editor/", "/Funke-Editor-Redesign/")
editor = swap(editor, "\\Funke-Editor$(FunkeIntDirSuffix)", "\\Funke-Editor-Redesign$(FunkeIntDirSuffix)")
editor = swap(editor, "..\\packages\\Funke.UI\\include", "Funke.UI\\include")
editor = swap(editor, "..\\premake\\generated\\Pkg.Funke.UI.Native\\Pkg.Funke.UI.Native.vcxproj", "Funke.UI\\Pkg.Funke.UI.Native.vcxproj")
editor = swap(editor, "\\Pkg.Funke.UI.Native\\Pkg.Funke.UI.Native.dll\"", "\\Pkg.Funke.UI.Native-Redesign\\Pkg.Funke.UI.Native.dll\"")
editor = swap(editor, "{0F175082-7B78-2D90-04E6-73427046644F}", "{0F175082-7B78-2D90-04E6-73427046D351}")
write(HERE / "Funke-Editor.vcxproj", editor)
print("projects written")
