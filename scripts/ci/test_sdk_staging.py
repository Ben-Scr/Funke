from __future__ import annotations

import importlib.util
import json
import os
import shutil
import subprocess
import sys
import tempfile
import unittest
from contextlib import redirect_stderr, redirect_stdout
from io import StringIO
from pathlib import Path
from unittest import mock


SCRIPTS = Path(__file__).resolve().parents[1]
SPEC = importlib.util.spec_from_file_location("copy_engine_sdk", SCRIPTS / "CopyEngineSdk.py")
assert SPEC and SPEC.loader
sdk_script = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(sdk_script)


class SdkStagingTests(unittest.TestCase):
    def setUp(self) -> None:
        self.temporary = tempfile.TemporaryDirectory(prefix="funke sdk staging ")
        self.addCleanup(self.temporary.cleanup)
        self.base = Path(self.temporary.name)
        self.root = self.base / "engine"
        system = "windows" if os.name == "nt" else ("macosx" if sdk_script.IS_MAC else "linux")
        self.bin_dir = self.root / "bin" / f"Release-{system}-x86_64"
        self.sdk = self.base / "bundle" / "EngineSDK"
        self.dotnet = self.base / "dotnet"

    def write(self, path: Path, text: str = "fixture") -> None:
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text, encoding="utf-8")

    def sources(self) -> None:
        for relative in (
            "Funke-Engine/src/Core.hpp", "Funke-Engine/src/Scripting/NativeMembers.cmake", "templates/starter/project.json",
            "Funke-ScriptCore/Funke-ScriptCore.csproj", "build/BuildMetadata.json",
            f"vendor/bin/premake5{sdk_script.EXE}", "scripts/BuildProjectPackages.ps1",
        ):
            self.write(self.root / relative)
        self.write(self.root / "build/BuildMetadata.json", json.dumps({"version": "2026.1.0-beta.1"}))
        self.write(self.root / "Funke-Engine/src/Engine.cpp", "must not ship")
        for name in ("project-packages.lua", "package-loader.lua", "fix_csharp_platforms.lua", "architecture.lua", "compat.lua"):
            self.write(self.root / "premake" / name)
        for name in ("NewPackage.py", "RemovePackage.py", "BumpPackageVersion.py", "WriteNativeAbi.py"):
            self.write(self.root / "scripts" / "packages" / name)
        for relative, _, name in sdk_script.LICENSES:
            self.write(self.root / relative / name)
        self.write(self.root / "External/dawn/third_party/example/LICENSE")
        self.write(self.root / "External/dawn/third_party/abseil-cpp/LICENSE")
        self.write(self.root / "External/dawn/third_party/directx-shader-compiler/LICENSE")
        self.write(self.root / "External/box2d/include/box2d.h", "current Box2D")
        self.write(self.root / "External/glad/include/glad/glad.h", "retired Glad")
        for name in ("LICENSE.txt", "ThirdPartyNotices.txt", "dotnet.exe"):
            self.write(self.dotnet / name)
        self.write(self.bin_dir / "Funke-Editor" / f"Funke-Editor{sdk_script.EXE}")
        for name in (f"Funke-Runtime{sdk_script.EXE}", sdk_script.ENGINE_LIB, sdk_script.SDL_LIB, "nethost.dll"):
            self.write(self.bin_dir / "Funke-Runtime" / name)
        if sdk_script.DAWN_LIB:
            self.write(self.bin_dir / "Funke-Runtime" / sdk_script.DAWN_LIB)
        if sdk_script.IS_MAC:
            self.write(self.bin_dir / "Funke-Runtime/libnethost.dylib")
        if sdk_script.IS_MAC:
            self.write(self.bin_dir / "Funke-Runtime/libnethost.dylib")
        self.write(self.bin_dir / "Funke-Runtime/FunkeAssets/marker.txt")
        for name in sdk_script.SCRIPT_CORE_RUNTIME_FILES:
            self.write(self.bin_dir / "Funke-ScriptCore" / name)
        for name in (f"Funke-PackageTool{sdk_script.EXE}", "Funke-PackageTool.dll", "Funke-PackageTool.runtimeconfig.json", "Funke-PackageTool.deps.json"):
            self.write(self.bin_dir / "Funke-PackageTool" / name)
        for name in (sdk_script.ENGINE_LIB, "Funke-Engine.lib"):
            self.write(self.bin_dir / "Funke-Engine" / name)

    def seed_retired(self) -> None:
        for name in ("Index-Physics", "Funke-Physics"):
            self.write(self.sdk / "External" / name / "include" / "PhysicsWorld.hpp", "stale")
        self.write(self.sdk / "External/glad/include/glad/glad.h", "stale")
        self.write(self.sdk / "Index-Engine/src/Physics/IndexPhysicsWorld.hpp", "retired engine snapshot")
        self.write(self.sdk / "Funke-Engine/src/Physics/IndexPhysicsWorld.hpp", "stale")
        self.write(self.sdk / "Funke-Engine/src/Components/Physics/FastBody2DComponent.hpp", "stale")
        self.write(self.sdk / "External/custom/include/Keep.hpp", "keep")
        self.write(self.sdk / "packages/Funke.Physics/Keep.hpp", "optional package")

    def run_python(self, *options: str) -> None:
        with (
            mock.patch.object(sys, "argv", [str(SCRIPTS / "CopyEngineSdk.py"), str(self.sdk), str(self.root), str(self.bin_dir), *options]),
            redirect_stdout(StringIO()), redirect_stderr(StringIO()),
        ):
            self.assertEqual(sdk_script.main(), 0)

    def run_windows(self) -> subprocess.CompletedProcess[str]:
        args = [os.environ.get("COMSPEC", "cmd.exe"), "/d", "/c", str(SCRIPTS / "CopyEngineSdk.bat"),
                str(self.sdk), str(self.root), str(self.bin_dir)]
        env = {**os.environ, "PATH": str(self.dotnet) + os.pathsep + os.environ.get("PATH", "")}
        return subprocess.run(args, env=env, capture_output=True, text=True, timeout=60)

    def assert_clean(self) -> None:
        for name in ("Index-Physics", "Funke-Physics", "glad"):
            self.assertFalse(os.path.lexists(self.sdk / "External" / name))
        self.assertFalse(os.path.lexists(self.sdk / "Index-Engine"))
        self.assertFalse((self.sdk / "Funke-Engine/src/Physics/IndexPhysicsWorld.hpp").exists())
        self.assertFalse((self.sdk / "Funke-Engine/src/Components/Physics/FastBody2DComponent.hpp").exists())
        self.assertEqual((self.sdk / "Funke-Engine/src/Core.hpp").read_text(), "fixture")
        self.assertEqual((self.sdk / "Funke-Engine/src/Scripting/NativeMembers.cmake").read_text(), "fixture")
        self.assertEqual((self.sdk / "External/box2d/include/box2d.h").read_text(), "current Box2D")
        self.assertEqual((self.sdk / "External/custom/include/Keep.hpp").read_text(), "keep")
        self.assertEqual((self.sdk / "packages/Funke.Physics/Keep.hpp").read_text(), "optional package")
        self.assertFalse((self.sdk / "Funke-Engine/src/Engine.cpp").exists())
        self.assertFalse((self.sdk / "Funke-ScriptCore/Funke-ScriptCore.csproj").exists())
        manifest = json.loads((self.sdk / "FunkeSDK.json").read_text())
        self.assertFalse(manifest["capabilities"]["sourceBuild"])

    def test_every_staged_notice_is_required_by_the_distribution_validator(self) -> None:
        staged = {f"{folder}/{name}" for _, folder, name in sdk_script.LICENSES}
        required = {name for name in sdk_script.sdk_manifest.RUNTIME_LICENSES
                    if not name.startswith("Dawn-Third-Party/")}
        self.assertEqual(staged, required)

    def test_notices_come_from_the_repository_not_the_build_machine(self) -> None:
        self.sources()
        self.write(self.root / "vendor/licenses/DotNet/LICENSE.txt", "pinned MIT")
        self.write(self.dotnet / "LICENSE.txt", "MICROSOFT .NET LIBRARY")
        self.write(self.root / "vendor/licenses/Premake/LICENSE.txt", "pinned Premake")
        self.write(self.root / "scripts/unicode/UNICODE-LICENSE.txt", "Unicode notice")
        with mock.patch("os.environ", {**os.environ, "DOTNET_ROOT": str(self.dotnet)}):
            self.run_python()
        for licenses in (self.sdk / "Licenses", self.sdk / "Runtime-Development/Licenses"):
            self.assertEqual((licenses / "DotNet/LICENSE.txt").read_text(encoding="utf-8"), "pinned MIT")
            self.assertEqual((licenses / "Premake/LICENSE.txt").read_text(encoding="utf-8"), "pinned Premake")
            self.assertEqual((licenses / "Unicode/UNICODE-LICENSE.txt").read_text(encoding="utf-8"), "Unicode notice")

    def test_engine_packages_ship_as_sources_without_build_outputs(self) -> None:
        self.sources()
        self.write(self.root / "packages/Funke.UI/funke-package.lua", "return { name = 'Funke.UI' }")
        self.write(self.root / "packages/Funke.UI/src/Document.cpp", "source")
        self.write(self.root / "packages/Funke.UI/tests/DocumentTests.cpp", "test")
        self.write(self.root / "packages/Funke.UI.CSharp/funke-package.lua", "return { name = 'Funke.UI.CSharp' }")
        self.write(self.root / "packages/Funke.UI.CSharp/Source/Package.cs", "managed")
        self.write(self.root / "packages/Funke.UI.CSharp/obj/project.assets.json", "build output")
        self.write(self.root / "packages/Funke.UI.CSharp/Bin/Windows-x64/Prebuilt.dll", "prebuilt")
        self.write(self.root / "packages/Notes/readme.txt", "not a package")
        self.write(self.sdk / "packages/Funke.UI/src/Removed.cpp", "stale")
        self.write(self.sdk / "packages/Funke.Physics/Keep.hpp", "optional package")
        self.run_python()
        packages = self.sdk / "packages"
        self.assertEqual((packages / "Funke.UI/src/Document.cpp").read_text(), "source")
        self.assertEqual((packages / "Funke.UI.CSharp/Source/Package.cs").read_text(), "managed")
        self.assertEqual((packages / "Funke.UI.CSharp/Bin/Windows-x64/Prebuilt.dll").read_text(), "prebuilt")
        self.assertTrue((packages / "Funke.UI.CSharp/funke-package.lua").is_file())
        self.assertFalse((packages / "Funke.UI/tests").exists())
        self.assertFalse((packages / "Funke.UI.CSharp/obj").exists())
        self.assertFalse((packages / "Funke.UI/src/Removed.cpp").exists())
        self.assertFalse((packages / "Notes").exists())
        self.assertEqual((packages / "Funke.Physics/Keep.hpp").read_text(), "optional package")

    def test_only_native_packages_with_reuse_metadata_are_staged_and_pruned(self) -> None:
        self.sources()
        target = "Pkg.Funke.UI.Native"
        library = self.bin_dir / target / (target + ".dll")
        metadata = library.with_suffix(".dll.funkeabi")
        self.write(library)
        self.write(metadata, "schema=1\nreuse_sha256=" + "a" * 64)
        self.run_python()
        staged = self.sdk / "bin" / self.bin_dir.name / target
        self.assertEqual((staged / library.name).read_bytes(), library.read_bytes())
        self.assertEqual((staged / metadata.name).read_bytes(), metadata.read_bytes())
        self.write(metadata, "schema=1\n")
        self.run_python()
        self.assertFalse(staged.exists())

    def test_python_staging_prunes_only_retired_dependencies_and_repeats(self) -> None:
        self.sources()
        self.seed_retired()
        self.run_python()
        self.assert_clean()
        self.run_python()
        self.assert_clean()

    def test_restaging_copies_changed_files_and_drops_files_no_longer_staged(self) -> None:
        self.sources()
        self.run_python()
        self.write(self.root / "Funke-Engine/src/Core.hpp", "edited header")
        (self.root / "templates/starter/project.json").unlink()
        self.write(self.root / "templates/starter/scene.json")
        self.write(self.sdk / "Runtime-Development/left-by-a-game.log", "stale")
        self.write(self.sdk / "Licenses/Retired/LICENSE", "stale")
        self.run_python()
        self.assertEqual((self.sdk / "Funke-Engine/src/Core.hpp").read_text(), "edited header")
        self.assertFalse((self.sdk / "templates/starter/project.json").exists())
        self.assertTrue((self.sdk / "templates/starter/scene.json").exists())
        self.assertFalse((self.sdk / "Runtime-Development/left-by-a-game.log").exists())
        self.assertFalse((self.sdk / "Licenses/Retired").exists())
        self.assertTrue((self.sdk / "Runtime-Development/FunkeAssets/marker.txt").exists())

    def test_a_changed_header_is_newer_than_objects_built_from_the_previous_one(self) -> None:
        source, staged = Path(self.temporary.name) / "source.hpp", Path(self.temporary.name) / "staged.hpp"
        source.write_text("struct A { int X; };")
        sdk_script.copy_file(source, staged, compiled=True)
        os.utime(staged, (2_000, 2_000))
        source.write_text("struct A { int X, Y; };")
        os.utime(source, (1_000, 1_000))
        sdk_script.copy_file(source, staged, compiled=True)
        self.assertEqual(staged.read_text(), source.read_text())
        self.assertGreater(staged.stat().st_mtime, 2_000)

        stamped = staged.stat().st_mtime_ns
        sdk_script.copy_file(source, staged, compiled=True)
        self.assertEqual(staged.stat().st_mtime_ns, stamped)

    @unittest.skipUnless(os.name == "nt", "Windows SDK staging")
    def test_windows_staging_prunes_only_retired_dependencies_and_repeats(self) -> None:
        self.sources()
        self.seed_retired()
        for _ in range(2):
            result = self.run_windows()
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            self.assert_clean()

    def directory_link(self, link: Path, target: Path) -> None:
        link.parent.mkdir(parents=True, exist_ok=True)
        if os.name == "nt":
            command = "New-Item -ItemType Junction -Path $env:FUNKE_TEST_LINK -Target $env:FUNKE_TEST_TARGET | Out-Null"
            result = subprocess.run(
                ["powershell.exe", "-NoProfile", "-NonInteractive", "-Command", command],
                env={**os.environ, "FUNKE_TEST_LINK": str(link), "FUNKE_TEST_TARGET": str(target)},
                capture_output=True, text=True, timeout=20,
            )
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            self.addCleanup(os.rmdir, link)
        else:
            link.symlink_to(target, target_is_directory=True)
            self.addCleanup(link.unlink)

    def escaped_tree(self, position: str) -> Path:
        outside = self.base / "outside"
        self.write(outside / "Index-Physics/include/Keep.hpp", "outside")
        if position == "external":
            link = self.sdk / "External"
        elif position == "dependency":
            link = self.sdk / "External/Index-Physics"
        elif position == "engine":
            link = self.sdk / "Index-Engine"
        else:
            link = self.sdk / "External/Index-Physics/include/linked"
        self.directory_link(link, outside)
        return outside / "Index-Physics/include/Keep.hpp"

    def test_python_refuses_external_dependency_and_nested_links(self) -> None:
        for position in ("external", "dependency", "nested", "engine"):
            with self.subTest(position=position):
                self.sdk = self.base / position / "EngineSDK"
                sentinel = self.escaped_tree(position)
                with self.assertRaises(sdk_script.SdkError):
                    sdk_script.prune_retired_dependencies(self.sdk)
                self.assertEqual(sentinel.read_text(), "outside")

    def test_binary_restaging_removes_native_payload_and_does_not_advertise_missing_runtime(self) -> None:
        self.sources()
        self.seed_retired()
        self.run_python()
        self.write(self.sdk / "Runtime-Dist/Funke-Runtime.exe", "obsolete runtime")
        self.run_python("--binary-only")
        for name in ("Funke-Engine", "External", "bin", "Runtime-Dist"):
            self.assertFalse((self.sdk / name).exists())
        manifest = json.loads((self.sdk / "FunkeSDK.json").read_text())
        self.assertEqual(manifest["runtimes"], {"Development": "Runtime-Development"})
        self.assertFalse(manifest["capabilities"]["nativeDevelopment"])
        self.assertEqual((self.sdk / "packages/Funke.Physics/Keep.hpp").read_text(), "optional package")

    def test_release_variant_is_explicit_and_pruned_on_restage(self) -> None:
        self.sources()
        variant = "v2-2d-physics2d-notextshaping"
        dist = self.bin_dir.with_name(self.bin_dir.name.replace("Release-", "Dist-"))
        with self.assertRaisesRegex(sdk_script.SdkError, "Missing requested runtime"):
            self.run_python("--release-variant", variant)
        shutil.copytree(self.bin_dir / "Funke-ScriptCore", dist / "Funke-ScriptCore")
        runtime = dist.with_name(dist.name + "-" + variant) / "Funke-Runtime"
        shutil.copytree(self.bin_dir / "Funke-Runtime", runtime)
        self.write(runtime / sdk_script.ENGINE_LIB, "reduced")
        self.run_python("--release-variant", variant)
        manifest = json.loads((self.sdk / "FunkeSDK.json").read_text())
        staged = self.sdk / manifest["runtimeVariants"][variant]["Release"]
        self.assertEqual((staged / sdk_script.ENGINE_LIB).read_text(), "reduced")
        self.run_python()
        self.assertFalse(staged.exists())
        self.assertNotIn("runtimeVariants", json.loads((self.sdk / "FunkeSDK.json").read_text()))

    def test_incomplete_runtime_is_not_advertised_as_ready(self) -> None:
        self.sources()
        (self.bin_dir / "Funke-Runtime" / sdk_script.SDL_LIB).unlink()
        with self.assertRaisesRegex(sdk_script.SdkError, "required file missing"):
            self.run_python()
        self.assertFalse((self.sdk / "FunkeSDK.json").exists())

    @unittest.skipUnless(os.name == "nt", "Windows SDK staging")
    def test_windows_refuses_external_dependency_and_nested_links(self) -> None:
        self.sources()
        for position in ("external", "dependency", "nested", "engine"):
            with self.subTest(position=position):
                self.sdk = self.base / position / "EngineSDK"
                sentinel = self.escaped_tree(position)
                result = self.run_windows()
                self.assertNotEqual(result.returncode, 0, result.stdout + result.stderr)
                self.assertIn("linked SDK dependency", result.stderr)
                self.assertEqual(sentinel.read_text(), "outside")
                self.assertFalse((self.sdk.parent / f"Funke-Editor{sdk_script.EXE}").exists())

    def test_python_refuses_links_inside_owned_trees_before_deleting(self) -> None:
        self.sources()
        outside = self.base / "outside"
        self.write(outside / "Keep.hpp", "outside")
        self.directory_link(self.sdk / "Funke-Engine/src/linked", outside)
        with self.assertRaisesRegex(ValueError, "link or reparse point"):
            self.run_python()
        self.assertEqual((outside / "Keep.hpp").read_text(), "outside")

    def test_python_removal_failure_stops_staging(self) -> None:
        self.seed_retired()
        with mock.patch.object(shutil, "rmtree", side_effect=PermissionError("locked")):
            with self.assertRaisesRegex(sdk_script.SdkError, "locked"):
                self.run_python()
        self.assertFalse((self.sdk.parent / f"Funke-Editor{sdk_script.EXE}").exists())


if __name__ == "__main__":
    unittest.main()
