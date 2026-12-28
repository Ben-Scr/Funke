#!/usr/bin/env python3
"""Funke.Platform.Android builder (Funke Platform Builder protocol v1).

Produces a signed arm64-v8a APK, and for Release an Android App Bundle for Google Play, without Gradle:
CMake/NDK builds libmain.so (engine, runtime, Mono backend), the game's packages add Java sources, Maven
AARs/JARs and manifest entries (android_libraries.py), aapt2 links the merged manifest and resources,
javac + d8 build the dex files, then zipalign + apksigner finish the APK and bundletool + jarsigner the AAB.
"""

from __future__ import annotations

import hashlib
import json
import os
import re
import shutil
import sys
import tempfile
import zipfile
from pathlib import Path
from xml.sax.saxutils import escape

PACKAGE_ROOT = Path(__file__).resolve().parents[1]


def _bootstrap_sdk_path(engine_root: Path | None) -> None:
    roots = [engine_root] if engine_root else []
    roots += [Path(os.environ["FUNKE_ROOT"])] if os.environ.get("FUNKE_ROOT") else []
    roots.append(PACKAGE_ROOT.parents[1])  # engine checkout layout: <root>/platforms/<package>
    for root in roots:
        sdk = root / "scripts" / "platform"
        if (sdk / "funke_platform_sdk").is_dir():
            sys.path.insert(0, str(sdk))
            return


def _engine_root_from_argv() -> Path | None:
    argv = sys.argv
    for i, arg in enumerate(argv):
        if arg == "--engine-root" and i + 1 < len(argv):
            return Path(argv[i + 1])
        if arg == "--request" and i + 1 < len(argv):
            try:
                import json
                return Path(json.loads(Path(argv[i + 1]).read_text(encoding="utf-8"))["engineRoot"])
            except (OSError, KeyError, ValueError):
                return None
    return None


_bootstrap_sdk_path(_engine_root_from_argv())
sys.path.insert(0, str(Path(__file__).resolve().parent))

from funke_platform_sdk.bolt_aot import prepare_bolt
from funke_platform_sdk import (  # noqa: E402
    BuildRequest, BuilderError, emit_log, emit_progress, find_cmake, platform_cache, prepare_native_packages, run,
    run_builder,
)
from funke_platform_sdk.deps import CMakeToolchain, build_dawn, build_sdl3  # noqa: E402
from funke_platform_sdk.orientation import ANDROID_SCREEN_ORIENTATION, project_orientation  # noqa: E402
from funke_platform_sdk.tools import set_log_file  # noqa: E402

import android_abi  # noqa: E402
import android_bundle  # noqa: E402
import android_libraries  # noqa: E402
import android_manifest  # noqa: E402
import android_toolchain  # noqa: E402

TARGET = android_abi.SUPPORTED[android_abi.DEFAULT]
ABI = TARGET.name
RID = TARGET.rid
MONO_PACKAGE = "Funke.ScriptRuntime.Mono"


def _find_mono_package(engine_root: Path) -> Path:
    candidates = [PACKAGE_ROOT.parent / MONO_PACKAGE, engine_root / "platforms" / MONO_PACKAGE]
    for candidate in candidates:
        if (candidate / "funke-package.lua").is_file():
            return candidate
    raise BuilderError(f"{MONO_PACKAGE} is not installed; it is required for C# scripting on Android.")


def describe() -> dict:
    return {
        "platform": "Android",
        "displayName": "Android",
        "hosts": ["windows", "macos", "linux"],
        "artifact": "aab or apk",
        "architectures": list(android_abi.SUPPORTED),
        "options": {
            "abi": "processor architecture; " + ", ".join(android_abi.SUPPORTED) + " is the only one supported",
            "orientation": "raw android:screenOrientation value; overrides the project's Mobile > Orientation setting",
            "backgroundAudio": "true declares the foreground media service Audio.PlayInBackground needs (keeps playing with the app closed)",
            "notifications": "true declares what Notifications.Schedule needs: the alarm receiver (also restores reminders after a reboot) and the POST_NOTIFICATIONS permission",
            "deepLinks": "links that open the app, comma separated: kompass (any kompass:// link), kompass://checkin, https://example.com/app (https links are verified App Links and need the site's assetlinks.json); scripts read them with DeepLinks.TryTakeOpened",
            "location": "precise (or true) declares fine + coarse location for GeoLocation, approximate only coarse",
            "biometrics": "true declares USE_BIOMETRIC for Biometrics.Authenticate (fingerprint / face prompt)",
            "permissions": "extra manifest permissions, comma separated (READ_MEDIA_AUDIO, READ_EXTERNAL_STORAGE:32 = maxSdkVersion 32)",
            "keystore": "path to a release keystore (debug key when empty)",
            "keystorePassword": "env:NAME reads it from the environment instead of the .build file",
            "keyAlias": "", "keyPassword": "defaults to keystorePassword; env:NAME works here too",
            "sdkPath": "Android SDK (defaults to ANDROID_HOME / Android Studio / Unity's bundled SDK)",
            "ndkPath": "Android NDK (defaults to the newest NDK inside the SDK)",
            "jdkPath": "JDK 17+ (defaults to JAVA_HOME / Android Studio's JBR)",
            "versionCode": "integer, derived from the version when empty",
            "aot": "true precompiles C# scripts ahead of time (Mono AOT); default: on for Release, off for Development",
            "aotLlvm": "true optimizes the AOT code with LLVM (faster code, but Mono miscompiles some float-struct calls on arm64); default false",
            "appBundle": "true also builds the .aab Google Play needs; default: on for Release, off for Development",
            "bundletoolPath": "bundletool-all.jar to use (downloaded once when empty)",
            "admobAppId": "Funke.Ads: the AdMob app ID (ca-app-pub-...~...); packages may read more options like this",
        },
    }


