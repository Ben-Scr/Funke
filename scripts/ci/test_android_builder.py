"""Evidence: unit_mock. Offline package tests; no real build, runtime or device qualification."""

from __future__ import annotations

import importlib.util
import json
import sys
import tempfile
import unittest
import unittest.mock
from types import SimpleNamespace
import xml.etree.ElementTree as ET
import zipfile
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO_ROOT / "scripts" / "platform"))
sys.path.insert(0, str(REPO_ROOT / "platforms" / "Funke.Platform.Android" / "Builder"))

from funke_platform_sdk import BuilderError  # noqa: E402
from funke_platform_sdk.packages import ProjectPackage, parse_manifest, project_packages  # noqa: E402

import android_abi  # noqa: E402
import android_libraries  # noqa: E402
import android_manifest  # noqa: E402
import android_maven  # noqa: E402

ANDROID = "{http://schemas.android.com/apk/res/android}"

APP_MANIFEST = """<?xml version="1.0" encoding="utf-8"?>
<manifest xmlns:android="http://schemas.android.com/apk/res/android" package="com.game.test">
    <uses-sdk android:minSdkVersion="26" android:targetSdkVersion="36" />
    <uses-permission android:name="android.permission.VIBRATE" />
    <application android:label="Game">
        <activity android:name="dev.funke.player.FunkeActivity" android:exported="true" />
    </application>
</manifest>
"""


