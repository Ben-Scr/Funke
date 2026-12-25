"""Evidence: unit_mock. Fake compiler outputs; no real build or browser qualification."""

from contextlib import ExitStack
import importlib.util
import json
import os
from pathlib import Path
import sys
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import Mock, patch


ROOT = Path(__file__).resolve().parents[2]
SPEC = importlib.util.spec_from_file_location(
    "funke_web_builder_tests", ROOT / "platforms/Funke.Platform.Web/Builder/build.py")
web = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(web)


class WebBuilderTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(prefix="Funke Web Grüße ")
        self.addCleanup(self.temporary.cleanup)
        # resolve(): Windows runners hand out 8.3 temp paths (RUNNER~1) that the builder expands.
        self.root = Path(self.temporary.name).resolve()
        self.content = self.root / "content"
        self.content.mkdir()
        self.request = web.BuildRequest(
            engine_root=self.root / "engine", project_root=self.root / "project",
            project_name="MyGame", content_dir=self.content, output_dir=self.root / "output",
            configuration="Release", app_name="My Game", app_id="com.example.game",
            version="1.2.3", company="Example", icon_path=None, entity_bits=24,
            modules=[])
        self.emsdk = self.root / "emsdk"
        emscripten = self.emsdk / "upstream/emscripten"
        emscripten.mkdir(parents=True)
        (emscripten / web._script("emcc")).touch()
        (emscripten / "emscripten-version.txt").write_text("4.0.3", encoding="utf-8")
        self.request.options["emsdk"] = str(self.emsdk)
        self.commands = []
        self.suffixes = (".html", ".js", ".wasm", ".data")
        self.stack = ExitStack()
        self.addCleanup(self.stack.close)
        self.stack.enter_context(patch.object(web, "platform_cache", side_effect=self.cache))
        for name, value in {
            "find_ninja": self.root / "ninja", "find_cmake": self.root / "cmake",
            "build_sdl3": self.root / "sdl", "_build_emdawnwebgpu": self.root / "webgpu",
            "prepare_native_packages": SimpleNamespace(json_path=self.root / "packages.json", targets=[]),
        }.items():
            self.stack.enter_context(patch.object(web, name, return_value=value))
        for name in ("set_log_file", "emit_log", "emit_progress"):
            self.stack.enter_context(patch.object(web, name))
        self.runner = self.stack.enter_context(patch.object(web, "run", side_effect=self.run_tool))

    def cache(self, *parts):
        path = self.root / "cache" / Path(*parts)
        path.mkdir(parents=True, exist_ok=True)
        return path

    def run_tool(self, command, **kwargs):
        self.commands.append(command)
        if "--build" in command:
            build_dir = Path(command[command.index("--build") + 1])
            for suffix in self.suffixes:
                (build_dir / ("index" + suffix)).write_bytes(("fixture" + suffix).encode())

    def stage_game_assembly(self):
        assembly = self.content / "bin/Release/Game.dll"
        assembly.parent.mkdir(parents=True)
        assembly.write_bytes(b"game assembly fixture")
        return assembly

    def test_native_export_preserves_configuration_and_packages_every_required_artifact(self):
        self.request.options["debugSymbols"] = "true"
        result = web.build(self.request)
        self.assertEqual(result, self.request.output_dir / "My_Game/index.html")
        for suffix in self.suffixes:
            self.assertEqual(result.with_suffix(suffix).read_bytes(), ("fixture" + suffix).encode())
        command = self.commands[0]
        self.assertEqual(command[0], str(self.emsdk / "upstream/emscripten" / web._script("emcmake")))
        for argument in ("-DFUNKE_ENGINE_MODULES=none", "-DFUNKE_ENTITY_BITS=24",
                         "-DFUNKE_CONFIGURATION=Release", "-DCMAKE_BUILD_TYPE=RelWithDebInfo",
                         "-DFUNKE_CONTENT_DIR=" + self.content.as_posix()):
            self.assertIn(argument, command)

    def test_native_export_can_use_workload_emscripten_without_linking_mono(self):
        sdk = SimpleNamespace(root=self.root / "dotnet", sdk_version="11.0.100", emscripten_version="6.0.3",
                              emcmake=lambda: self.root / "dotnet/emcmake",
                              emscripten_env=lambda: {"EM_CACHE": str(self.root / "cache")})
        wasm = Mock()
        wasm.find_dotnet_wasm_sdk.return_value = sdk
        self.request.options.clear()
        (self.request.engine_root / "External/dawn/src/emdawnwebgpu").mkdir(parents=True)
        with patch.object(web, "find_emsdk", return_value=None), \
                patch.object(web, "_import_dotnet_wasm", return_value=(self.root / "mono", wasm)):
            self.assertTrue(web.check(self.request.engine_root)["ok"])
            self.assertTrue(web.build(self.request).is_file())
        self.assertEqual(self.commands[0][0], str(sdk.emcmake()))
        self.assertNotIn("-DFUNKE_WEB_MANAGED=ON", self.commands[0])
        self.assertIn("index", self.commands[1])
        wasm.publish_browser_app.assert_not_called()

    def test_missing_wasm_does_not_report_a_successful_export(self):
        self.suffixes = (".html", ".js", ".data")
        with self.assertRaisesRegex(web.BuilderError, "did not produce index.wasm"):
            web.build(self.request)

    PAGE = '<body><script>var Module = {};</script>\n<script async type="text/javascript" src="index.js"></script></body>'

    def threaded_tool(self, data_differs=False):
        def tool(command, **kwargs):
            self.run_tool(command, **kwargs)
            if "--build" in command:
                build_dir = Path(command[command.index("--build") + 1])
                threaded = build_dir.name.endswith("-threads")
                (build_dir / "index.html").write_text(self.PAGE, encoding="utf-8")
                (build_dir / "index.js").write_text("threaded" if threaded else "sequential", encoding="utf-8")
                if threaded and data_differs:
                    (build_dir / "index.data").write_bytes(b"other")
        return tool

    def test_threads_ship_beside_the_sequential_player_and_the_page_chooses(self):
        self.request.options["threads"] = "true"
        self.runner.side_effect = self.threaded_tool()
        site = web.build(self.request).parent
        self.assertEqual((site / "index.js").read_text(encoding="utf-8"), "sequential")
        self.assertEqual((site / "threads/index.js").read_text(encoding="utf-8"), "threaded")
        self.assertTrue((site / "threads/index.wasm").is_file())
        self.assertFalse((site / "threads/index.data").exists())
        page = (site / "index.html").read_text(encoding="utf-8")
        self.assertIn("crossOriginIsolated", page)
        self.assertNotIn('src="index.js"', page)
        first, second = [c for c in self.commands if "--build" not in c]
        self.assertFalse(any("THREADS" in str(part) or "-pthread" in str(part) for part in first))
        self.assertIn("-DFUNKE_WEB_THREADS=ON", second)
        self.assertIn("-DCMAKE_CXX_FLAGS=-pthread", second)

    def test_without_the_option_no_threaded_player_is_built(self):
        site = web.build(self.request).parent
        self.assertFalse((site / "threads").exists())
        self.assertEqual(sum("--build" in c for c in self.commands), 1)

    def test_threaded_player_with_other_content_is_refused(self):
        self.request.options["threads"] = "true"
        self.runner.side_effect = self.threaded_tool(data_differs=True)
        with self.assertRaisesRegex(web.BuilderError, "different content"):
            web.build(self.request)

    def test_threads_with_csharp_scripts_fail_before_building(self):
        self.stage_game_assembly()
        self.request.options["threads"] = "true"
        with self.assertRaisesRegex(web.BuilderError, "C# scripts"):
            web.build(self.request)
        self.runner.assert_not_called()

    def test_managed_game_requires_mono_package_before_building(self):
        self.stage_game_assembly()
        with patch.object(web, "_import_dotnet_wasm", return_value=(None, None)):
            with self.assertRaisesRegex(web.BuilderError, "needs the Funke.ScriptRuntime.Mono package"):
                web.build(self.request)
        self.runner.assert_not_called()

    def test_managed_link_includes_package_archives_and_staged_assemblies(self):
        assembly = self.stage_game_assembly()
        core = self.content / "Funke-ScriptCore.dll"
        core.write_bytes(b"core fixture")
        build_dir = self.root / "managed-build"
        (build_dir / "packages").mkdir(parents=True)
        for archive in (build_dir / "FunkeWeb.a", build_dir / "packages/Pkg.Game.Native.a",
                        self.root / "sdl/lib/libSDL3.a"):
            archive.parent.mkdir(parents=True, exist_ok=True)
            archive.write_bytes(b"archive fixture")
        published = self.root / "published"
        published.mkdir()
        (published / "index.html").write_text("managed fixture", encoding="utf-8")
        publisher = SimpleNamespace(publish_browser_app=Mock(return_value=published))
        sdk = SimpleNamespace(mono_runtime_native=self.root / "mono")
        toolchain = web.CMakeToolchain(key="web-test", configure_args=[])
        # Run the managed orchestration, while the fake compiler leaves the prepared archive fixtures intact.
        self.runner.side_effect = lambda command, **kwargs: self.commands.append(command)
        result = web._build_managed(
            self.request, toolchain, self.root / "cmake", build_dir, [], self.root / "sdl",
            self.root / "webgpu/emdawnwebgpu.port.py", sdk, publisher, self.root / "mono-package",
            [assembly], self.root / "work", ["Pkg.Game.Native"])
        self.assertEqual(result.read_text(encoding="utf-8"), "managed fixture")
        arguments = publisher.publish_browser_app.call_args.kwargs
        self.assertEqual(arguments["managed_assemblies"], [core, assembly])
        self.assertIn(build_dir / "packages/Pkg.Game.Native.a", arguments["native_archives"])
        self.assertTrue(arguments["strip"])
        self.assertTrue(arguments["trim"])
        self.assertFalse(arguments["precompile"])
        self.assertFalse(arguments["precompress"])
        self.assertIn("-DFUNKE_WEB_MANAGED=ON", self.commands[0])

        self.request.options.update({"trimDotnet": "false", "precompress": "true", "precompileScripts": "true"})
        web._build_managed(
            self.request, toolchain, self.root / "cmake", build_dir, [], self.root / "sdl",
            self.root / "webgpu/emdawnwebgpu.port.py", sdk, publisher, self.root / "mono-package",
            [assembly], self.root / "work", ["Pkg.Game.Native"])
        arguments = publisher.publish_browser_app.call_args.kwargs
        self.assertFalse(arguments["trim"])
        self.assertTrue(arguments["precompile"])
        self.assertTrue(arguments["precompress"])

    def test_optimize_size_compiles_the_engine_with_os_in_its_own_cache(self):
        self.request.options["optimizeSize"] = "true"
        web.build(self.request)
        configure = next(c for c in self.commands if "--build" not in c)
        self.assertIn("-DCMAKE_CXX_FLAGS_RELEASE=-Os -DNDEBUG", configure)
        self.assertTrue(any(str(part).endswith("-size") for part in configure))

    def test_stage_request_copies_inputs_for_a_later_attested_build_and_never_builds(self):
        protocol = sys.modules["funke_platform_sdk.protocol"]
        (self.content / "Assets").mkdir()
        (self.content / "Assets/scene.scene").write_text("{}", encoding="utf-8")
        (self.content / "AppIcon.png").write_bytes(b"icon")
        request_file = self.root / "output/.funke-platform-request.json"
        request_file.parent.mkdir()
        request_file.write_text(json.dumps({
            "protocol": 1, "engineRoot": str(self.root / "engine"), "projectRoot": str(self.root / "project"),
            "projectName": "MyGame", "contentDir": str(self.content), "outputDir": str(self.root / "output"),
            "iconPath": str(self.content / "AppIcon.png"), "modules": ["Funke.2D"]}), encoding="utf-8")
        destination = self.root / "staged"
        build = Mock()
        with patch.dict(os.environ, {protocol.STAGE_REQUEST_ENV: str(destination)}), \
                patch.object(sys, "argv", ["build.py", "build", "--request", str(request_file)]), \
                patch.object(protocol, "emit_result") as result, patch.object(protocol, "emit_log"):
            self.assertEqual(protocol.STAGED_EXIT_CODE, protocol.run_builder(Mock(), Mock(), build))
        build.assert_not_called()
        self.assertFalse(result.call_args.args[0])  # never reported as a successful build
        staged = json.loads((destination / "request.json").read_text(encoding="utf-8"))
        self.assertEqual(staged["contentDir"], str(destination / "content"))
        self.assertEqual(staged["outputDir"], str(destination / "output"))
        self.assertEqual(staged["iconPath"], str(destination / "content/AppIcon.png"))
        self.assertEqual((destination / "content/Assets/scene.scene").read_text(encoding="utf-8"), "{}")
        with self.assertRaises(web.BuilderError):  # an existing directory could mix two stagings
            protocol.stage_request(request_file, web.BuildRequest.load(request_file), destination)


    def test_configure_drops_a_cache_from_another_source_folder(self):
        old_source, new_source, build = self.root / "old", self.root / "new", self.root / "build"
        for folder in (old_source, new_source, build / "CMakeFiles"):
            folder.mkdir(parents=True)
        cache = build / "CMakeCache.txt"
        toolchain = web.CMakeToolchain(key="Web/test", configure_args=[])
        cache.write_text(f"CMAKE_HOME_DIRECTORY:INTERNAL={new_source.as_posix()}\n", encoding="utf-8")
        toolchain.configure_command(Path("cmake"), new_source, build, [])
        self.assertTrue(cache.exists())  # same source: the cache stays
        cache.write_text(f"CMAKE_HOME_DIRECTORY:INTERNAL={old_source.as_posix()}\n", encoding="utf-8")
        (build / "engine.o").write_text("", encoding="utf-8")
        toolchain.configure_command(Path("cmake"), new_source, build, [])
        self.assertFalse(cache.exists())
        self.assertFalse((build / "CMakeFiles").exists())
        self.assertTrue((build / "engine.o").exists())  # objects stay for Ninja

if __name__ == "__main__":
    unittest.main()