def check(engine_root: Path | None) -> dict:
    toolchain, issues = android_toolchain.resolve()
    try:
        find_cmake(engine_root)
    except BuilderError as error:
        issues.append({"severity": "error", "message": str(error), "fix": "Install CMake 3.22 or newer."})
    if toolchain and not toolchain.ninja and not shutil.which("ninja"):
        issues.append({"severity": "error", "message": "Ninja not found.",
                       "fix": "Install the 'CMake' package in the Android SDK Manager (it bundles Ninja)."})
    if engine_root:
        for required in (engine_root / "External" / "SDL" / "CMakeLists.txt", engine_root / "External" / "dawn" / "CMakeLists.txt"):
            if not required.is_file():
                issues.append({"severity": "error", "message": f"Engine source missing: {required}",
                               "fix": "Use an engine checkout with submodules and Dawn set up."})
    return {"ok": not any(i["severity"] == "error" for i in issues), "issues": issues,
            "details": {"sdk": str(toolchain.sdk) if toolchain else "", "ndk": str(toolchain.ndk) if toolchain else "",
                        "jdk": str(toolchain.jdk) if toolchain else ""}}


def _sanitize_identifier(text: str) -> str:
    part = re.sub(r"[^A-Za-z0-9_]", "", text.replace(" ", "_").replace("-", "_")).lower()
    if not part or part[0].isdigit():
        part = "app" + part
    return part


def _app_id(request: BuildRequest) -> str:
    if request.app_id:
        return request.app_id
    company = _sanitize_identifier(request.company or "funke")
    return f"com.{company}.{_sanitize_identifier(request.project_name)}"


def _render_manifest(request: BuildRequest, app_id: str, min_sdk: int, launch_background: str | None) -> str:
    def attribute(value: str) -> str:
        return escape(value, {'"': "&quot;", "\t": "&#9;", "\n": "&#10;", "\r": "&#13;"})

    orientation = request.option("orientation") or ANDROID_SCREEN_ORIENTATION[project_orientation(request.content_dir)]
    template = (PACKAGE_ROOT / "Template" / "AndroidManifest.xml").read_text(encoding="utf-8")
    replacements = {
        "@APP_ID@": attribute(app_id),
        "@VERSION_CODE@": str(_version_code(request)),
        "@VERSION_NAME@": attribute(request.version),
        "@MIN_SDK@": str(min_sdk),
        "@TARGET_SDK@": str(android_toolchain.TARGET_SDK),
        "@APP_NAME@": attribute(request.app_name),
        "@ORIENTATION@": attribute(orientation),
        "@PERMISSIONS@": _permission_lines(_permissions_option(request)),
        "@SERVICES@": _services(request),
        "@DEEP_LINKS@": _deep_link_filters(request.option("deepLinks")),
        "@ICON_ATTRIBUTE@": 'android:icon="@mipmap/ic_launcher" android:roundIcon="@mipmap/ic_launcher"'
                            if request.icon_path and request.icon_path.is_file() else "",
        "@ACTIVITY_THEME@": f'android:theme="@style/{LAUNCH_THEME}"' if launch_background else "",
    }
    return re.sub(r"@[A-Z_]+@", lambda match: replacements[match[0]], template)


def _version_code(request: BuildRequest) -> int:
    explicit = str(request.options.get("versionCode") or "").strip()
    if explicit.isdigit():
        return int(explicit)
    numbers = [int(n) for n in re.findall(r"\d+", request.version)[:3]] + [0, 0, 0]
    return max(1, numbers[0] * 10000 + numbers[1] * 100 + numbers[2])


_BACKGROUND_AUDIO_PERMISSIONS = "FOREGROUND_SERVICE, FOREGROUND_SERVICE_MEDIA_PLAYBACK, POST_NOTIFICATIONS"
_BACKGROUND_AUDIO_SERVICE = ('        <service android:name="dev.funke.player.FunkeAudioService" '
                             'android:foregroundServiceType="mediaPlayback" android:exported="false" />\n')


# Notifications.Schedule: alarms land in this receiver, which also restores them after a reboot or an app update.
# System broadcasts reach non-exported receivers, so nothing outside the app can trigger it.
_NOTIFICATION_PERMISSIONS = "POST_NOTIFICATIONS, RECEIVE_BOOT_COMPLETED"
_NOTIFICATION_RECEIVER = (
    '        <receiver android:name="dev.funke.player.FunkeNotificationReceiver" android:exported="false">\n'
    '            <intent-filter>\n'
    '                <action android:name="android.intent.action.BOOT_COMPLETED" />\n'
    '                <action android:name="android.intent.action.MY_PACKAGE_REPLACED" />\n'
    '            </intent-filter>\n'
    '        </receiver>\n')


_DEEP_LINK = re.compile(r"^(?P<scheme>[a-z][a-z0-9+.-]*)(?::(?://(?P<host>[^/:?#\s]*)(?P<path>/[^?#\s]*)?)?)?$")


def _xml_attribute(value: str) -> str:
    return value.replace("&", "&amp;").replace('"', "&quot;").replace("<", "&lt;").replace(">", "&gt;")


