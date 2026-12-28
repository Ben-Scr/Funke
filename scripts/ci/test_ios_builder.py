"""Evidence: unit_mock. Build orchestration without Xcode, signing or device qualification."""

from contextlib import ExitStack
import importlib.util
import json
import plistlib
import shutil
import subprocess
from pathlib import Path
import sys
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import patch


ROOT = Path(__file__).resolve().parents[2]
SPEC = importlib.util.spec_from_file_location(
    "funke_ios_builder_tests", ROOT / "platforms/Funke.Platform.iOS/Builder/build.py")
ios = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(ios)


class BundleMetadataTests(unittest.TestCase):
    @unittest.skipUnless(shutil.which("cmake"), "needs CMake")
    def test_plist_text_and_orientation_elements(self):
        ios_root = ROOT / "platforms/Funke.Platform.iOS"
        with tempfile.TemporaryDirectory() as work:
            folder = Path(work)
            script = folder / "test.cmake"
            script.write_text("""
set(FUNKE_APP_NAME "R&D <猫>")
set(FUNKE_VERSION "1.2 & <beta>")
set(FUNKE_BUILD_NUMBER "73")
set(FUNKE_BUNDLE_ID "com.example.game")
set(FUNKE_IOS_ORIENTATIONS "<string>UIInterfaceOrientationLandscapeLeft</string>")
include("${ios}/Native/BundleMetadata.cmake")
set(MACOSX_BUNDLE_BUNDLE_NAME "${FUNKE_PLIST_APP_NAME}")
set(MACOSX_BUNDLE_SHORT_VERSION_STRING "${FUNKE_PLIST_VERSION}")
set(MACOSX_BUNDLE_BUNDLE_VERSION "${FUNKE_PLIST_BUILD_NUMBER}")
foreach(name Info VisionInfo)
    configure_file("${ios}/Template/${name}.plist.in" "${name}.plist")
endforeach()
""", encoding="utf-8")
            subprocess.run(["cmake", f"-Dios={ios_root.as_posix()}", "-P", str(script)], cwd=folder, check=True)
            for name in ("Info", "VisionInfo"):
                info = plistlib.loads((folder / f"{name}.plist").read_bytes())
                self.assertEqual(info["CFBundleName"], "R&D <猫>")
                self.assertEqual(info["CFBundleDisplayName"], info["CFBundleName"])
                self.assertEqual(info["CFBundleShortVersionString"], "1.2 & <beta>")
                self.assertEqual(info["CFBundleVersion"], "73")
                if name == "Info":
                    for key in ("UISupportedInterfaceOrientations", "UISupportedInterfaceOrientations~ipad"):
                        self.assertEqual(info[key], ["UIInterfaceOrientationLandscapeLeft"])


class IOSBuilderTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(prefix="Funke iOS Grüße ")
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)
        self.content = self.root / "content"
        self.content.mkdir()
        (self.content / "project.json").write_text(
            json.dumps({"mobileOrientation": "LandscapeLeft"}), encoding="utf-8")
        (self.content / "Funke-ScriptCore.dll").write_bytes(b"core fixture")
        framework = self.root / "System.Private.CoreLib.dll"
        framework.write_bytes(b"framework fixture")
        self.request = ios.BuildRequest(
            engine_root=self.root / "engine", project_root=self.root / "project",
            project_name="MyGame", content_dir=self.content, output_dir=self.root / "output",
            configuration="Release", app_name="My Game", app_id="com.example.game",
            version="1.2.3", company="Example", icon_path=None, entity_bits=24,
            modules=["Funke.2D"])
        self.commands = []
        self.stack = ExitStack()
        self.addCleanup(self.stack.close)
        pack = SimpleNamespace(native_dir=self.root / "mono-native", framework_assemblies=lambda: [framework])
        self.mono_fetches = []
        self.stack.enter_context(patch.dict(sys.modules, {"mono_runtime": SimpleNamespace(
            fetch_runtime_pack=lambda rid: self.mono_fetches.append(rid) or pack)}))
        for name, value in {
            "find_ninja": self.root / "ninja", "find_cmake": self.root / "cmake",
            "_find_mono_package": ROOT / "platforms/Funke.ScriptRuntime.Mono",
            "build_sdl3": self.root / "sdl", "build_dawn": SimpleNamespace(
                library=self.root / "dawn.a", include_dirs=[self.root / "dawn-include"]),
            "prepare_native_packages": SimpleNamespace(json_path=self.root / "packages.json"),
        }.items():
            self.stack.enter_context(patch.object(ios, name, return_value=value))
        self.stack.enter_context(patch.object(ios.platform, "system", return_value="Darwin"))
        self.stack.enter_context(patch.object(ios, "platform_cache", return_value=self.root / "work"))
        for name in ("set_log_file", "emit_log", "emit_progress"):
            self.stack.enter_context(patch.object(ios, name))
        self.runner = self.stack.enter_context(patch.object(ios, "run", side_effect=self.run_tool))

    def run_tool(self, command, **kwargs):
        self.commands.append(command)
        if "-G" in command:
            project = Path(command[command.index("-B") + 1])
            (project / "FunkeIOSPlayer.xcodeproj").mkdir(parents=True, exist_ok=True)

    def test_unsigned_project_keeps_request_settings_and_stages_managed_runtime(self):
        result = ios.build(self.request)
        self.assertTrue((result / "FunkeIOSPlayer.xcodeproj").is_dir())
        self.assertEqual(len(self.commands), 1, "Unsigned builds must not invoke xcodebuild/signing")
        command = self.commands[0]
        for argument in ("-DFUNKE_ENGINE_MODULES=Funke.2D", "-DFUNKE_ENTITY_BITS=24",
                         "-DFUNKE_BUNDLE_ID=com.example.game", "-DFUNKE_VERSION=1.2.3"):
            self.assertIn(argument, command)
        self.assertIn("-DFUNKE_IOS_ORIENTATIONS=<string>UIInterfaceOrientationLandscapeRight</string>", command)
        managed = self.root / "work/managed"
        self.assertEqual((managed / "Funke-ScriptCore.dll").read_bytes(), b"core fixture")
        self.assertEqual((managed / "System.Private.CoreLib.dll").read_bytes(), b"framework fixture")

    def test_unsigned_content_survives_staging_removal_and_publish(self):
        import shutil
        project = ios.build(self.request)
        shutil.rmtree(self.content)
        published = self.root / "published"
        shutil.move(str(self.request.output_dir), published)
        exported = published / project.name
        self.assertTrue((exported / "Content/project.json").is_file())
        self.assertEqual((exported / "Content/Funke-ScriptCore.dll").read_bytes(), b"core fixture")
        self.assertTrue((exported / "Managed/System.Private.CoreLib.dll").is_file())
        self.assertIn("-DFUNKE_CONTENT_DIR=$(PROJECT_DIR)/Content", self.commands[0])
        self.assertIn("-DFUNKE_MANAGED_DIR=$(PROJECT_DIR)/Managed", self.commands[0])

    def test_native_apple_projects_select_the_target_sdk_and_script_sources(self):
        self.request.native_scripts = True
        self.request.native_defines = ["GAME_FEATURE"]
        self.request.scripting = []
        for vision, system, sdk in [(False, "iOS", "iphoneos"), (True, "visionOS", "xros")]:
            self.request.output_dir = self.root / system
            ios.build(self.request, vision=vision)
            command = self.commands[-1]
            self.assertIn(f"-DCMAKE_SYSTEM_NAME={system}", command)
            self.assertIn(f"-DCMAKE_OSX_SYSROOT={sdk}", command)
            self.assertIn("-DFUNKE_NATIVE_SCRIPT_ROOT=" + self.request.project_root.resolve().as_posix(), command)
            self.assertIn("-DFUNKE_NATIVE_SCRIPT_DEFINES=GAME_FEATURE", command)
            self.assertIn("-DFUNKE_MONO_PACKAGE=", command)

    def test_visionos_rejects_managed_projects_without_a_runtime(self):
        with self.assertRaisesRegex(ios.BuilderError, "C# module"):
            ios.build(self.request, vision=True)
        self.runner.assert_not_called()

    def test_build_without_csharp_links_and_stages_no_mono(self):
        self.request.scripting = ["bolt"]
        project = ios.build(self.request)
        self.assertEqual(self.mono_fetches, [])
        command = self.commands[0]
        self.assertIn("-DFUNKE_MONO_PACKAGE=", command)
        self.assertIn("-DFUNKE_MONO_PACK_NATIVE=", command)
        self.assertIn("-DFUNKE_SCRIPT_LANGUAGES=bolt", command)
        self.assertFalse((self.root / "work/managed").exists())
        self.assertFalse((project / "Managed").exists())

    def test_repeat_export_replaces_only_the_generated_content(self):
        old = self.content / "Scenes/old.scene"
        old.parent.mkdir()
        old.write_bytes(b"scene")
        project = ios.build(self.request)
        (project / "notes.txt").write_text("keep")
        old.rename(self.content / "Scenes/new.scene")
        (self.content / "Funke-ScriptCore.dll").unlink()
        self.request.scripting = []
        self.assertEqual(ios.build(self.request), project)
        self.assertFalse((project / "Content/Scenes/old.scene").exists())
        self.assertFalse((project / "Content/Funke-ScriptCore.dll").exists())
        self.assertEqual((project / "Content/Scenes/new.scene").read_bytes(), b"scene")
        self.assertEqual((project / "notes.txt").read_text(), "keep")

    def test_build_without_csharp_drops_assemblies_of_an_earlier_csharp_build(self):
        project = ios.build(self.request)
        self.assertTrue((project / "Managed/System.Private.CoreLib.dll").is_file())
        self.request.scripting = []
        self.assertEqual(ios.build(self.request), project)
        self.assertFalse((project / "Managed").exists())
        self.assertIn("-DFUNKE_SCRIPT_LANGUAGES=none", self.commands[-1])

    def test_signed_build_rejects_missing_app_instead_of_reporting_success(self):
        self.request.options["developmentTeam"] = "TEAM123"
        with self.assertRaisesRegex(ios.BuilderError, "without producing an .app"):
            ios.build(self.request)
        command = self.commands[-1]
        self.assertEqual(command[0], "xcodebuild")
        self.assertIn("DEVELOPMENT_TEAM=TEAM123", command)
        self.assertEqual(command[command.index("-configuration") + 1], "Release")

    def test_tool_failure_stops_before_signing(self):
        self.request.options["developmentTeam"] = "TEAM123"
        self.runner.side_effect = ios.BuilderError("CMake failed")
        with self.assertRaisesRegex(ios.BuilderError, "CMake failed"):
            ios.build(self.request)
        self.assertEqual(self.runner.call_count, 1)

    def test_non_macos_host_is_rejected_before_invoking_tools(self):
        with patch.object(ios.platform, "system", return_value="Windows"):
            with self.assertRaisesRegex(ios.BuilderError, "need a Mac"):
                ios.build(self.request)
        self.runner.assert_not_called()


if __name__ == "__main__":
    unittest.main()
