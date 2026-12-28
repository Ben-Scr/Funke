"""Separate scene-specific payloads from startup content, keeping original bundle offsets and codecs."""
from __future__ import annotations

import gzip
import hashlib
from fnmatch import fnmatchcase
import json
from pathlib import Path
import re
import shutil
import struct

from funke_platform_sdk import BuilderError

# AssetKind values supported by AssetLoader. Small shared metadata stays in the initial download.
_LOADABLE = {"1", "2", "6", "11"}
_PACK_BYTES = 8 * 1024 * 1024
_MAX_PACKS = 512


def _asset_id(value) -> str | None:
    # Match Json::ReadId. Floating-point IDs must be integral and exactly representable.
    if isinstance(value, str) and value.isascii() and value.isdecimal():
        value = value.lstrip("0") or "0"
        if len(value) > 20:
            return None
        value = int(value)
    if isinstance(value, float) and value.is_integer() and 0 <= value < 2**53:
        value = int(value)
    if type(value) is int and 0 < value < 2**64:
        return str(value)
    return None


def _references(root: Path, name: str, *, material: bool = False, prefab_ids: dict[str, str] | None = None) -> set[str]:
    source = (root / name).resolve()
    if not source.is_relative_to(root):
        raise ValueError("Asset outside project")
    text = source.read_text(encoding="utf-8-sig")
    data = json.loads(text)
    if not isinstance(data, dict):
        raise ValueError("Invalid asset source")
    if material:
        # MaterialFromJson accepts numeric or string GUIDs in standard slots. Custom
        # properties use strings for textures and numbers for scalar values.
        refs = {uid for key, value in data.items() if key.endswith("Texture") and (uid := _asset_id(value))}
        properties = data.get("properties")
        if isinstance(properties, dict):
            refs.update(uid for value in properties.values() if isinstance(value, str) and (uid := _asset_id(value)))
        return refs
    refs = set(re.findall(r'(?<![.\w])[0-9]+(?![.\w])', text))
    if prefab_ids is not None:
        pending = [data]
        while pending:
            node = pending.pop()
            if isinstance(node, dict):
                base = node.get("PrefabRef")
                if isinstance(base, str) and base:
                    if base.isascii() and base.isdecimal():
                        if not (uid := _asset_id(base)):
                            raise ValueError("Invalid prefab ID")
                        refs.add(uid)
                    else:
                        path = (root / base.replace("\\", "/")).resolve().relative_to(root).as_posix()
                        if path not in prefab_ids:
                            raise ValueError("Unresolved prefab path")
                        refs.add(prefab_ids[path])
                pending.extend(node.values())
            elif isinstance(node, list):
                pending.extend(node)
            elif uid := _asset_id(node):
                refs.add(uid)
    return refs