def _deep_link_filters(option: str) -> str:
    """"kompass, kompass://checkin, https://example.com/app" -> one VIEW/BROWSABLE intent-filter per entry.
    http(s) entries ask Android to verify them as App Links, which needs the site's /.well-known/assetlinks.json."""
    filters = []
    for entry in (part.strip() for part in option.split(",")):
        if not entry:
            continue
        match = _DEEP_LINK.match(entry)
        if not match:
            raise BuilderError(f"deepLinks: '{entry}' is not a link like kompass, kompass://checkin or https://example.com/app "
                               "(lowercase scheme, no query).")
        scheme, host, path = match.group("scheme"), match.group("host") or "", match.group("path") or ""
        web = scheme in ("http", "https")
        if web and not host:
            raise BuilderError(f"deepLinks: '{entry}' needs a host; an http(s) filter without one would claim every web link.")
        data = f'android:scheme="{_xml_attribute(scheme)}"'
        if host:
            data += f' android:host="{_xml_attribute(host)}"'
        if path and path != "/":
            data += f' android:pathPrefix="{_xml_attribute(path)}"'
        verify = ' android:autoVerify="true"' if web else ""
        filters.append(
            f'            <intent-filter{verify}>\n'
            '                <action android:name="android.intent.action.VIEW" />\n'
            '                <category android:name="android.intent.category.DEFAULT" />\n'
            '                <category android:name="android.intent.category.BROWSABLE" />\n'
            f'                <data {data} />\n'
            '            </intent-filter>\n')
    return "".join(filters)


def _enabled(request: BuildRequest, option: str) -> bool:
    return request.option(option).strip().lower() in ("1", "true", "yes", "on")


def _background_audio(request: BuildRequest) -> bool:
    return _enabled(request, "backgroundAudio")


def _notifications(request: BuildRequest) -> bool:
    return _enabled(request, "notifications")


def _location_permissions(request: BuildRequest) -> str:
    value = request.option("location").strip().lower()
    if value in ("", "0", "false", "no", "off", "none"):
        return ""
    if value in ("precise", "fine", "true", "1", "yes", "on"):
        return "ACCESS_FINE_LOCATION, ACCESS_COARSE_LOCATION"
    if value in ("approximate", "coarse"):
        return "ACCESS_COARSE_LOCATION"
    raise BuilderError(f"Invalid Android location option '{value}': use precise, approximate or false.")


def _permissions_option(request: BuildRequest) -> str:
    parts = [request.option("permissions")]
    if _background_audio(request):
        parts.append(_BACKGROUND_AUDIO_PERMISSIONS)
    if _notifications(request):
        parts.append(_NOTIFICATION_PERMISSIONS)
    parts.append(_location_permissions(request))
    if _enabled(request, "biometrics"):
        parts.append("USE_BIOMETRIC")
    return ", ".join(part for part in parts if part.strip())


def _services(request: BuildRequest) -> str:
    return (_BACKGROUND_AUDIO_SERVICE if _background_audio(request) else "") + \
           (_NOTIFICATION_RECEIVER if _notifications(request) else "")


def _permission_lines(option: str) -> str:
    """"READ_MEDIA_AUDIO, READ_EXTERNAL_STORAGE:32" -> <uses-permission> lines; bare names get the android.permission. prefix.
    A permission listed twice (by the user and by an option) is declared once."""
    lines = []
    seen = set()
    for entry in (part.strip() for part in option.split(",")):
        if not entry:
            continue
        name, _, max_sdk = entry.partition(":")
        name = name.strip()
        if not re.fullmatch(r"[A-Za-z0-9_.]+", name):
            raise BuilderError(f"Invalid Android permission '{entry}'.")
        if "." not in name:
            name = "android.permission." + name
        if name in seen:
            continue
        seen.add(name)
        max_attribute = f' android:maxSdkVersion="{int(max_sdk)}"' if max_sdk.strip().isdigit() else ""
        lines.append(f'    <uses-permission android:name="{name}"{max_attribute} />\n')
    return "".join(lines)


def _ndk_toolchain(tc: android_toolchain.AndroidToolchain, min_sdk: int = android_toolchain.MIN_SDK) -> CMakeToolchain:
    ninja = tc.ninja or (Path(shutil.which("ninja")) if shutil.which("ninja") else None)
    return CMakeToolchain(
        key=f"Android/{ABI}",
        configure_args=[
            f"-DCMAKE_TOOLCHAIN_FILE={tc.ndk / 'build' / 'cmake' / 'android.toolchain.cmake'}",
            f"-DANDROID_ABI={ABI}",
            f"-DANDROID_PLATFORM=android-{min_sdk}",
            "-DANDROID_STL=c++_static",
            # 16 KB page support: Google Play rejects apps targeting Android 15+ whose libraries lack it.
            "-DANDROID_SUPPORT_FLEXIBLE_PAGE_SIZES=ON",
        ],
        generator="Ninja",
        make_program=ninja,
    )


