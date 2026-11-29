"""Integrity and idempotence tests; all fixtures are synthetic, never shipped binaries."""
import importlib.util
import json
from pathlib import Path
import subprocess
import tempfile
import unittest
from unittest.mock import patch
import zipfile

spec = importlib.util.spec_from_file_location(
    "native_stage", Path(__file__).with_name("prepare-reach-native-stage.py"))
stage = importlib.util.module_from_spec(spec)
spec.loader.exec_module(stage)


class NativeStageTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.root = Path(self.tmp.name)
        self.repo = self.root / "fixture"
        self.repo.mkdir()
        (self.repo / "tools").mkdir()
        self.verifier = b"fixture verifier\n"
        self.runtime = b"fixture runtime\n"
        (self.repo / "tools/verify-image.py").write_bytes(self.verifier)
        def git(*args):
            return subprocess.check_output(["git", "-C", str(self.repo), *args]).strip()
        git("init")
        git("config", "user.name", "Fixture")
        git("config", "user.email", "fixture@example.invalid")
        git("config", "core.autocrlf", "false")
        git("add", ".")
        git("commit", "-m", "fixture")
        self.commit = git("rev-parse", "HEAD").decode()
        self.archive = self.root / "release.zip"
        self.out = self.root / "stage"

    def make_release(self, runtime=None, manifest_hash=None):
        data = self.runtime if runtime is None else runtime
        with zipfile.ZipFile(self.archive, "w") as z:
            z.writestr(stage.RUNTIME_MEMBER, data)
            z.writestr("PPSA50011/MANIFEST.json", json.dumps({
                "sce_module/libc.prx": {"bytes": len(data),
                    "sha256": manifest_hash or stage.digest(self.runtime)}
            }))
        return stage.digest(self.archive.read_bytes())

    def prepare(self, release_hash, verifier_hash=None):
        with patch.multiple(stage, VERIFIER_COMMIT=self.commit,
                            VERIFIER_HASH=verifier_hash or stage.digest(self.verifier),
                            RELEASE_HASH=release_hash, RUNTIME_HASH=stage.digest(self.runtime)):
            stage.prepare(self.repo, self.archive, self.out)

    def test_verified_repeat_staging(self):
        h = self.make_release()
        self.prepare(h)
        self.prepare(h)
        self.assertEqual((self.out / "tools/verify-image.py").read_bytes(), self.verifier)
        self.assertEqual((self.out / "dist/PPSA50010/sce_module/libc.prx").read_bytes(), self.runtime)
        self.assertFalse(json.loads((self.out / "reach-runtime-provenance.json").read_text())["historical_castation_recovered"])

    def test_reject_verifier_digest(self):
        with self.assertRaisesRegex(ValueError, "verifier"):
            self.prepare(self.make_release(), verifier_hash="0" * 64)
        self.assertFalse(self.out.exists())

    def test_reject_archive_digest(self):
        self.make_release()
        with self.assertRaisesRegex(ValueError, "archive"):
            self.prepare("0" * 64)
        self.assertFalse(self.out.exists())

    def test_reject_runtime_digest(self):
        with self.assertRaisesRegex(ValueError, "libc.prx"):
            self.prepare(self.make_release(runtime=b"tampered"))
        self.assertFalse(self.out.exists())

    def test_refuse_overwrite(self):
        h = self.make_release()
        self.prepare(h)
        existing = self.out / "tools/verify-image.py"
        existing.write_bytes(b"other")
        with self.assertRaisesRegex(ValueError, "Refusing"):
            self.prepare(h)
        self.assertEqual(existing.read_bytes(), b"other")


if __name__ == "__main__":
    unittest.main()