def _scene_assets(project: Path, content: Path, deferred: tuple[str, ...]) -> dict[str, tuple[str, tuple[str, ...], bool]]:
    registry = content / ".funke/asset-registry.cache"
    settings = content / "project.json"
    if not registry.is_file() or not settings.is_file():
        return {}
    info = json.loads(settings.read_text(encoding="utf-8-sig"))
    startup = info.get("startupScene")
    scenes = set(info.get("buildScenes", []))
    if not startup or startup not in scenes or len(scenes) < 2:
        return {}
    lines = registry.read_text(encoding="utf-8").splitlines()
    if not lines or lines[0] not in ("FNKAR1", "FNKAR2"):
        return {}
    assets = {}
    textures = set()
    materials = {}
    prefabs = {}
    scene_files = {}
    root = (project / "Assets").resolve()
    for line in lines[1:]:
        uid, kind, _, _, name = line.split("\t", 4)
        if (not uid.isdecimal() or "\\" in name or ":" in name or "\0" in name
                or any(part in ("", ".", "..") for part in name.split("/"))):
            return {}
        if kind in _LOADABLE:
            assets[name] = uid
            if kind == "1":
                textures.add(uid)
        elif kind == "10":
            materials[uid] = name
        elif kind == "4":
            prefabs[uid] = name
        elif kind == "3" and (scene := Path(name).stem) in scenes:
            if scene in scene_files:
                return {}
            scene_files[scene] = name
    if scene_files.keys() != scenes:
        return {}

    # Source files still have textual GUIDs after their staged copies became binary.
    prefab_ids = {name: uid for uid, name in prefabs.items()}
    uses = {}
    keep = set()
    loadable = set(assets.values())
    dependencies = {}
    material_textures = set()
    for scene, name in scene_files.items():
        refs = _references(root, name, prefab_ids=prefab_ids)
        pending = refs.intersection(prefabs)
        while pending:
            uid = pending.pop()
            if uid not in dependencies:
                dependencies[uid] = _references(root, prefabs[uid], prefab_ids=prefab_ids)
            children = dependencies[uid] - refs
            pending.update(children.intersection(prefabs))
            refs.update(children)
        for uid in refs.intersection(materials):
            if uid not in dependencies:
                dependencies[uid] = _references(root, materials[uid], material=True).intersection(textures)
            material_textures.update(dependencies[uid])
            refs.update(dependencies[uid])
        if scene == startup:
            keep = refs
        else:
            for ref in refs.intersection(loadable):
                uses.setdefault(ref, []).append(scene)
    # Script-only resources have no recorded owners. They stay eager unless the profile names them.
    return {name: (uid, tuple(sorted(uses.get(uid, ()))), uid in material_textures) for name, uid in assets.items()
            if uid not in keep and (uid in uses or any(fnmatchcase(name, pattern) for pattern in deferred))}


def _bundle_entries(path: Path):
    with path.open("rb") as stream:
        magic, count, index = struct.unpack("<8sIQ", stream.read(20))
        if magic != b"FNKBNDL1" or count > 1000000 or not 20 <= index <= path.stat().st_size:
            raise ValueError("Invalid bundle header")
        stream.seek(index)
        cursor = 20
        for _ in range(count):
            length, = struct.unpack("<I", stream.read(4))
            if not 0 < length <= 4096:
                raise ValueError("Invalid bundle name")
            name = stream.read(length).decode("utf-8")
            offset, _, size, _, _ = struct.unpack("<QQQQI", stream.read(36))
            if offset != cursor or offset + size > index:
                raise ValueError("Invalid bundle offset")
            yield name, offset, size
            cursor += size
        if cursor != index or stream.read(1):
            raise ValueError("Invalid bundle index")


def _copy_bytes(source, target, size):
    while size:
        data = source.read(min(size, 1024 * 1024))
        if not data:
            raise BuilderError("Unexpected end of Web asset data")
        target.write(data)
        size -= len(data)