def _build_native(request: BuildRequest, tc: android_toolchain.AndroidToolchain, cmake_tc: CMakeToolchain,
                  sdl3: Path, dawn, mono_pack, mono_package: Path, native_packages: Path, bolt_args: list[str], min_sdk: int) -> Path:
    cmake = find_cmake(request.engine_root)
    engine_key = hashlib.sha256(str(request.engine_root.resolve()).encode()).hexdigest()[:10]
    api_suffix = f"-api{min_sdk}" if min_sdk != android_toolchain.MIN_SDK else ""
    # modules_key separates the caches of builds with and without a script language host (and so without Mono).
    build_dir = platform_cache("Android", ABI, f"player-{engine_key}-{request.configuration}-{request.modules_key}{api_suffix}")
    args = [
        f"-DFUNKE_ROOT={request.engine_root.as_posix()}",
        f"-DFUNKE_MONO_PACKAGE={mono_package.as_posix() if mono_pack else ''}",
        f"-DFUNKE_MONO_PACK_NATIVE={mono_pack.native_dir.as_posix() if mono_pack else ''}",
        f"-DFUNKE_SDL3_DIR={sdl3.as_posix()}",
        f"-DFUNKE_DAWN_LIBRARY={dawn.library.as_posix()}",
        "-DFUNKE_DAWN_INCLUDE_DIRS=" + ";".join(p.as_posix() for p in dawn.include_dirs),
        f"-DFUNKE_CONFIGURATION={request.configuration}",
        f"-DFUNKE_ENTITY_BITS={request.entity_bits}",
        f"-DFUNKE_NATIVE_PACKAGES={native_packages.as_posix()}",
        *request.cmake_module_args(),
        *bolt_args,
        "-DCMAKE_BUILD_TYPE=" + ("Release" if request.is_release else "RelWithDebInfo"),
    ]
    run(cmake_tc.configure_command(cmake, PACKAGE_ROOT / "Native", build_dir, args), label="CMake configure (libmain)")
    run([str(cmake), "--build", str(build_dir), "--target", "main", "--parallel"], label="Compile engine (libmain.so)")
    lib = build_dir / "libmain.so"
    if not lib.is_file():
        raise BuilderError(f"libmain.so was not produced in {build_dir}")
    return lib


def _write_launcher_icon(tc: android_toolchain.AndroidToolchain, icon: Path, res: Path) -> tuple[str, str]:
    """Adaptive launcher icon. A plain bitmap icon makes Android 8+ launchers shrink it onto a white plate.
    Returns the background layer's #AARRGGBB and the icon's mean opaque colour."""
    res.mkdir(parents=True, exist_ok=True)
    java = tc.jdk / "bin" / ("java.exe" if os.name == "nt" else "java")
    output = run([str(java), "-Djava.awt.headless=true", str(Path(__file__).resolve().parent / "AdaptiveIcon.java"),
                  str(icon), str(res)], label="adaptive icon")
    match = re.search(r"^background=(#[0-9A-F]{8})$", output, re.MULTILINE)
    foreground = re.search(r"^foreground=(#[0-9A-F]{8})$", output, re.MULTILINE)
    if not match or not foreground:
        raise BuilderError("The adaptive icon tool reported no background colour.")
    (res / "values").mkdir(exist_ok=True)
    (res / "values" / "ic_launcher.xml").write_text(
        '<?xml version="1.0" encoding="utf-8"?>\n<resources>\n'
        f'    <color name="ic_launcher_background">{match.group(1)}</color>\n</resources>\n', encoding="utf-8")
    (res / "mipmap-anydpi-v26").mkdir(exist_ok=True)
    (res / "mipmap-anydpi-v26" / "ic_launcher.xml").write_text(
        '<?xml version="1.0" encoding="utf-8"?>\n'
        '<adaptive-icon xmlns:android="http://schemas.android.com/apk/res/android">\n'
        '    <background android:drawable="@color/ic_launcher_background"/>\n'
        '    <foreground android:drawable="@mipmap/ic_launcher_foreground"/>\n'
        '</adaptive-icon>\n', encoding="utf-8")
    return match.group(1), foreground.group(1)


LAUNCH_THEME = "FunkeLaunch"


def _launch_background(content_dir: Path) -> str | None:
    """#AARRGGBB of the engine splash background, or None when the game shows no splash screen.
    Without it Android's launch screen is black, which flashes before a light splash."""
    try:
        project = json.loads((content_dir / "project.json").read_text(encoding="utf-8-sig"))
    except (OSError, ValueError):
        return None
    splash = project.get("splashScreen")
    splash = splash if isinstance(splash, dict) else {}
    if not splash.get("enabled", True):
        return None
    defaults = {"backgroundR": 0.05, "backgroundG": 0.05, "backgroundB": 0.07}

    def channel(key: str) -> int:
        value = splash.get(key, defaults[key])
        value = float(value) if isinstance(value, (int, float)) and not isinstance(value, bool) else defaults[key]
        return round(min(max(value, 0.0), 1.0) * 255)

    return "#FF{:02X}{:02X}{:02X}".format(channel("backgroundR"), channel("backgroundG"), channel("backgroundB"))


DARK_ICON_PLATE = "#FF1F2229"


def _luminance(argb: str) -> float:
    def linear(c: int) -> float:
        c = c / 255
        return c / 12.92 if c <= 0.04045 else ((c + 0.055) / 1.055) ** 2.4
    r, g, b = (int(argb[i:i + 2], 16) for i in (3, 5, 7))
    return 0.2126 * linear(r) + 0.7152 * linear(g) + 0.0722 * linear(b)


def _contrast(a: str, b: str) -> float:
    la, lb = sorted((_luminance(a), _luminance(b)), reverse=True)
    return (la + 0.05) / (lb + 0.05)


