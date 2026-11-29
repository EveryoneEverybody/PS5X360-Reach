import importlib.util
import json
from pathlib import Path
import unittest
from unittest.mock import Mock

def load(filename):
    spec = importlib.util.spec_from_file_location(filename, Path(__file__).with_name(filename))
    m = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(m)
    return m

pkg = load("package-reach-test.py")
deploy = load("deploy-reach-test.py")

class PackageTests(unittest.TestCase):
    def setUp(self):
        self.image = b"\0".join([
            b"/data/homebrew/PPSA50012/saves",
            b"/data/homebrew/PPSA50012/logs",
            b"/download0/xbox360ps5-reach/profile.txt",
            b"BOOT log stream on TCP 9101", pkg.VERSION.encode()])
    def test_candidate_markers(self):
        pkg.check_identity(self.image)
    def test_missing_marker(self):
        with self.assertRaisesRegex(ValueError, "Missing"):
            pkg.check_identity(self.image.replace(b"9101", b"9100"))
    def test_original_paths_refused(self):
        for old in (b"/data/homebrew/PPSA50011/logs", b"/download0/xbox360ps5/content"):
            with self.subTest(old=old), self.assertRaisesRegex(ValueError, "Original"):
                pkg.check_identity(self.image + b"\0" + old)
    def test_param_identity(self):
        old = {"titleId":"PPSA50011", "conceptId":"50011", "contentId":"original",
               "localizedParameters":{"en-US":{"titleName":"PS5X360"}}}
        result = json.loads(pkg.isolated_param(json.dumps(old)))
        self.assertEqual(result["titleId"], "PPSA50012")
        self.assertEqual(result["conceptId"], "50012")
        self.assertEqual(result["contentId"], "UP9000-PPSA50012_00-XBOX360PS5REACH1")
        self.assertEqual(result["localizedParameters"]["en-US"]["titleName"], "PS5X360-Reach")
        self.assertEqual(old["titleId"], "PPSA50011")
        old["titleId"] = "PPSA50012"
        with self.assertRaises(ValueError):
            pkg.isolated_param(json.dumps(old))

class DeploymentPathTests(unittest.TestCase):
    def test_absent_path(self):
        import ftplib
        ftp = Mock()
        ftp.pwd.return_value = "/"
        ftp.cwd.side_effect = [ftplib.error_perm("550 No such file or directory"), None]
        self.assertFalse(deploy.exists(ftp, deploy.DEST))
        ftp.cwd.assert_called_with("/")
    def test_permission_denied_not_absent(self):
        import ftplib
        ftp = Mock()
        ftp.pwd.return_value = "/"
        ftp.cwd.side_effect = [ftplib.error_perm("550 Permission denied"), None]
        with self.assertRaises(ftplib.error_perm):
            deploy.exists(ftp, deploy.DEST)
    def test_existing_path(self):
        ftp = Mock()
        ftp.pwd.return_value = "/"
        self.assertTrue(deploy.exists(ftp, deploy.DEST))
        self.assertNotEqual(deploy.DEST, deploy.ORIGINAL)

if __name__ == "__main__":
    unittest.main()