def stage_assets(project: Path, content: Path, work: Path, deferred: tuple[str, ...] = ()) -> list:
    """Return a pack index and a private copy of the compact content only when splitting is useful."""
    bundle = content / "Assets.fbundle"
    try:
        candidates = _scene_assets(project, content, deferred)
        if not candidates:
            return []
        if bundle.is_file():
            entries = list(_bundle_entries(bundle))
        else:
            entries = [(name, 0, (content / "Assets" / name).stat().st_size)
                       for name in sorted(candidates) if (content / "Assets" / name).is_file()]
    except (OSError, ValueError, struct.error):
        # A missing source tree, old registry or unknown bundle format must still export eagerly.
        return []

    groups = {}
    material_textures = set()
    for name, offset, size in entries:
        # Leave room for read-ahead when the engine reads the bundle header with std::ifstream.
        if offset and offset < 8192:
            continue
        if name in candidates and 0 < size <= 128 * 1024 * 1024:
            uid, scenes, indirect = candidates[name]
            if indirect:
                material_textures.add(uid)
            key = (scenes, "" if scenes else str(Path(name).parent))
            groups.setdefault(key, []).append((uid, offset if bundle.is_file() else name, size))
    if not groups:
        return []

    packs = []
    for (scenes, _), group in groups.items():
        size = 0
        for entry in group:
            if not size or size + entry[2] > _PACK_BYTES:
                pack_entries = []
                packs.append((scenes, pack_entries))
                size = 0
            pack_entries.append(entry)
            size += entry[2]
    if len(packs) > _MAX_PACKS:
        return []

    compact = work / "content"
    output = work / "web-assets"
    output.mkdir(parents=True)
    shutil.copytree(content, compact, ignore=lambda directory, names:
                    [bundle.name] if Path(directory) == content and bundle.is_file() else [])
    if bundle.is_file():
        spans = sorted((offset, size) for _, group in packs for _, offset, size in group)
        with bundle.open("rb") as src, (compact / bundle.name).open("wb") as dest:
            for offset, size in spans:
                _copy_bytes(src, dest, offset - src.tell())
                src.seek(size, 1)
            shutil.copyfileobj(src, dest)

    plan = []
    for number, (scenes, group) in enumerate(packs):
        chunk = output / f"{number}.bin"
        with chunk.open("wb") as dest:
            if bundle.is_file():
                with bundle.open("rb") as src:
                    for _, offset, size in group:
                        src.seek(offset)
                        _copy_bytes(src, dest, size)
            else:
                for _, name, _ in group:
                    path = compact / "Assets" / name
                    with path.open("rb") as src:
                        shutil.copyfileobj(src, dest)
                    path.unlink()
        digest = hashlib.sha256()
        with chunk.open("rb") as src:
            while block := src.read(1024 * 1024):
                digest.update(block)
        name = f"{number}-{digest.hexdigest()[:20]}.bin"
        chunk.rename(output / name)
        # All owners keep the bytes live. Only indirect material dependencies
        # require a scene-wide preload before the renderer's first sync read.
        if any(uid in material_textures for uid, _, _ in group):
            plan.append([name, group, scenes])
        else:
            plan.append([name, group, [], scenes])
    return plan


def publish_assets(site: Path, work: Path, plan: list, template: Path, cache_bytes: int = 64 * 1024 * 1024) -> None:
    shutil.copytree(work / "web-assets", site / "web-assets")
    script = template.read_text(encoding="utf-8")
    index = json.dumps(plan, separators=(",", ":"))
    # Keep the plan and the loader in one external script, including on hosts that forbid inline JS.
    entry = site / ("main.js" if (site / "main.js").is_file() else "index.js")
    bootstrap = f"{script}\nglobalThis.funkeInstallAssets = Module => installWebAssets(Module, {index}, {cache_bytes});\n"
    entry.write_text(bootstrap + entry.read_text(encoding="utf-8"), encoding="utf-8")


def compress_downloads(site: Path) -> None:
    """Ship one gzip stream per large managed resource on hosts without HTTP compression."""
    entry = site / "main.js"
    script = entry.read_text(encoding="utf-8")
    marker = "/* compressed downloads */[]"
    if marker not in script:
        raise BuilderError("Web template lacks compressed download support")
    files = list((site / "_framework").glob("*.wasm"))
    files.extend((site / "game").rglob("*.dll"))
    files.append(site / "game/.funke/asset-registry.cache")
    compressed = []
    for path in sorted(files):
        if not path.is_file() or path.stat().st_size < 16384:
            continue
        data = path.read_bytes()
        packed = gzip.compress(data, compresslevel=9, mtime=0)
        if len(packed) >= len(data):
            continue
        # Some hosts detect gzip even with a .bin suffix. Record the original size
        # so the loader can validate either representation before starting .NET.
        target = path.with_name(path.name + ".gzip.bin")
        with target.open("xb") as output:
            output.write(packed)
        path.unlink()
        compressed.append([path.relative_to(site).as_posix(), len(data)])
    entry.write_text(script.replace(marker, json.dumps(compressed)), encoding="utf-8")