def _launch_icon_plate(icon_background: str, icon_foreground: str, launch_background: str) -> str | None:
    """A plate behind the icon on Android 12+'s launch screen, or None. Only an icon without a background of its
    own needs one, and only when it would almost vanish on the launch colour (the white default logo on white)."""
    if icon_background[1:3] != "00" or icon_foreground[1:3] == "00":
        return None
    if _contrast(icon_foreground, launch_background) >= 2.0:
        return None
    return "#FFFFFFFF" if _contrast(icon_foreground, "#FFFFFFFF") > _contrast(icon_foreground, DARK_ICON_PLATE) \
        else DARK_ICON_PLATE


def _write_launch_theme(color: str, res: Path, icon_plate: str | None = None) -> None:
    """Launch theme in the splash colour: the window background before the first frame, and on Android 12+
    the background of the system launch screen (which shows the launcher icon on it)."""
    v31 = '        <item name="android:windowSplashScreenBackground">@color/funke_launch_background</item>\n'
    if icon_plate:
        v31 += '        <item name="android:windowSplashScreenIconBackgroundColor">@color/funke_launch_icon_plate</item>\n'
    for folder, extra in (("values", ""), ("values-v31", v31)):
        (res / folder).mkdir(parents=True, exist_ok=True)
        colors = ""
        if folder == "values":
            colors = f'    <color name="funke_launch_background">{color}</color>\n'
            if icon_plate:
                colors += f'    <color name="funke_launch_icon_plate">{icon_plate}</color>\n'
        (res / folder / "funke_launch.xml").write_text(
            '<?xml version="1.0" encoding="utf-8"?>\n<resources>\n'
            + colors
            + f'    <style name="{LAUNCH_THEME}" parent="@android:style/Theme.NoTitleBar.Fullscreen">\n'
            '        <item name="android:windowBackground">@color/funke_launch_background</item>\n'
            + extra
            + '    </style>\n</resources>\n', encoding="utf-8")


def _build_dex(tc: android_toolchain.AndroidToolchain, engine_root: Path, extra_sources: list[Path],
               libraries: list[Path]) -> list[Path]:
    """classes.dex (classes2.dex, ... once the libraries exceed one dex file's 64K method limit)."""
    sources = sorted((engine_root / "External" / "SDL" / "android-project" / "app" / "src" / "main" / "java").rglob("*.java"))
    sources += sorted((PACKAGE_ROOT / "Java").rglob("*.java"))
    sources += extra_sources
    digest = hashlib.sha256(f"{tc.platform_jar}:{tc.d8}:{android_toolchain.MIN_SDK}".encode())
    for path in [*sources, *libraries]:
        digest.update(str(path).encode())
        digest.update(hashlib.sha256(path.read_bytes()).digest())
    cache = platform_cache("Android", "java", digest.hexdigest()[:16])
    ready = cache / "complete"
    if files := _dex_files(ready):
        return files

    # d8 can leave classes.dex behind on failure. Publish all outputs together after it returns.
    with tempfile.TemporaryDirectory(dir=cache) as temporary:
        work = Path(temporary)
        out = work / "dex"
        out.mkdir()
        _compile_dex(tc, sources, libraries, work, out)
        files = _dex_files(out, published=False)
        if not files:
            raise BuilderError("d8 did not produce a complete set of dex files")
        (out / "count").write_text(str(len(files)), encoding="ascii")
        if ready.exists() and not _dex_files(ready):
            shutil.rmtree(ready)
        try:
            out.rename(ready)
        except OSError:
            # A simultaneous build may have published the same input first.
            if not _dex_files(ready):
                raise
        return _dex_files(ready)


def _compile_dex(tc, sources: list[Path], libraries: list[Path], work: Path, out: Path) -> None:
    classes = work / "classes"
    classes.mkdir()
    # Argument files keep long source and jar lists under the Windows command-line limit.
    javac_args = work / "javac.args"
    javac_args.write_text("\n".join('"' + s.as_posix() + '"' for s in sources), encoding="utf-8")
    classpath = os.pathsep.join(str(p) for p in [tc.platform_jar, *libraries])
    run([str(tc.javac), "-J-Duser.language=en", "-nowarn", "-encoding", "UTF-8", "-source", "8", "-target", "8",
         "-Xlint:-options", "-bootclasspath", str(tc.platform_jar), "-classpath", classpath,
         "-d", str(classes), f"@{javac_args}"], label="javac")
    # d8 reads one path per line, without quotes.
    d8_args = work / "d8.args"
    d8_args.write_text("\n".join(str(p) for p in [*classes.rglob("*.class"), *libraries]), encoding="utf-8")
    run([str(tc.d8), "--release", "--min-api", str(android_toolchain.MIN_SDK), "--lib", str(tc.platform_jar),
         "--output", str(out), f"@{d8_args}"], env={"JAVA_HOME": str(tc.jdk)}, label="d8")


def _dex_files(directory: Path, *, published: bool = True) -> list[Path]:
    files = list(directory.glob("classes*.dex"))
    expected = [directory / ("classes.dex" if i == 1 else f"classes{i}.dex") for i in range(1, len(files) + 1)]
    if published:
        marker = directory / "count"
        if not marker.is_file() or marker.read_bytes() != str(len(files)).encode("ascii"):
            return []
    return expected if all(p.is_file() and p.stat().st_size > 0 for p in expected) else []


