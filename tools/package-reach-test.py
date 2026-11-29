#!/usr/bin/env python3
"""Make a local, independent PS5X360-Reach test package; never include game data."""
import argparse
import hashlib
import json
from pathlib import Path
import zipfile

ROOT = Path(__file__).resolve().parents[1]
TITLE = "PPSA50012"
VERSION = "1.0.2-reach.01b"
BASE_ARCHIVE_HASH = "230359c2638f99add3972147e1690e62d8984a37c00181501680bdda7c1096c8"
RUNTIME_HASH = "e6ff45d16adf687855cc3b33b0c8a4132b6504360b221e0a34c7e99fb3ba0036"
ASSETS = (
    "sce_module/libc.prx", "sce_sys/param.json", "sce_sys/icon0.png",
    "sce_sys/pic0.png", "sce_sys/pic1.png", "assets/sounds/move.raw",
    "assets/sounds/select.raw", "assets/sounds/back.raw",
    "assets/fonts/NotoSans-Regular.ttf", "assets/fonts/NotoSans-SemiBold.ttf",
    "assets/fonts/OFL.txt", "assets/roms/README.txt",
)

def sha(data):
    return hashlib.sha256(data).hexdigest()

def encoded(record):
    return (json.dumps(record, indent=2) + "\n").encode("utf-8")

def check_identity(elf):
    for marker in (b"/data/homebrew/PPSA50012/saves", b"/data/homebrew/PPSA50012/logs",
                   b"/download0/xbox360ps5-reach/profile.txt",
                   b"BOOT log stream on TCP 9101", VERSION.encode()):
        if marker not in elf:
            raise ValueError("Missing isolated native image marker: " + repr(marker))
    if b"/data/homebrew/PPSA50011" in elf or b"/download0/xbox360ps5/" in elf:
        raise ValueError("Original installation or storage path remains in native image")

def isolated_param(original):
    param = json.loads(original)
    if param["titleId"] != "PPSA50011":
        raise ValueError("Unexpected base title")
    param["titleId"] = TITLE
    param["conceptId"] = "50012"
    param["contentId"] = "UP9000-PPSA50012_00-XBOX360PS5REACH1"
    param["localizedParameters"]["en-US"]["titleName"] = "PS5X360-Reach"
    return encoded(param)

def package(base, image, output):
    if output.exists():
        raise FileExistsError(output)
    if sha(base.read_bytes()) != BASE_ARCHIVE_HASH:
        raise ValueError("Unrecognized upstream archive")
    elf = (image / "eboot.elf").read_bytes()
    fself = (image / "eboot.bin").read_bytes()
    check_identity(elf)
    if fself[:4] != bytes.fromhex("4f153d1d") or VERSION.encode() not in fself:
        raise ValueError("Unrecognized candidate SELF/version")
    files = {"eboot.bin": fself}
    with zipfile.ZipFile(base) as z:
        prefix = "PPSA50011/"
        records = json.loads(z.read(prefix + "MANIFEST.json"))
        for name in ASSETS:
            data = z.read(prefix + name)
            record = records.get(name)
            if record and (record["bytes"] != len(data) or record["sha256"] != sha(data)):
                raise ValueError("Asset digest mismatch: " + name)
            files[name] = data
        if sha(files["sce_module/libc.prx"]) != RUNTIME_HASH:
            raise ValueError("Companion runtime mismatch")
        for name in z.namelist():
            if name.startswith(prefix + "licenses/") and not name.endswith("/"):
                relative = name[len(prefix):]
                if ".." in Path(relative).parts or "\\" in relative:
                    raise ValueError("Unsafe archive path")
                files[relative] = z.read(name)
    files["sce_sys/param.json"] = isolated_param(files["sce_sys/param.json"])
    for name in ("LICENSE", "docs/CREDITS.md"):
        files[Path(name).name] = (ROOT / name).read_bytes()
    files["REACH_TEST.txt"] = (
        "Independent experimental title PPSA50012. Native link validated; hardware/gameplay unqualified.\n"
        "Install only under /data/homebrew/PPSA50012; keep PPSA50011 unchanged.\n"
        "Use existing read-only game files under /data/xbox360. No games or patches included.\n"
        "Diagnostic stream TCP 9101. Saves/logs/caches are separate from upstream.\n"
    ).encode()
    files["RELEASE.json"] = encoded({"title_id": TITLE, "version": VERSION,
        "native_eboot_sha256": sha(fself), "native_elf_sha256": sha(elf),
        "upstream_asset_archive_sha256": BASE_ARCHIVE_HASH,
        "hardware_tested": False, "independent_title_identity": True})
    records = {n: {"bytes": len(b), "sha256": sha(b)} for n, b in files.items()}
    files["MANIFEST.json"] = encoded(records)
    output.parent.mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(output, "x", zipfile.ZIP_DEFLATED) as z:
        for name, data in sorted(files.items()):
            z.writestr(TITLE + "/" + name, data)
    with zipfile.ZipFile(output) as z:
        assert z.testzip() is None
        assert set(z.namelist()) == {TITLE + "/" + name for name in files}
        for name, record in records.items():
            data = z.read(TITLE + "/" + name)
            assert len(data) == record["bytes"] and sha(data) == record["sha256"]
    print(json.dumps({"archive": str(output), "sha256": sha(output.read_bytes()),
                      "bytes": output.stat().st_size, "verified_entries": len(records)}, indent=2))

if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--base", required=True, type=Path)
    p.add_argument("--image", type=Path, default=ROOT / "build/canary-game-reach")
    p.add_argument("--output", required=True, type=Path)
    args = p.parse_args()
    package(args.base, args.image, args.output)
