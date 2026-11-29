"""Exercise the real fresh-clone preparation path with a moved upstream HEAD."""
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

import prepare_canary as prepare


def git(repo, *args):
    return subprocess.check_output(
        ["git", "-C", str(repo), *args], text=True,
        stderr=subprocess.STDOUT).strip()


class PrepareCanaryTests(unittest.TestCase):
    def test_fresh_clone_at_older_revision_and_idempotent_prepare(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            origin = root / "origin"
            origin.mkdir()
            git(origin, "init")
            git(origin, "config", "user.name", "Fixture")
            git(origin, "config", "user.email", "fixture@example.invalid")
            git(origin, "config", "core.autocrlf", "false")
            # A valid gitmodules entry is sufficient; no external downloads
            # are needed because this fixture excludes it from preparation.
            (origin / ".gitmodules").write_text(
                '[submodule "unused"]\n\tpath = third_party/unused\n\turl = ./unused\n',
                encoding="utf-8")
            (origin / "core.txt").write_bytes(b"original\n")
            git(origin, "add", ".")
            git(origin, "commit", "-m", "pinned revision")
            revision = git(origin, "rev-parse", "HEAD")
            (origin / "new-at-head.txt").write_bytes(b"not at pin\n")
            git(origin, "add", ".")
            git(origin, "commit", "-m", "advance default branch")

            checkout = root / "checkout"
            checkout.mkdir()
            source = checkout / ".deps" / "xenia-canary"
            patchfile = checkout / "port.patch"
            patchfile.write_bytes(
                b"diff --git a/core.txt b/core.txt\n"
                b"--- a/core.txt\n+++ b/core.txt\n"
                b"@@ -1 +1 @@\n-original\n+ported\n"
                b"diff --git a/added.txt b/added.txt\n"
                b"new file mode 100644\n--- /dev/null\n+++ b/added.txt\n"
                b"@@ -0,0 +1 @@\n+new implementation\n")
            (checkout / "deps.json").write_text(json.dumps({
                "xenia_canary": {
                    "url": origin.as_uri(), "revision": revision,
                    "submodules_excluded": ["third_party/unused"]
                }
            }), encoding="utf-8")

            with patch.multiple(prepare, ROOT=checkout, SOURCE=source, PATCH=patchfile), \
                 patch.object(sys, "argv", ["prepare_canary.py"]):
                for _ in range(2):
                    prepare.main()
                    self.assertEqual(git(source, "rev-parse", "HEAD"), revision)
                    self.assertEqual((source / "core.txt").read_bytes(), b"ported\n")
                    self.assertFalse((source / "new-at-head.txt").exists())
                    self.assertEqual((source / "added.txt").read_bytes(), b"new implementation\n")
                    self.assertEqual(prepare.changed(), ["added.txt", "core.txt"])
                    (source / "local-notes.txt").write_bytes(b"preserve\n")
                self.assertEqual((source / "local-notes.txt").read_bytes(), b"preserve\n")
                with patch.object(sys, "argv", ["prepare_canary.py", "--export"]):
                    prepare.main()
                self.assertIn(b"+++ b/added.txt", patchfile.read_bytes())
                self.assertNotIn(b"local-notes.txt", patchfile.read_bytes())
                prepare.main()
                self.assertEqual((source / "added.txt").read_bytes(), b"new implementation\n")


if __name__ == "__main__":
    unittest.main()