def _stage_payload(request: BuildRequest, mono_pack, assets_dir: Path) -> None:
    """assets/payload/{game,managed}; _write_payload_listing finishes it once everything is in place."""
    payload = assets_dir / "payload"
    shutil.rmtree(assets_dir, ignore_errors=True)
    shutil.copytree(request.content_dir, payload / "game", dirs_exist_ok=True)
    if not mono_pack:
        return
    managed = payload / "managed"
    managed.mkdir(parents=True, exist_ok=True)
    for assembly in mono_pack.framework_assemblies():
        shutil.copy2(assembly, managed / assembly.name)
    for assembly in request.content_dir.glob("Funke-ScriptCore.dll"):
        shutil.copy2(assembly, managed / assembly.name)


def _aot_enabled(request: BuildRequest) -> bool:
    value = request.option("aot").strip().lower()
    if value in ("1", "true", "yes", "on"):
        return True
    if value in ("0", "false", "no", "off"):
        return False
    return request.is_release


def _precompile_scripts(request: BuildRequest, tc: android_toolchain.AndroidToolchain, assets_dir: Path,
                        work: Path) -> dict[str, Path]:
    """Mono AOT for the game's assemblies, Funke-ScriptCore and the framework parts they use directly.

    Returns the images to ship as native libraries ({"libaot-X.dll.so": path}) and lists the covered
    assemblies in managed/funke-aot.txt, which tells the Mono backend to load them.
    """
    import mono_aot  # noqa: E402
    import mono_runtime  # noqa: E402

    payload = assets_dir / "payload"
    managed = payload / "managed"
    game_assemblies = sorted(p for p in (payload / "game" / "bin").rglob("*.dll") if p.name != "Funke-ScriptCore.dll") \
        if (payload / "game" / "bin").is_dir() else []
    if not game_assemblies or not (managed / "Funke-ScriptCore.dll").is_file():
        emit_log("AOT skipped: the project has no C# scripts.")
        return {}

    # One flat copy of exactly what ships, so references bind to the bytes the device loads.
    inputs = work / "aot-input"
    shutil.rmtree(inputs, ignore_errors=True)
    inputs.mkdir(parents=True)
    for assembly in [*managed.glob("*.dll"), *game_assemblies]:
        shutil.copy2(assembly, inputs / assembly.name)

    clang = next((p for name in ("clang.exe", "clang") for p in tc.ndk.glob(f"toolchains/llvm/prebuilt/*/bin/{name}")), None)
    strip = next(tc.ndk.glob("toolchains/llvm/prebuilt/*/bin/llvm-strip*"), None)
    if not clang or not strip:
        raise BuilderError(f"clang / llvm-strip not found in the NDK ({tc.ndk}); needed for AOT.")
    target = f"--target={TARGET.triple}{android_toolchain.MIN_SDK}"
    # --no-relax: lld would turn the PLT entries' adrp+add into nop+adr, and Mono decodes and patches
    # exactly that instruction sequence at runtime. 16 KB pages: Android 15+ devices may use them.
    link_flags = ["-shared", "-Wl,-Bsymbolic", "-Wl,--no-relax", "-Wl,-z,max-page-size=16384"]

    def link(objects: list[Path], output: Path) -> None:
        linked = []
        for source in objects:
            if source.suffix == ".s":
                obj = source.with_suffix(".o")
                run([clang, target, "-c", "-o", obj, source], label=f"assemble {source.name}")
                linked.append(obj)
            else:
                linked.append(source)
        run([clang, target, *link_flags, f"-Wl,-soname,{output.name}", "-o", output, *linked, "-lm"],
            label=f"link {output.name}")
        run([strip, "--strip-unneeded", output], label=f"strip {output.name}")

    # LLVM stays opt-in: Mono's arm64 LLVM backend lays out stack-passed float structs (Vector3, Quaternion,
    # Color once the 8 FP argument registers are used up) one float per 8-byte slot, while its own JIT/AOT
    # code packs them as AAPCS64 requires. Every call between LLVM code and non-LLVM code (methods LLVM
    # falls back on, JIT-compiled code, other images) then reads garbage arguments.
    llvm = request.option("aotLlvm", "false").strip().lower() in ("1", "true", "yes", "on")
    if llvm:
        emit_log("AOT with LLVM (aotLlvm): calls that pass float structs on the stack can receive wrong "
                 "arguments on arm64; test the game before shipping.")
    images = mono_aot.precompile(
        inputs, [p.stem for p in game_assemblies] + ["Funke-ScriptCore"], mono_runtime.fetch_aot_compiler(RID),
        triple=TARGET.triple, llvm=llvm, link=link,
        image_name=lambda assembly: f"libaot-{assembly}.so", cache_dir=platform_cache("Android", "aot"),
        link_key=" ".join([target, *link_flags]))
    shutil.rmtree(inputs, ignore_errors=True)
    (managed / "funke-aot.txt").write_text("".join(f"{info.path.name}\n" for info, _ in images), encoding="utf-8")
    return {image.name: image for _, image in images}


def _write_payload_listing(assets_dir: Path) -> None:
    """assets/funke-payload.txt: payload hash, then every file; the player re-extracts when the hash changes."""
    payload = assets_dir / "payload"
    files = sorted(p for p in payload.rglob("*") if p.is_file())
    digest = hashlib.sha256()
    listing = []
    for file in files:
        relative = file.relative_to(payload).as_posix()
        listing.append(relative)
        digest.update(relative.encode())
        digest.update(file.read_bytes())
    (assets_dir / "funke-payload.txt").write_text(digest.hexdigest() + "\n" + "\n".join(listing) + "\n", encoding="utf-8")


