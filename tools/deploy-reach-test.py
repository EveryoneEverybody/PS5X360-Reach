#!/usr/bin/env python3
"""Install a new independent title; never update or remove the original title."""
import argparse
import ftplib
import hashlib
import io
import json
from pathlib import Path, PurePosixPath
import runpy
import time
from urllib.request import Request, urlopen
import uuid
import zipfile

ROOT = Path(__file__).resolve().parents[1]
TITLE = "PPSA50012"
DEST = "/data/homebrew/" + TITLE
ORIGINAL = "/data/homebrew/PPSA50011"
verify_eboot = runpy.run_path(str(ROOT / "tools/deploy-native-probe.py"))["verify_eboot"]

def sha(data):
    return hashlib.sha256(data).hexdigest()

def exists(ftp, path):
    cwd = ftp.pwd()
    try:
        ftp.cwd(path)
        return True
    except ftplib.error_perm as e:
        # Fail closed on permission errors; only a genuine absent path is OK.
        if str(e).startswith("550") and "No such file" in str(e):
            return False
        raise
    finally:
        ftp.cwd(cwd)

def read_file(ftp, path):
    data = bytearray()
    ftp.retrbinary("RETR " + path, data.extend, blocksize=1024 * 1024)
    return bytes(data)

def digest_file(ftp, path):
    h = hashlib.sha256()
    ftp.retrbinary("RETR " + path, h.update, blocksize=1024 * 1024)
    return h.hexdigest()

def upload(host, package, image, receipt):
    if receipt.exists():
        raise FileExistsError(receipt)
    with zipfile.ZipFile(package) as z:
        if z.testzip():
            raise ValueError("Package CRC error")
        prefix = TITLE + "/"
        names = z.namelist()
        if len(set(names)) != len(names):
            raise ValueError("Duplicate package path")
        manifest = json.loads(z.read(prefix + "MANIFEST.json"))
        if set(names) != {prefix+n for n in manifest} | {prefix+"MANIFEST.json"}:
            raise ValueError("Manifest membership mismatch")
        files = {}
        for name in manifest:
            p = PurePosixPath(name)
            if p.is_absolute() or ".." in p.parts or "\\" in name or "\n" in name:
                raise ValueError("Unsafe member: " + name)
            if name.startswith("assets/roms/") and name != "assets/roms/README.txt":
                raise ValueError("Game data is prohibited in deployment")
            data = z.read(prefix + name)
            if manifest[name] != {"bytes": len(data), "sha256": sha(data)}:
                raise ValueError("Local checksum mismatch: " + name)
            files[name] = data
        files["MANIFEST.json"] = z.read(prefix + "MANIFEST.json")
    param = json.loads(files["sce_sys/param.json"])
    release = json.loads(files["RELEASE.json"])
    if (param["titleId"] != TITLE or param["conceptId"] != "50012" or
        param["contentId"] != "UP9000-PPSA50012_00-XBOX360PS5REACH1" or
        release["title_id"] != TITLE):
        raise ValueError("Title identity mismatch")
    elf = (image / "eboot.elf").read_bytes()
    if sha(elf) != release["native_elf_sha256"] or sha(files["eboot.bin"]) != release["native_eboot_sha256"]:
        raise ValueError("Native image provenance mismatch")
    libc = (image / "libc.elf").read_bytes()
    staging = "/data/PS5X360-Reach-stage-" + uuid.uuid4().hex[:12]
    record = {"title": TITLE, "destination": DEST, "staging": staging,
              "package_sha256": sha(package.read_bytes()), "verified": {},
              "published": False, "hardware_tested": False}
    ftp = ftplib.FTP()
    ftp.connect(host, 2121, timeout=30)
    ftp.login()
    try:
        for path in (DEST, "/user/app/" + TITLE, "/user/appmeta/" + TITLE):
            if exists(ftp, path):
                raise RuntimeError("Title already present: " + path)
        if not exists(ftp, ORIGINAL):
            raise RuntimeError("Original installation not found; refusing deployment")
        record["original_before"] = {n: digest_file(ftp, ORIGINAL+"/"+n) for n in ("eboot.bin","sce_sys/param.json")}
        ftp.mkd(staging)
        dirs = {staging}
        for name, data in sorted(files.items()):
            target = staging
            for part in PurePosixPath(name).parts[:-1]:
                target += "/" + part
                if target not in dirs:
                    ftp.mkd(target)
                    dirs.add(target)
            target = staging + "/" + name
            ftp.storbinary("STOR " + target, io.BytesIO(data), blocksize=1024*1024)
            if name in ("eboot.bin", "sce_module/libc.prx"):
                actual = read_file(ftp, target)
                detail = verify_eboot(actual, data, elf if name == "eboot.bin" else libc)
            else:
                actual = digest_file(ftp, target)
                if actual != sha(data):
                    raise RuntimeError("Remote bytes differ: " + name)
                detail = "SHA256 " + actual
            record["verified"][name] = detail
            print(name, detail, flush=True)
        if exists(ftp, DEST):
            raise RuntimeError("Destination appeared; staging retained")
        ftp.rename(staging, DEST)
        record["published"] = True
        record["original_after"] = {n: digest_file(ftp, ORIGINAL+"/"+n) for n in ("eboot.bin","sce_sys/param.json")}
        if record["original_before"] != record["original_after"]:
            raise RuntimeError("Original title changed during deployment")
    finally:
        ftp.close()
        receipt.parent.mkdir(parents=True, exist_ok=True)
        receipt.write_text(json.dumps(record, indent=2) + "\n")
    # Use the same documented scan endpoint as upstream, without resetting or
    # removing any other title. A queued scan is not a runtime result.
    try:
        req = Request(f"http://{host}:10101/api/v1/scan", data=b"{}",
                      headers={"Content-Type": "application/json"})
        with urlopen(req, timeout=15) as response:
            record["scan"] = json.load(response)
    except Exception as e:
        record["scan_error"] = str(e)
    receipt.write_text(json.dumps(record, indent=2) + "\n")
    print(json.dumps({k:v for k,v in record.items() if k!="verified"},indent=2))

if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--host", required=True)
    p.add_argument("--package", required=True, type=Path)
    p.add_argument("--image", type=Path, default=ROOT / "build/canary-game-reach")
    p.add_argument("--receipt", required=True, type=Path)
    args = p.parse_args()
    upload(args.host,args.package,args.image,args.receipt)