class LuaManifestTests(unittest.TestCase):
    def write(self, folder: Path, text: str) -> Path:
        folder.mkdir(parents=True, exist_ok=True)
        path = folder / "funke-package.lua"
        path.write_text(text, encoding="utf-8")
        return path

    def test_reads_plain_data_with_comments(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            path = self.write(Path(tmp), """
-- header comment
--[[ block
comment ]]
return {
    name = "Funke.Ads", version = '1.0.0',
    description = [[multi
line]],
    layers = { csharp = { sources = { "Source/**.cs" }, allow_unsafe = true } },
    android = {
        maven = { "a:b:1.0", "c:d:2.0", },
        placeholders = { admobAppId = "ca-app-pub-1~2", ["quoted.key"] = 3 },
    },
    dependencies = {},
}
""")
            manifest = parse_manifest(path)
        self.assertEqual(manifest["name"], "Funke.Ads")
        self.assertEqual(manifest["description"], "multi\nline")
        self.assertTrue(manifest["layers"]["csharp"]["allow_unsafe"])
        self.assertEqual(manifest["android"]["maven"], ["a:b:1.0", "c:d:2.0"])
        self.assertEqual(manifest["android"]["placeholders"], {"admobAppId": "ca-app-pub-1~2", "quoted.key": 3})
        self.assertEqual(manifest["dependencies"], [])

    def test_rejects_code(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            path = self.write(Path(tmp), 'return { name = "A.B", version = os.getenv("X") }')
            with self.assertRaises(BuilderError):
                parse_manifest(path)

    def test_project_packages_follow_dependencies_and_prefer_the_project(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            engine, project = Path(tmp) / "engine", Path(tmp) / "project"
            self.write(engine / "packages" / "Funke.Base", 'return { name = "Funke.Base", version = "1.0.0" }')
            self.write(engine / "packages" / "Game.Ads", 'return { name = "Game.Ads", version = "0.0.1" }')
            self.write(project / "Packages" / "Game.Ads",
                       'return { name = "Game.Ads", version = "2.0.0", dependencies = { "Funke.Base@^1.0.0" } }')
            (project / "project.json").write_text(json.dumps({"packages": ["Game.Ads", "Missing.Package"]}), encoding="utf-8")
            packages = project_packages(engine, project)
        self.assertEqual([p.name for p in packages], ["Funke.Base", "Game.Ads"])
        self.assertEqual(packages[1].manifest["version"], "2.0.0")

    def test_premake_style_globs_recurse(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            self.write(root, 'return { name = "Game.Ads", version = "1.0.0" }')
            for relative in ("Android/Java/dev/game/Plugin.java", "Android/Java/Top.java", "Android/Java/notes.txt"):
                (root / relative).parent.mkdir(parents=True, exist_ok=True)
                (root / relative).write_text("x", encoding="utf-8")
            (root / "Android" / "AndroidManifest.xml").write_text("<manifest/>", encoding="utf-8")
            package = ProjectPackage("Game.Ads", root, {})
            java = [p.relative_to(root).as_posix() for p in package.files(["Android/Java/**.java"])]
            self.assertEqual(sorted(java), ["Android/Java/Top.java", "Android/Java/dev/game/Plugin.java"])
            self.assertEqual(len(package.files("Android/AndroidManifest.xml")), 1)
            with self.assertRaises(BuilderError):
                package.files(["Android/Missing.xml"])
            with self.assertRaises(BuilderError):
                package.files(["Android/Kotlin/**.kt"])


class ManifestMergeTests(unittest.TestCase):
    def merged(self, *others: str, placeholders: dict | None = None) -> ET.Element:
        text = android_manifest.merge(APP_MANIFEST, [(f"lib{i}", o) for i, o in enumerate(others)],
                                      {"applicationId": "com.game.test", **(placeholders or {})})
        return ET.fromstring(text)

    def test_merges_library_components_permissions_and_placeholders(self) -> None:
        library = """<manifest xmlns:android="http://schemas.android.com/apk/res/android"
            xmlns:tools="http://schemas.android.com/tools" package="com.lib">
            <uses-sdk android:minSdkVersion="21" />
            <uses-permission android:name="android.permission.INTERNET" />
            <uses-permission android:name="android.permission.VIBRATE" />
            <queries><package android:name="com.android.vending" /></queries>
            <application android:appComponentFactory="androidx.core.app.CoreComponentFactory" android:label="Lib">
                <provider android:name="androidx.startup.InitializationProvider"
                    android:authorities="${applicationId}.androidx-startup" tools:node="merge">
                    <meta-data android:name="first" android:value="androidx.startup" />
                </provider>
                <meta-data android:name="com.google.android.gms.ads.APPLICATION_ID" android:value="${admobAppId}" />
            </application>
        </manifest>"""
        second = """<manifest xmlns:android="http://schemas.android.com/apk/res/android" package="com.lib2">
            <application>
                <provider android:name="androidx.startup.InitializationProvider" android:authorities="${applicationId}.androidx-startup">
                    <meta-data android:name="second" android:value="androidx.startup" />
                </provider>
            </application>
        </manifest>"""
        root = self.merged(library, second, placeholders={"admobAppId": "ca-app-pub-1~2"})
        permissions = [p.get(ANDROID + "name") for p in root.findall("uses-permission")]
        self.assertEqual(permissions.count("android.permission.VIBRATE"), 1)
        self.assertIn("android.permission.INTERNET", permissions)
        self.assertEqual(root.find("queries/package").get(ANDROID + "name"), "com.android.vending")
        application = root.find("application")
        self.assertEqual(application.get(ANDROID + "label"), "Game")
        self.assertEqual(application.get(ANDROID + "appComponentFactory"), "androidx.core.app.CoreComponentFactory")
        providers = application.findall("provider")
        self.assertEqual(len(providers), 1)
        self.assertEqual(providers[0].get(ANDROID + "authorities"), "com.game.test.androidx-startup")
        self.assertEqual(sorted(m.get(ANDROID + "name") for m in providers[0].findall("meta-data")), ["first", "second"])
        app_id = [m for m in application.findall("meta-data") if m.get(ANDROID + "name").endswith("APPLICATION_ID")]
        self.assertEqual(app_id[0].get(ANDROID + "value"), "ca-app-pub-1~2")
        self.assertEqual(list(root)[-1].tag, "application")
        self.assertNotIn("http://schemas.android.com/tools", ET.tostring(root, encoding="unicode"))

    def test_manifest_values_round_trip_as_literal_xml_text(self) -> None:
        library = """<manifest xmlns:android="http://schemas.android.com/apk/res/android"><application>
            <meta-data android:name="Title" android:value="${label}" />
            <meta-data android:name="Url" android:value='${url}' />
        </application></manifest>"""
        values = {"label": """R&D <"Game"> 'demo' &amp;\t\n""", "url": "https://example.test/?a='b'&c=d"}
        entries = self.merged(library, placeholders=values).findall("application/meta-data")
        self.assertEqual([entry.get(ANDROID + "value") for entry in entries], list(values.values()))

    def test_removal_rules_belong_to_one_parent_across_libraries(self) -> None:
        def document(body):
            return (f'<manifest xmlns:android="{android_manifest.ANDROID}" xmlns:tools="{android_manifest.TOOLS}">'
                    f'<application>{body}</application></manifest>')

        rules = document("""<activity android:name="A">
            <meta-data android:name="key" tools:node="remove" /></activity>
            <activity android:name="B"/><service tools:node="removeAll"/>""")
        entries = document("""<activity android:name="A">
            <meta-data android:name="key" android:value="blocked" /></activity>
            <activity android:name="B"><meta-data android:name="key" android:value="kept" /></activity>
            <service android:name="First"/><receiver android:name="First"/>""")
        later = document('<service android:name="Second"/>')
        for app, libraries in [(rules, [entries, later]), (document(""), [rules, entries, later]),
                               (document('<activity android:name="A"/><activity android:name="B"/>'),
                                [rules, entries, later])]:
            with self.subTest(app=app):
                merged = android_manifest.merge(app, [("lib", text) for text in libraries], {})
                root = ET.fromstring(merged).find("application")
                activities = {item.get(ANDROID + "name"): item for item in root.findall("activity")}
                self.assertIsNone(activities["A"].find("meta-data"))
                self.assertEqual(activities["B"].find("meta-data").get(ANDROID + "value"), "kept")
                self.assertEqual(root.findall("service"), [])
                self.assertEqual(len(root.findall("receiver")), 1)
                self.assertNotIn(android_manifest.TOOLS, merged)

    def test_remove_all_clears_existing_and_later_named_children(self) -> None:
        def library(body):
            return (f'<manifest xmlns:android="{android_manifest.ANDROID}" xmlns:tools="{android_manifest.TOOLS}">'
                    f'<application>{body}</application></manifest>')

        services = library('<service android:name="A"/><service android:name="B"/>')
        app = self.merged(services, library('<service tools:node="removeAll"/>'), services)
        self.assertEqual(app.findall("application/service"), [])
        self.assertIsNotNone(app.find("application/activity"))

    def test_remove_and_unknown_placeholders_and_min_sdk(self) -> None:
        remover = """<manifest xmlns:android="http://schemas.android.com/apk/res/android"
            xmlns:tools="http://schemas.android.com/tools">
            <uses-permission android:name="android.permission.VIBRATE" tools:node="remove" />
        </manifest>"""
        self.assertNotIn("android.permission.VIBRATE",
                         [p.get(ANDROID + "name") for p in self.merged(remover).findall("uses-permission")])
        with self.assertRaises(android_manifest.ManifestError):
            self.merged('<manifest xmlns:android="http://schemas.android.com/apk/res/android"><application>'
                        '<meta-data android:name="x" android:value="${missing}" /></application></manifest>')
        with self.assertRaises(android_manifest.ManifestError):
            self.merged('<manifest xmlns:android="http://schemas.android.com/apk/res/android">'
                        '<uses-sdk android:minSdkVersion="30" /></manifest>')


class MavenTests(unittest.TestCase):
    def test_version_order(self) -> None:
        key = android_maven.version_key
        self.assertLess(key("1.0.0-beta05"), key("1.0.0"))
        self.assertLess(key("1.9.0"), key("1.10.1"))
        self.assertLess(key("1.0"), key("9999.0-empty-to-avoid-conflict-with-guava"))
        self.assertLess(key("2.3.1"), key("2.3.1.1"))

    def test_merge_keeps_the_newest_version_of_each_module(self) -> None:
        def artifact(text: str) -> android_maven.Artifact:
            return android_maven.Artifact(android_maven.Coordinate.parse(text), "aar", "https://x/" + text, "00")
        merged = android_maven.merge([[artifact("a:core:1.0.0"), artifact("a:ads:2.0.0")],
                                      [artifact("a:core:1.2.0"), artifact("b:billing:7.0.0")]])
        self.assertEqual([str(a.coordinate) for a in merged], ["a:core:1.2.0", "a:ads:2.0.0", "b:billing:7.0.0"])

    def test_lock_must_match_the_declared_roots(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "Android").mkdir()
            lock = {"lockVersion": 1, "roots": ["a:b:1.0"], "artifacts": [
                {"id": "a:b:1.0", "type": "aar", "url": "https://x/b.aar", "sha256": "ab", "size": 3}]}
            (root / android_maven.LOCK_FILE).write_text(json.dumps(lock), encoding="utf-8")
            self.assertEqual(len(android_maven.read_lock(root, ["a:b:1.0"])), 1)
            self.assertIsNone(android_maven.read_lock(root, ["a:b:2.0"]))
            with self.assertRaises(BuilderError):
                android_maven.Coordinate.parse("a:b")


class LibraryOutputTests(unittest.TestCase):
    def test_r_classes_use_the_apps_ids_for_each_library_package(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "R.txt").write_text("int string app_name 0x7f010000\nint string lib_title 0x7f010001\n"
                                        "int[] styleable Banner { 0x7f020000, 0x7f020001 }\nint styleable Banner_size 1\n",
                                        encoding="utf-8")
            (root / "lib-R.txt").write_text("int string lib_title 0x0\nint[] styleable Banner { 0, 0 }\n"
                                            "int styleable Banner_size 0\nint string gone 0x0\n", encoding="utf-8")
            library = android_libraries.Library("x:lib:1", package="com.lib", r_txt=root / "lib-R.txt")
            sources = android_libraries.write_r_classes(root / "R.txt", [library], root / "gen")
            self.assertEqual(len(sources), 1)
            text = sources[0].read_text(encoding="utf-8")
        self.assertIn("package com.lib;", text)
        self.assertIn("public static final int lib_title = 0x7f010001;", text)
        self.assertIn("public static final int[] Banner = {0x7f020000, 0x7f020001};", text)
        self.assertIn("public static final int Banner_size = 1;", text)
        self.assertNotIn("app_name", text)
        self.assertNotIn("gone", text)

    def test_java_resources_merge_service_files(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            jars = []
            for index, provider in enumerate(("a.First", "b.Second")):
                jar = Path(tmp) / f"lib{index}.jar"
                with zipfile.ZipFile(jar, "w") as archive:
                    archive.writestr("META-INF/services/x.Factory", provider + "\n")
                    archive.writestr("META-INF/MANIFEST.MF", "Manifest-Version: 1.0\n")
                    archive.writestr("x/Some.class", b"\xca\xfe")
                    archive.writestr("META-INF/lib.kotlin_module", str(index))
                jars.append(jar)
            files = android_libraries.java_resources(jars)
        self.assertEqual(files["META-INF/services/x.Factory"].decode().split(), ["a.First", "b.Second"])
        self.assertNotIn("META-INF/MANIFEST.MF", files)
        self.assertNotIn("x/Some.class", files)
        self.assertEqual(files["META-INF/lib.kotlin_module"], b"0")


def _write_png(path: Path, size: int, pixel) -> None:
    import struct
    import zlib
    rows = b"".join(b"\0" + b"".join(bytes(pixel(x, y)) for x in range(size)) for y in range(size))
    chunk = lambda kind, data: struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
    path.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", size, size, 8, 6, 0, 0, 0))
                     + chunk(b"IDAT", zlib.compress(rows)) + chunk(b"IEND", b""))


def _png_size(path: Path) -> tuple[int, int]:
    import struct
    return struct.unpack(">II", path.read_bytes()[16:24])


class DexCacheTests(unittest.TestCase):
    def test_equal_size_updates_and_failed_multidex_are_not_cache_hits(self):
        spec = importlib.util.spec_from_file_location(
            "funke_android_builder_dex", REPO_ROOT / "platforms/Funke.Platform.Android/Builder/build.py")
        build = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(build)
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            tc = SimpleNamespace(platform_jar=root / "android.jar", javac="javac", d8="d8", jdk=root)
            jar = root / "game.jar"
            contributions = android_libraries.Contributions(libraries=[android_libraries.Library("game", [jar])])
            calls = []
            fail = False

            def cache(*parts):
                output = root.joinpath(*parts)
                output.mkdir(exist_ok=True, parents=True)
                return output

            def run(args, label, **kwargs):
                calls.append(label)
                if label == "d8":
                    out = Path(args[args.index("--output") + 1])
                    (out / "classes.dex").write_bytes(jar.read_bytes())
                    if fail:
                        raise BuilderError("interrupted")
                    (out / "classes2.dex").write_bytes(b"second")

            with unittest.mock.patch.object(build, "platform_cache", cache), unittest.mock.patch.object(build, "run", run):
                jar.write_bytes(b"AAA")
                stamp = contributions.stamp()
                first = build._build_dex(tc, root, [], [jar])
                self.assertEqual(len(first), 2)
                self.assertEqual(build._build_dex(tc, root, [], [jar]), first)
                self.assertEqual(calls, ["javac", "d8"])
                jar.write_bytes(b"BBB")
                self.assertNotEqual(contributions.stamp(), stamp)
                fail = True
                with self.assertRaises(BuilderError):
                    build._build_dex(tc, root, [], [jar])
                fail = False
                second = build._build_dex(tc, root, [], [jar])
                self.assertEqual([x.read_bytes() for x in second], [b"BBB", b"second"])
                second[-1].unlink()
                self.assertEqual(len(build._build_dex(tc, root, [], [jar])), 2)
                self.assertEqual(calls, ["javac", "d8"] * 4)


class ArchitectureTests(unittest.TestCase):
    ARM64 = android_abi.SUPPORTED["arm64-v8a"]

    @staticmethod
    def elf(path: Path, machine: int) -> Path:
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(b"\x7fELF\x02\x01\x01" + bytes(9) + (3).to_bytes(2, "little") + machine.to_bytes(2, "little"))
        return path

    def test_the_default_and_the_named_architecture_resolve(self) -> None:
        self.assertIs(android_abi.resolve(""), self.ARM64)
        self.assertIs(android_abi.resolve(" arm64-v8a "), self.ARM64)

    def test_an_unsupported_architecture_names_the_reason_and_the_fix(self) -> None:
        for name, reason in (("x86_64", "not been built or run"), ("armeabi-v7a", "64-bit"), ("mips", "not supported"),
                             ("arm64-v8a,x86_64", "x86_64")):
            with self.subTest(name), self.assertRaisesRegex(BuilderError, reason) as caught:
                android_abi.resolve(name)
            self.assertIn("arm64-v8a", str(caught.exception))

    def test_an_unsupported_architecture_fails_before_anything_is_built(self) -> None:
        spec = importlib.util.spec_from_file_location(
            "funke_android_builder_abi", REPO_ROOT / "platforms/Funke.Platform.Android/Builder/build.py")
        build = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(build)
        with tempfile.TemporaryDirectory() as tmp:
            output = Path(tmp) / "out"
            request = SimpleNamespace(output_dir=output, option=lambda name, default="": "x86_64" if name == "abi" else default)
            with self.assertRaisesRegex(BuilderError, "x86_64"):
                build.build(request)
            self.assertFalse(output.exists())

    def test_a_library_of_another_architecture_is_refused(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            good = self.elf(Path(tmp) / "libgood.so", 183)
            bad = self.elf(Path(tmp) / "libbad.so", 62)
            text = Path(tmp) / "libtext.so"
            text.write_text("not a library", encoding="utf-8")
            android_abi.verify_libraries({"libgood.so": good}, self.ARM64)
            with self.assertRaises(BuilderError) as caught:
                android_abi.verify_libraries({"libgood.so": good, "libbad.so": bad, "libtext.so": text}, self.ARM64)
        message = str(caught.exception)
        self.assertIn("libbad.so is x86_64", message)
        self.assertIn("libtext.so is not an ELF library", message)
        self.assertNotIn("libgood.so", message)

    def test_an_aar_without_libraries_for_the_architecture_is_refused(self) -> None:
        artifact = SimpleNamespace(coordinate=SimpleNamespace(group="g", artifact="a", version="1"), type="aar", sha256="s")
        with tempfile.TemporaryDirectory() as tmp, \
                unittest.mock.patch.object(android_libraries, "platform_cache", side_effect=lambda *parts: self.folder(tmp, *parts)):
            archive = Path(tmp) / "a.aar"
            with zipfile.ZipFile(archive, "w") as aar:
                aar.writestr("jni/x86_64/libx.so", b"")
            with self.assertRaisesRegex(BuilderError, "only for x86_64"):
                android_libraries._extract(artifact, archive, "arm64-v8a")

    @staticmethod
    def folder(*parts) -> Path:
        path = Path(*parts)
        path.mkdir(parents=True, exist_ok=True)
        return path


@unittest.skipUnless(__import__("android_toolchain").find_jdk(), "needs a JDK for the adaptive icon tool")
class LauncherIconTests(unittest.TestCase):
    """A plain bitmap launcher icon gets a white plate on Android 8+; the builder must emit an adaptive icon."""

    def build_icon(self, root: Path, pixel) -> Path:
        import types
        import android_toolchain
        import build
        _write_png(root / "AppIcon.png", 64, pixel)
        build._write_launcher_icon(types.SimpleNamespace(jdk=android_toolchain.find_jdk()), root / "AppIcon.png", root / "res")
        return root / "res"

    def test_opaque_icon_gets_layers_per_density_and_its_border_colour(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            res = self.build_icon(Path(tmp), lambda x, y: (240, 140, 30, 255))
            adaptive = ET.parse(res / "mipmap-anydpi-v26" / "ic_launcher.xml").getroot()
            colour = ET.parse(res / "values" / "ic_launcher.xml").getroot().find("color").text
            sizes = {bucket: _png_size(res / f"mipmap-{bucket}" / "ic_launcher_foreground.png")
                     for bucket in ("mdpi", "hdpi", "xhdpi", "xxhdpi", "xxxhdpi")}
        self.assertEqual(adaptive.tag, "adaptive-icon")
        self.assertEqual(adaptive.find("background").get(ANDROID + "drawable"), "@color/ic_launcher_background")
        self.assertEqual(adaptive.find("foreground").get(ANDROID + "drawable"), "@mipmap/ic_launcher_foreground")
        self.assertEqual(colour, "#FFF08C1E")
        self.assertEqual(sizes, {"mdpi": (108, 108), "hdpi": (162, 162), "xhdpi": (216, 216),
                                 "xxhdpi": (324, 324), "xxxhdpi": (432, 432)})

    def test_transparent_icon_keeps_a_transparent_background(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            res = self.build_icon(Path(tmp), lambda x, y: (220, 40, 40, 255) if 16 <= x < 48 and 16 <= y < 48 else (0, 0, 0, 0))
            colour = ET.parse(res / "values" / "ic_launcher.xml").getroot().find("color").text
        self.assertEqual(colour, "#00000000")


class ManifestOptionTests(unittest.TestCase):
    """The build options that add manifest entries: notifications, backgroundAudio, permissions."""

    @classmethod
    def setUpClass(cls) -> None:
        spec = importlib.util.spec_from_file_location(
            "funke_android_build_tests", REPO_ROOT / "platforms" / "Funke.Platform.Android" / "Builder" / "build.py")
        cls.build = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(cls.build)

    @staticmethod
    def request(**options: str) -> SimpleNamespace:
        return SimpleNamespace(option=lambda name: str(options.get(name, "")))

    def test_manifest_attributes_round_trip_once_with_and_without_libraries(self):
        request = self.request(orientation="landscape")
        request.app_name = 'Game @ORIENTATION@ "R&D" <猫>'
        request.version = '1.0 R&D @APP_NAME@ <beta>'
        request.options = {}
        request.icon_path = None
        text = self.build._render_manifest(request, "com.game.test", 26, None)
        library = '<manifest package="com.lib"><application/></manifest>'
        for xml in (text, android_manifest.merge(text, [("lib", library)], {"applicationId": "com.game.test"})):
            manifest = ET.fromstring(xml)
            self.assertEqual(manifest.get(ANDROID + "versionName"), request.version)
            app = manifest.find("application")
            self.assertEqual(app.get(ANDROID + "label"), request.app_name)
            self.assertEqual(app.find("activity").get(ANDROID + "label"), request.app_name)
            self.assertEqual(app.find("activity").get(ANDROID + "screenOrientation"), "landscape")

    def permissions(self, **options: str) -> list[str]:
        lines = self.build._permission_lines(self.build._permissions_option(self.request(**options)))
        manifest = ET.fromstring(f'<manifest xmlns:android="http://schemas.android.com/apk/res/android">{lines}</manifest>')
        return [element.get(f"{ANDROID}name") for element in manifest]

    def test_notifications_declare_the_receiver_and_its_permissions(self) -> None:
        self.assertEqual(self.permissions(notifications="true"),
                         ["android.permission.POST_NOTIFICATIONS", "android.permission.RECEIVE_BOOT_COMPLETED"])
        services = self.build._services(self.request(notifications="yes"))
        receiver = ET.fromstring(f'<application xmlns:android="http://schemas.android.com/apk/res/android">{services}</application>')[0]
        self.assertEqual(receiver.get(f"{ANDROID}name"), "dev.funke.player.FunkeNotificationReceiver")
        self.assertEqual(receiver.get(f"{ANDROID}exported"), "false")
        actions = [a.get(f"{ANDROID}name") for a in receiver.iter("action")]
        self.assertEqual(actions, ["android.intent.action.BOOT_COMPLETED", "android.intent.action.MY_PACKAGE_REPLACED"])

    def test_no_option_adds_nothing(self) -> None:
        self.assertEqual(self.permissions(), [])
        self.assertEqual(self.build._services(self.request(notifications="false")), "")

    def test_a_permission_named_twice_is_declared_once(self) -> None:
        names = self.permissions(notifications="true", backgroundAudio="on", permissions="POST_NOTIFICATIONS, READ_MEDIA_AUDIO")
        self.assertEqual(names.count("android.permission.POST_NOTIFICATIONS"), 1)
        self.assertIn("android.permission.FOREGROUND_SERVICE_MEDIA_PLAYBACK", names)
        self.assertIn("android.permission.READ_MEDIA_AUDIO", names)
        self.assertIn("FunkeAudioService", self.build._services(self.request(notifications="true", backgroundAudio="true")))

    def test_location_and_biometrics_declare_their_permissions(self) -> None:
        self.assertEqual(self.permissions(location="precise"),
                         ["android.permission.ACCESS_FINE_LOCATION", "android.permission.ACCESS_COARSE_LOCATION"])
        self.assertEqual(self.permissions(location="true"), self.permissions(location="precise"))
        self.assertEqual(self.permissions(location="approximate"), ["android.permission.ACCESS_COARSE_LOCATION"])
        self.assertEqual(self.permissions(location="false", biometrics="true"), ["android.permission.USE_BIOMETRIC"])
        with self.assertRaises(self.build.BuilderError):
            self.permissions(location="everywhere")

    def test_template_declares_the_request_activities_provider_and_speech_query(self) -> None:
        template = (REPO_ROOT / "platforms" / "Funke.Platform.Android" / "Template" / "AndroidManifest.xml").read_text(encoding="utf-8")
        for placeholder in ("@ICON_ATTRIBUTE@", "@ACTIVITY_THEME@", "@PERMISSIONS@", "@DEEP_LINKS@", "@SERVICES@"):
            template = template.replace(placeholder, "")
        for placeholder in ("@APP_ID@", "@VERSION_CODE@", "@VERSION_NAME@", "@MIN_SDK@", "@TARGET_SDK@", "@APP_NAME@", "@ORIENTATION@"):
            template = template.replace(placeholder, "x")
        manifest = ET.fromstring(template)
        application = manifest.find("application")
        activities = {a.get(f"{ANDROID}name"): a for a in application.findall("activity")}
        for name in ("dev.funke.player.FunkeRequestActivity", "dev.funke.player.FunkeWebActivity"):
            self.assertEqual(activities[name].get(f"{ANDROID}exported"), "false")
        provider = application.find("provider")
        self.assertEqual(provider.get(f"{ANDROID}name"), "dev.funke.player.FunkeFileProvider")
        self.assertEqual(provider.get(f"{ANDROID}authorities"), "x.funke.files")
        self.assertEqual(provider.get(f"{ANDROID}exported"), "false")
        self.assertEqual(provider.get(f"{ANDROID}grantUriPermissions"), "true")
        actions = [a.get(f"{ANDROID}name") for a in manifest.find("queries").iter("action")]
        self.assertEqual(actions, ["android.intent.action.TTS_SERVICE"])

    def filters(self, option: str) -> list[ET.Element]:
        text = self.build._deep_link_filters(option)
        return list(ET.fromstring(f'<activity xmlns:android="http://schemas.android.com/apk/res/android">{text}</activity>'))

    def test_deep_links_add_one_browsable_view_filter_each(self) -> None:
        filters = self.filters("kompass, kompass://checkin, https://example.com/app/")
        self.assertEqual(len(filters), 3)
        for element in filters:
            self.assertEqual([a.get(f"{ANDROID}name") for a in element.iter("action")], ["android.intent.action.VIEW"])
            self.assertEqual([c.get(f"{ANDROID}name") for c in element.iter("category")],
                             ["android.intent.category.DEFAULT", "android.intent.category.BROWSABLE"])
        data = [element.find("data").attrib for element in filters]
        self.assertEqual(data[0], {f"{ANDROID}scheme": "kompass"})
        self.assertEqual(data[1], {f"{ANDROID}scheme": "kompass", f"{ANDROID}host": "checkin"})
        self.assertEqual(data[2], {f"{ANDROID}scheme": "https", f"{ANDROID}host": "example.com", f"{ANDROID}pathPrefix": "/app/"})
        # Only web links ask Android to verify them as App Links.
        self.assertIsNone(filters[0].get(f"{ANDROID}autoVerify"))
        self.assertEqual(filters[2].get(f"{ANDROID}autoVerify"), "true")

    def test_no_deep_links_add_nothing(self) -> None:
        self.assertEqual(self.build._deep_link_filters(""), "")
        self.assertEqual(self.build._deep_link_filters(" , "), "")

    def test_invalid_deep_links_fail_the_build(self) -> None:
        for option in ("Kompass", "kompass://checkin?day=1", "https", "https://", "2fa://x", "kompass://host:80"):
            with self.subTest(option=option), self.assertRaises(self.build.BuilderError):
                self.build._deep_link_filters(option)

    def launch_background(self, project: dict | str) -> str | None:
        with tempfile.TemporaryDirectory() as tmp:
            text = project if isinstance(project, str) else json.dumps(project)
            (Path(tmp) / "project.json").write_text(text, encoding="utf-8")
            return self.build._launch_background(Path(tmp))

    def test_launch_screen_takes_the_splash_background(self) -> None:
        light = {"splashScreen": {"enabled": True, "backgroundR": 0.945, "backgroundG": 0.96, "backgroundB": 0.976}}
        self.assertEqual(self.launch_background(light), "#FFF1F5F9")
        # project.json written before the splash fields existed: the engine's default splash colour.
        self.assertEqual(self.launch_background({}), "#FF0D0D12")
        self.assertIsNone(self.launch_background({"splashScreen": {"enabled": False, "backgroundR": 1}}))
        self.assertIsNone(self.launch_background("not json"))

    def test_launch_theme_sets_the_window_and_android_12_splash_background(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            res = Path(tmp)
            self.build._write_launch_theme("#FFFFFFFF", res)
            base = ET.parse(res / "values" / "funke_launch.xml").getroot()
            v31 = ET.parse(res / "values-v31" / "funke_launch.xml").getroot()
        self.assertEqual(base.find("color").text, "#FFFFFFFF")
        for root, items in ((base, {"android:windowBackground"}),
                            (v31, {"android:windowBackground", "android:windowSplashScreenBackground"})):
            style = root.find("style")
            self.assertEqual(style.get("name"), self.build.LAUNCH_THEME)
            self.assertEqual({item.get("name") for item in style}, items)
            self.assertTrue(all(item.text == "@color/funke_launch_background" for item in style))

    def test_a_transparent_icon_that_would_vanish_gets_a_plate_on_the_launch_screen(self) -> None:
        plate = self.build._launch_icon_plate
        # White default logo, transparent background, on a white or light launch screen: dark plate.
        self.assertEqual(plate("#00000000", "#FFF4F4F4", "#FFFFFFFF"), self.build.DARK_ICON_PLATE)
        self.assertEqual(plate("#00000000", "#FFF4F4F4", "#FFF1F5F9"), self.build.DARK_ICON_PLATE)
        # Dark logo on a dark launch screen: white plate.
        self.assertEqual(plate("#00000000", "#FF202020", "#FF0D0D12"), "#FFFFFFFF")
        # Enough contrast already, or the icon brings its own background: no plate.
        self.assertIsNone(plate("#00000000", "#FFF4F4F4", "#FF0D0D12"))
        self.assertIsNone(plate("#FFFFFFFF", "#FFF4F4F4", "#FFFFFFFF"))

    def test_launch_theme_sets_the_icon_plate_only_on_android_12(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            res = Path(tmp)
            self.build._write_launch_theme("#FFFFFFFF", res, "#FF1F2229")
            base = ET.parse(res / "values" / "funke_launch.xml").getroot()
            v31 = ET.parse(res / "values-v31" / "funke_launch.xml").getroot()
        colors = {c.get("name"): c.text for c in base.findall("color")}
        self.assertEqual(colors["funke_launch_icon_plate"], "#FF1F2229")
        self.assertNotIn("android:windowSplashScreenIconBackgroundColor", {i.get("name") for i in base.find("style")})
        items = {i.get("name"): i.text for i in v31.find("style")}
        self.assertEqual(items["android:windowSplashScreenIconBackgroundColor"], "@color/funke_launch_icon_plate")


if __name__ == "__main__":
    unittest.main()
