"""Evidence: unit_mock. Fake compiler outputs; no real build or browser qualification."""

from contextlib import ExitStack
import gzip
import html
import importlib.util
import json
import os
from pathlib import Path
import struct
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

    def test_on_demand_pack_budget_in_mib(self):
        with patch.object(web, "stage_assets", return_value=[object()]), \
                patch.object(web, "_build_player", return_value=self.root / "index.html"), \
                patch.object(web, "publish_assets") as publish:
            for value, expected in ((None, 64), ("128", 128), ("0", 0)):
                if value is not None:
                    self.request.options["assetPackCacheMiB"] = value
                web.build(self.request)
                self.assertEqual(publish.call_args.args[-1], expected * 1024 * 1024)
            for value in ("-1", "1.5", "8589934592"):
                self.request.options["assetPackCacheMiB"] = value
                with self.assertRaisesRegex(web.BuilderError, "assetPackCacheMiB"):
                    web.build(self.request)

    def test_native_shell_preserves_literal_title_text(self):
        title = 'R&D &copy; &amp; <Spiel> "Grüße" 日本語'
        self.request.app_name = title
        web.build(self.request)
        shell = next(arg.split("=", 1)[1] for arg in self.commands[0] if arg.startswith("-DFUNKE_SHELL_FILE="))
        text = Path(shell).read_text(encoding="utf-8").split("<title>", 1)[1].split("</title>", 1)[0]
        self.assertNotIn("<", text)
        self.assertEqual(html.unescape(text), title)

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
        with patch("os.environ", {**os.environ, protocol.STAGE_REQUEST_ENV: str(destination)}), \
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

class WebAssetTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.stage = self.root / "stage"
        self.work = self.root / "work"
        (self.stage / ".funke").mkdir(parents=True)
        (self.root / "Assets").mkdir()
        (self.stage / "project.json").write_text(json.dumps({"startupScene": "Menu", "buildScenes": ["Menu", "Play"]}))
        (self.stage / ".funke/asset-registry.cache").write_text(
            "FNKAR1\n1\t3\t0\t0\tMenu.scene\n2\t3\t0\t0\tPlay.scene\n"
            "12345678901234567890\t11\t0\t0\tlater.obj\n200\t1\t0\t0\tshared.png\n300\t2\t0\t0\tdynamic.wav\n")
        (self.root / "Assets/Menu.scene").write_text('{"texture": "200"}')
        (self.root / "Assets/Play.scene").write_text('{"texture": "200", "customMesh": "12345678901234567890"}')

    def test_loose_files_defer_only_later_scene_content(self):
        assets = self.stage / "Assets"
        assets.mkdir()
        for name in ("later.obj", "shared.png", "dynamic.wav"):
            (assets / name).write_bytes(b"payload")
        plan = web.stage_assets(self.root, self.stage, self.work)
        self.assertEqual(len(plan), 1)
        filename, entries, preload, owners = plan[0]
        self.assertEqual((preload, owners), ([], ("Play",)))
        self.assertEqual(entries, [("12345678901234567890", "later.obj", 7)])
        self.assertEqual((self.work / "web-assets" / filename).read_bytes(), b"payload")
        self.assertEqual(sorted(p.name for p in (self.work / "content/Assets").iterdir()), ["dynamic.wav", "shared.png"])
        self.assertTrue((assets / "later.obj").is_file())

    def test_script_asset_patterns_cannot_defer_startup_dependencies(self):
        assets = self.stage / "Assets"
        assets.mkdir()
        for name in ("shared.png", "dynamic.wav"):
            (assets / name).write_bytes(b"payload")
        [(filename, entries, preload, owners)] = web.stage_assets(
            self.root, self.stage, self.work, ("*.wav", "*.png"))
        self.assertEqual((preload, owners), ([], ()))
        self.assertEqual(entries, [("300", "dynamic.wav", 7)])
        self.assertEqual((self.work / "web-assets" / filename).read_bytes(), b"payload")
        self.assertEqual((self.work / "content/Assets/shared.png").read_bytes(), b"payload")

    def test_static_gzip_downloads_replace_only_large_compressible_files(self):
        site = self.work
        (site / "_framework").mkdir(parents=True)
        (site / "game/bin").mkdir(parents=True)
        (site / "main.js").write_text("/* compressed downloads */[]")
        files = ["_framework/runtime.wasm", "game/bin/Game.dll"]
        data = bytes(range(256)) * 128
        for name in files:
            (site / name).write_bytes(data)
        (site / "game/bin/Tiny.dll").write_bytes(b"tiny")
        (site / "game/Assets.fbundle").write_bytes(data)
        web.compress_downloads(site)
        self.assertEqual(json.loads((site / "main.js").read_text()), [[name, len(data)] for name in files])
        for name in files:
            self.assertFalse((site / name).exists())
            self.assertEqual(gzip.decompress((site / (name + ".gzip.bin")).read_bytes()), data)
        self.assertEqual((site / "game/bin/Tiny.dll").read_bytes(), b"tiny")
        self.assertEqual((site / "game/Assets.fbundle").read_bytes(), data)

    def test_deferred_bundle_reassembles_with_the_original_index_and_offsets(self):
        bundle = self.stage / "Assets.fbundle"
        data = bytearray(20)
        index = bytearray()
        for name, payload in [(b"shared.png", bytes(8192)), (b"later.obj", b"mesh"), (b"dynamic.wav", b"audio")]:
            index.extend(struct.pack("<I", len(name)) + name)
            index.extend(struct.pack("<QQQQI", len(data), len(payload), len(payload), 0, 0))
            data.extend(payload)
        struct.pack_into("<8sIQ", data, 0, b"FNKBNDL1", 3, len(data))
        data.extend(index)
        bundle.write_bytes(data)
        [(filename, [(_, offset, size)], preload, owners)] = web.stage_assets(self.root, self.stage, self.work)
        self.assertEqual((preload, owners), ([], ("Play",)))
        initial = (self.work / "content/Assets.fbundle").read_bytes()
        pack = (self.work / "web-assets" / filename).read_bytes()
        self.assertEqual((size, pack), (4, b"mesh"))
        self.assertEqual(initial[:offset] + pack + initial[offset:], data)
        self.assertEqual(bundle.read_bytes(), data)

    def test_startup_ids_match_native_decimal_and_numeric_forms(self):
        source = self.root / "Assets"
        (self.stage / "Assets").mkdir()
        (self.stage / "Assets/shared.png").write_bytes(b"image")
        with (self.stage / ".funke/asset-registry.cache").open("a") as registry:
            registry.write("501\t10\t0\t0\tMenu.material\n")
        for value in ("000200", 200.0, 200):
            (source / "Menu.scene").write_text(json.dumps({"textureAsset": value}))
            self.assertEqual(web.stage_assets(self.root, self.stage, self.work), [])
            (source / "Menu.material").write_text(json.dumps({"baseColorTexture": value}))
            for ref in ("00501", 501.0):
                (source / "Menu.scene").write_text(json.dumps({"materialAsset": ref}))
                self.assertEqual(web.stage_assets(self.root, self.stage, self.work), [])

    def test_startup_variant_keeps_textures_by_base_path_or_guid(self):
        source = self.root / "Assets"
        assets = self.stage / "Assets"
        assets.mkdir()
        (assets / "shared.png").write_bytes(b"image")
        with (self.stage / ".funke/asset-registry.cache").open("a") as registry:
            registry.write("401\t4\t0\t0\t01base.prefab\n402\t4\t0\t0\tvariant.prefab\n501\t10\t0\t0\tMenu.material\n")
        (source / "Menu.scene").write_text('{"entities":[{"PrefabGUID":"402"}]}')
        (source / "Menu.material").write_text('{"normalTexture":"200"}')
        for ref in ("401", "01base.prefab", "./01base.prefab"):
            (source / "variant.prefab").write_text(json.dumps({"PrefabRef": ref}))
            for contents in ('{"texture":"200"}', '{"material":"501"}'):
                (source / "01base.prefab").write_text(contents)
                self.assertEqual(web.stage_assets(self.root, self.stage, self.work), [])
        (source / "variant.prefab").write_text('{"PrefabRef":"missing.prefab"}')
        self.assertEqual(web.stage_assets(self.root, self.stage, self.work), [])

        data = bytearray(20)
        index = bytearray()
        for name, payload in [(b"dynamic.wav", bytes(8192)), (b"shared.png", b"image")]:
            index.extend(struct.pack("<I", len(name)) + name)
            index.extend(struct.pack("<QQQQI", len(data), len(payload), len(payload), 0, 0))
            data.extend(payload)
        struct.pack_into("<8sIQ", data, 0, b"FNKBNDL1", 2, len(data))
        (self.stage / "Assets.fbundle").write_bytes(data + index)
        (source / "01base.prefab").write_text('{"material":"00501"}')
        (source / "Menu.material").write_text('{"baseColorTexture":200.0}')
        for ref in ("401", "01base.prefab"):
            (source / "variant.prefab").write_text(json.dumps({"PrefabRef": ref}))
            self.assertEqual(web.stage_assets(self.root, self.stage, self.work), [])
        (source / "Menu.scene").write_text("{}")
        self.assertEqual(len(web.stage_assets(self.root, self.stage, self.work)), 1)

    def test_material_textures_follow_nested_prefabs_and_keep_startup_dependencies(self):
        source = self.root / "Assets"
        assets = self.stage / "Assets"
        assets.mkdir()
        with (self.stage / ".funke/asset-registry.cache").open("a") as registry:
            registry.write("401\t4\t0\t0\tA.prefab\n402\t4\t0\t0\tB.prefab\n"
                           "501\t10\t0\t0\tMenu.material\n502\t10\t0\t0\tPlay.material\n"
                           "601\t1\t0\t0\tcolor.png\n602\t1\t0\t0\tmask.png\n603\t1\t0\t0\tunused.png\n")
        (source / "Menu.scene").write_text('{"material":"501"}')
        (source / "Menu.material").write_text('{"normalTexture":"200"}')
        (source / "Play.scene").write_text('{"prefabAsset":"401"}')
        (source / "A.prefab").write_text('{"prefabAsset":"402"}')
        (source / "B.prefab").write_text('{"prefabAsset":"401","material":"502"}')
        (source / "Play.material").write_text(
            '{"normalTexture":"200","baseColorTexture":601,"properties":{"Mask":"602","Power":603}}')
        for name in ("shared.png", "color.png", "mask.png", "unused.png"):
            (assets / name).write_bytes(b"texture")
        [(filename, entries, scenes)] = web.stage_assets(self.root, self.stage, self.work)
        self.assertEqual(scenes, ("Play",))
        self.assertEqual(entries, [("601", "color.png", 7), ("602", "mask.png", 7)])
        self.assertEqual((self.work / "web-assets" / filename).read_bytes(), b"texturetexture")
        self.assertEqual((self.work / "content/Assets/shared.png").read_bytes(), b"texture")
        self.assertEqual((self.work / "content/Assets/unused.png").read_bytes(), b"texture")

    def test_unreadable_material_keeps_its_potential_startup_textures_eager(self):
        with (self.stage / ".funke/asset-registry.cache").open("a") as registry:
            registry.write("501\t10\t0\t0\tMissing.material\n")
        (self.root / "Assets/Menu.scene").write_text('{"material":"501"}')
        (self.stage / "Assets").mkdir()
        (self.stage / "Assets/shared.png").write_bytes(b"shared")
        self.assertFalse(web.stage_assets(self.root, self.stage, self.work))
        self.assertFalse(self.work.exists())

    def test_unknown_format_or_missing_startup_scene_keeps_eager_loading(self):
        (self.stage / "Assets.fbundle").write_bytes(b"future bundle")
        self.assertFalse(web.stage_assets(self.root, self.stage, self.work))
        (self.root / "Assets/Menu.scene").unlink()
        self.assertFalse(web.stage_assets(self.root, self.stage, self.work))
        self.assertFalse(self.work.exists())


if __name__ == "__main__":
    unittest.main()
