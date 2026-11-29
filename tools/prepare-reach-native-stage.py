#!/usr/bin/env python3
"""Stage only the native verifier and exact published runtime, without claiming
the missing historical Castation checkout has been recovered.

The verifier is exported from its public, pinned source; the runtime module is
a locally reused release artifact. Neither is added to the tracked tree.
"""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import zipfile

ROOT = Path(__file__).resolve().parents[1]
VERIFIER_COMMIT = "4d80777336de2f67ee6ac3c7496169870ee69419"
VERIFIER_HASH = "96f839e544315bb2309d1b843a7ef00d072f89a80c2842f3b8b18cfb45036106"
RELEASE_HASH = "230359c2638f99add3972147e1690e62d8984a37c00181501680bdda7c1096c8"
RUNTIME_HASH = "e6ff45d16adf687855cc3b33b0c8a4132b6504360b221e0a34c7e99fb3ba0036"
RUNTIME_MEMBER = "PPSA50011/sce_module/libc.prx"


def digest(data):
    return hashlib.sha256(data).hexdigest()


def require_hash(data, expected, name):
    if digest(data) != expected:
        raise ValueError(f"{name}: SHA-256 mismatch")


def write_exact(path, data):
    if path.exists():
        if path.read_bytes() != data:
            raise ValueError(f"Refusing to replace different existing artifact: {path}")
        return
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(data)


def prepare(castation, release, stage):
    verifier = subprocess.check_output([
        "git", "-C", str(castation), "show",
        VERIFIER_COMMIT + ":tools/verify-image.py"
    ])
    require_hash(verifier, VERIFIER_HASH, "native image verifier")
    release_digest = hashlib.sha256()
    with release.open("rb") as archive:
        for block in iter(lambda: archive.read(1024 * 1024), b""):
            release_digest.update(block)
    if release_digest.hexdigest() != RELEASE_HASH:
        raise ValueError("Upstream release archive: SHA-256 mismatch")
    with zipfile.ZipFile(release) as archive:
        if archive.namelist().count(RUNTIME_MEMBER) != 1:
            raise ValueError("Expected one runtime member")
        runtime = archive.read(RUNTIME_MEMBER)
        manifest = json.loads(archive.read("PPSA50011/MANIFEST.json"))
        record = manifest["sce_module/libc.prx"]
        if record["bytes"] != len(runtime) or record["sha256"] != RUNTIME_HASH:
            raise ValueError("Runtime manifest mismatch")
    require_hash(runtime, RUNTIME_HASH, "libc.prx")
    write_exact(stage / "tools/verify-image.py", verifier)
    write_exact(stage / "dist/PPSA50010/sce_module/libc.prx", runtime)
    receipt = {
        "verifier_source_commit": VERIFIER_COMMIT,
        "verifier_sha256": VERIFIER_HASH,
        "runtime_release_archive_sha256": RELEASE_HASH,
        "runtime_sha256": RUNTIME_HASH,
        "historical_castation_recovered": False,
        "runtime_source_rebuilt": False
    }
    write_exact(stage / "reach-runtime-provenance.json",
                (json.dumps(receipt, indent=2) + "\n").encode())
    print(json.dumps(receipt, indent=2))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--castation", required=True, type=Path)
    parser.add_argument("--release", required=True, type=Path)
    parser.add_argument("--stage", type=Path, default=ROOT / "build/native-runtime-stage")
    args = parser.parse_args()
    prepare(args.castation, args.release, args.stage)