def _debug_keystore(tc: android_toolchain.AndroidToolchain) -> tuple[Path, str, str, str]:
    keystore = platform_cache("Android") / "debug.keystore"
    if not keystore.is_file():
        run([str(tc.keytool), "-genkeypair", "-keystore", str(keystore), "-storepass", "android",
             "-alias", "androiddebugkey", "-keypass", "android", "-keyalg", "RSA", "-keysize", "2048",
             "-validity", "10000", "-dname", "CN=Funke Debug,O=Funke,C=US"], label="keytool")
    return keystore, "android", "androiddebugkey", "android"


def build(request: BuildRequest) -> Path:
    # First: an unsupported architecture must fail before Dawn, SDL or the engine compile.
    target = android_abi.resolve(request.option("abi"))
    request.output_dir.mkdir(parents=True, exist_ok=True)
    work = platform_cache("Android", "work", hashlib.sha256(str(request.project_root.resolve()).encode()).hexdigest()[:10])
    set_log_file(work / "build.log")
    bolt_args = prepare_bolt(request, work / "bolt", target.bolt)
    emit_log(f"Build log: {work / 'build.log'}")

    emit_progress(0.02, "Checking the Android toolchain")
    tc, issues = android_toolchain.resolve(request.options)
    if not tc:
        raise BuilderError("Android toolchain incomplete:\n" + "\n".join(f"- {i['message']} {i['fix']}" for i in issues))
    cmake_tc = _ndk_toolchain(tc)
    if not cmake_tc.make_program:
        raise BuilderError("Ninja not found (install the CMake package in the Android SDK Manager).")

    # C# scripting switched off in the project: no Mono runtime, framework assemblies or AOT images.
    managed = request.uses_scripting("csharp")
    mono_package = mono_pack = None
    if managed:
        mono_package = _find_mono_package(request.engine_root)
        sys.path.insert(0, str(mono_package / "Builder"))
        import mono_runtime  # noqa: E402

    emit_progress(0.05, "SDL3 for Android")
    sdl3 = build_sdl3(request.engine_root, cmake_tc, shared=True)
    emit_progress(0.15, "Dawn (WebGPU) for Android")
    dawn = build_dawn(request.engine_root, cmake_tc)
    if managed:
        emit_progress(0.30, "Mono runtime pack")
        mono_pack = mono_runtime.fetch_runtime_pack(RID)
    else:
        emit_log("C# scripting is off: the APK carries no Mono runtime.")

    emit_progress(0.35, "Compiling the engine for Android")
    native_packages = prepare_native_packages(request, work / "native-packages", symbol_table=True)
    # Bolt's Android AOT SDK targets API 29. SDL and Dawn built for API 26 also run on 29.
    min_sdk = max(29, android_toolchain.MIN_SDK) if (request.output_dir / ".funke-bolt").is_dir() else android_toolchain.MIN_SDK
    libmain = _build_native(request, tc, _ndk_toolchain(tc, min_sdk), sdl3, dawn, mono_pack, mono_package, native_packages.json_path, bolt_args, min_sdk)

    emit_progress(0.70, "Android libraries of the game's packages")
    contributions = android_libraries.collect(request, ABI)

    emit_progress(0.72, "Linking resources")
    app_id = _app_id(request)
    launch_background = _launch_background(request.content_dir)
    manifest_text = _render_manifest(request, app_id, min_sdk, launch_background)
    if contributions.manifests:
        try:
            manifest_text = android_manifest.merge(manifest_text, contributions.manifests,
                                                   {"applicationId": app_id, **contributions.placeholders})
        except android_manifest.ManifestError as error:
            raise BuilderError(f"Merging the Android manifest failed: {error}")
    manifest = work / "AndroidManifest.xml"
    manifest.write_text(manifest_text, encoding="utf-8")

    link = [str(tc.aapt2), "link", "-I", str(tc.platform_jar), "--manifest", str(manifest), "--auto-add-overlay"]
    has_icon = bool(request.icon_path and request.icon_path.is_file())
    if has_icon or launch_background:
        shutil.rmtree(work / "res", ignore_errors=True)
        # A virus scanner can keep the old folder alive for a moment; it only holds the icon and the launch theme.
        icon_colors = _write_launcher_icon(tc, request.icon_path, work / "res") if has_icon else None
        if launch_background:
            plate = _launch_icon_plate(*icon_colors, launch_background) if icon_colors else None
            _write_launch_theme(launch_background, work / "res", plate)
        flat = work / "res.zip"
        run([str(tc.aapt2), "compile", "--dir", str(work / "res"), "-o", str(flat)], label="aapt2 compile")
        link.append(str(flat))
    # Libraries are overlays in dependency order, so a library overrides the resources of what it builds on.
    for compiled in android_libraries.compile_resources(tc.aapt2, contributions.libraries):
        link += ["-R", str(compiled)]
    symbols = work / "R.txt"
    run(link + ["-o", str(work / "base.apk"), "--output-text-symbols", str(symbols)], label="aapt2 link")
    r_sources = android_libraries.write_r_classes(symbols, contributions.libraries, work / "r-gen") \
        if contributions.libraries else []

    emit_progress(0.75, "Java (dex)")
    dex_files = _build_dex(tc, request.engine_root, contributions.java_sources + r_sources, contributions.jars)

    emit_progress(0.78, "Staging game payload")
    assets = work / "assets"
    _stage_payload(request, mono_pack, assets)
    aot_images = {}
    if managed and _aot_enabled(request):
        emit_progress(0.80, "Precompiling C# (Mono AOT)")
        aot_images = _precompile_scripts(request, tc, assets, work)
    _write_payload_listing(assets)

    emit_progress(0.84, "Assembling the APK")
    unsigned = work / "unsigned.apk"
    shutil.copy2(work / "base.apk", unsigned)
    strip = next(tc.ndk.glob("toolchains/llvm/prebuilt/*/bin/llvm-strip*"), None)
    stripped = work / "libmain.so"
    shutil.copy2(libmain, stripped)
    if strip:
        # Development keeps the symbol table so native crashes still show function names.
        run([str(strip), "--strip-unneeded" if request.is_release else "--strip-debug", str(stripped)], label="llvm-strip")
    native_libs = {
        "libmain.so": stripped,
        "libSDL3.so": sdl3 / "lib" / "libSDL3.so",
    }
    for name in ("libmonosgen-2.0.so", "libSystem.Native.so", "libSystem.IO.Compression.Native.so",
                 "libSystem.Globalization.Native.so", "libmono-component-marshal-ilgen.so") if mono_pack else ():
        path = mono_pack.native_dir / name
        if path.is_file():
            native_libs[name] = path
    native_libs.update(aot_images)
    for library in contributions.libraries:
        for path in library.native_libs:
            native_libs.setdefault(path.name, path)
    android_abi.verify_libraries(native_libs, target)
    # "assets/..." -> file. Added here rather than with aapt2 -A, which silently drops dot-files such as .funke/
    # that the payload listing requires.
    asset_files: dict[str, Path] = {}
    for library in contributions.libraries:
        if library.assets:
            for file in sorted(p for p in library.assets.rglob("*") if p.is_file()):
                asset_files.setdefault("assets/" + file.relative_to(library.assets).as_posix(), file)
    for file in sorted(p for p in assets.rglob("*") if p.is_file()):
        asset_files["assets/" + file.relative_to(assets).as_posix()] = file
    java_resources = android_libraries.java_resources(contributions.jars)
    with zipfile.ZipFile(unsigned, "a", compression=zipfile.ZIP_DEFLATED) as apk:
        for index, dex in enumerate(dex_files):
            apk.write(dex, "classes.dex" if index == 0 else f"classes{index + 1}.dex")
        for name, path in native_libs.items():
            apk.write(path, f"lib/{ABI}/{name}")
        for archive_name, path in asset_files.items():
            apk.write(path, archive_name)
        for name, data in java_resources.items():
            apk.writestr(name, data)

    emit_progress(0.90, "Aligning and signing")
    aligned = work / "aligned.apk"
    run([str(tc.zipalign), "-p", "-f", "4", str(unsigned), str(aligned)], label="zipalign")
    keystore_option = request.option("keystore")
    if keystore_option:
        keystore, store_pass = Path(keystore_option), request.option("keystorePassword")
        alias, key_pass = request.option("keyAlias"), request.option("keyPassword", store_pass)
        if not keystore.is_file():
            raise BuilderError(f"Keystore not found: {keystore}")
    else:
        if request.is_release:
            emit_log("Release build signed with the debug key; set a keystore in the build options before publishing.", "warn")
        keystore, store_pass, alias, key_pass = _debug_keystore(tc)
    stem = re.sub(r'[^A-Za-z0-9._-]', '_', request.app_name)
    output = request.output_dir / f"{stem}.apk"
    # Passwords go through the environment: command lines end up in the build log and process lists.
    run([str(tc.apksigner), "sign", "--ks", str(keystore), "--ks-pass", "env:FUNKE_APK_STORE_PASS",
         "--ks-key-alias", alias, "--key-pass", "env:FUNKE_APK_KEY_PASS", "--out", str(output), str(aligned)],
        env={"JAVA_HOME": str(tc.jdk), "PATH": str(tc.jdk / "bin") + os.pathsep + os.environ.get("PATH", ""),
             "FUNKE_APK_STORE_PASS": store_pass, "FUNKE_APK_KEY_PASS": key_pass},
        label="apksigner")
    emit_log(f"APK: {output} ({output.stat().st_size // (1024 * 1024)} MiB, {app_id})")
    if not _app_bundle_enabled(request):
        return output

    emit_progress(0.95, "Android App Bundle (.aab) for Google Play")
    run(link + ["-o", str(work / "base-proto.apk"), "--proto-format"], label="aapt2 link (bundle)")
    bundle = android_bundle.build_bundle(
        java=tc.jdk / "bin" / ("java.exe" if os.name == "nt" else "java"),
        bundletool=android_bundle.find_bundletool(tc.sdk, request.option("bundletoolPath")),
        proto_apk=work / "base-proto.apk", dex_files=dex_files, native_libs=native_libs, abi=ABI,
        assets=asset_files, root_files=java_resources, work=work, output=request.output_dir / f"{stem}.aab")
    android_bundle.sign_bundle(tc.jdk, bundle, keystore, store_pass, alias, key_pass)
    if not keystore_option:
        emit_log("The .aab is signed with the generated debug key: Google Play would make it your upload key. "
                 "Create your own keystore (see Platform Packages > Android) before the first upload.", "warn")
    emit_log(f"App Bundle for Google Play: {bundle} ({bundle.stat().st_size // (1024 * 1024)} MiB)")
    return bundle


def _app_bundle_enabled(request: BuildRequest) -> bool:
    value = request.option("appBundle").strip().lower()
    if value in ("1", "true", "yes", "on"):
        return True
    if value in ("0", "false", "no", "off"):
        return False
    return request.is_release


if __name__ == "__main__":
    sys.exit(run_builder(describe, check, build))
