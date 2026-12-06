"""Offline unit tests. Device discovery/writes are mocked using temp files."""
import hashlib
import pathlib
import tempfile
import unittest
from unittest.mock import patch
import sys
sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[1]))
import bootkit as b

UUID = "aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee"
CFG = b"serial 0 115200 0\r\ntimeout 30\r\nprompt 0\r\n\r\ndefault Normal\r\n\r\nlabel Normal\r\nkernel kernel\r\nappend reason=normal\r\n\r\nlabel Recovery\r\nkernel kernel\r\nappend reason=diag\r\n"
KERNEL = bytearray(1024 * 1024 + 1)
KERNEL[510:512] = b"\x55\xaa"
KERNEL[514:518] = b"HdrS"
HASH = hashlib.sha256(KERNEL).hexdigest()

def fake_extract(image, out):
    out.write_bytes(KERNEL)
    return b.kernel_check(out)

class BootKitTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.root = pathlib.Path(self.tmp.name)
        self.target = self.root / "internal"
        self.target.mkdir()
        (self.target / "SYSLINUX.CFG").write_bytes(CFG)
        for marker in b.MARKERS:
            (self.target / marker).write_bytes(marker.encode())
        self.image = self.root / "slot.img"
        self.image.write_bytes(b"fixture")
        self.bundle = self.root / "bundle"
        self.backup = self.root / "backup"
        self.identity = {"usb_serial":"TEST", "fs_uuid":"0000-1111", "disk_bytes":250609664, "partition_bytes":117424128}

    def prepare(self):
        with patch.object(b, "extract", side_effect=fake_extract):
            b.prepare(self.image, UUID, self.target / "SYSLINUX.CFG", self.bundle)

    def test_patch_preserves_entries(self):
        s = b.render_config(CFG, UUID).decode()
        self.assertIn("timeout 100\nprompt 1", s)
        self.assertIn("default ZimaOS", s)
        self.assertIn(f"root=PARTUUID={UUID} rauc.slot=A", s)
        self.assertIn("label Normal\nkernel kernel\nappend reason=normal", s)
        self.assertIn("label Recovery\nkernel kernel\nappend reason=diag", s)

    def test_reject_modified_and_invalid_config(self):
        with self.assertRaises(ValueError):
            b.render_config(b.render_config(CFG, UUID), UUID)
        with self.assertRaises(ValueError):
            b.render_config(CFG, "bad")
        with self.assertRaises(ValueError):
            b.render_config(CFG.replace(b"timeout 30", b"timeout 30\ntimeout 50"), UUID)
        with self.assertRaises(ValueError):
            b.render_config(CFG.replace(b"default Normal", b"default Other"), UUID)

    def test_kernel_signature(self):
        with self.assertRaises(ValueError):
            b.kernel_check(self.image)
        self.image.write_bytes(KERNEL)
        self.assertEqual(b.kernel_check(self.image), HASH)

    def test_bundle_integrity_and_tamper(self):
        self.prepare()
        _, manifest = b.verify_bundle(self.bundle)
        self.assertEqual(manifest["kernel_sha256"], HASH)
        self.assertEqual((self.bundle / "SYSLINUX.CFG.original").read_bytes(), CFG)
        (self.bundle / "SYSLINUX.CFG").write_bytes(b"tamper")
        with self.assertRaises(ValueError):
            b.verify_bundle(self.bundle)

    def test_failed_prepare_has_no_bundle(self):
        with patch.object(b, "extract", side_effect=ValueError("unsupported compression")):
            with self.assertRaises(ValueError):
                b.prepare(self.image, UUID, self.target / "SYSLINUX.CFG", self.bundle)
        self.assertFalse(self.bundle.exists())

    def test_same_filesystem_backup_rejected(self):
        with self.assertRaises(ValueError):
            b.ensure_separate(self.root, self.target)

    def test_backup_install_and_restore_mocked(self):
        self.prepare()
        with patch.object(b, "inspect_internal", return_value=(self.target, "/dev/mock0", self.identity, True)), \
             patch.object(b, "ensure_separate"), \
             patch.object(b, "discover_external", return_value=("/dev/mock1", self.image, UUID)), \
             patch.object(b, "extract", side_effect=fake_extract), \
             patch.object(b, "KNOWN_HASH", HASH), \
             patch.object(b, "sync_dir"):
            b.backup(self.target, self.backup)
            b.install(self.bundle, self.target, "/dev/mock1", self.backup)
            self.assertEqual((self.target / "SYSLINUX.CFG").read_bytes(), CFG)
            self.assertFalse((self.target / "bzImage").exists())
            with patch.object(b, "explicit_write", return_value=True):
                b.install(self.bundle, self.target, "/dev/mock1", self.backup, True)
                b.verify_installed(self.bundle, self.target)
                self.assertEqual(b.digest(self.target / "bzImage"), HASH)
                with self.assertRaises(ValueError):
                    b.install(self.bundle, self.target, "/dev/mock1", self.backup, True)
                b.restore(self.bundle, self.target, self.backup, True)
            self.assertFalse((self.target / "bzImage").exists())
            self.assertEqual((self.target / "SYSLINUX.CFG").read_bytes(), CFG)
            for marker in b.MARKERS:
                self.assertEqual((self.target / marker).read_bytes(), marker.encode())

    def test_wrong_device_or_uuid_rejected(self):
        self.prepare()
        with patch.object(b, "inspect_internal", return_value=(self.target, "/dev/mock0", self.identity, True)), \
             patch.object(b, "discover_external", return_value=("/dev/mock0", self.image, UUID)):
            with self.assertRaises(ValueError):
                b.install(self.bundle, self.target, "/dev/mock0", self.backup, True)

if __name__ == "__main__":
    unittest.main()
