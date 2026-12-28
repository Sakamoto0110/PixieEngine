"""Regression tests for the Windows export qualification fixtures."""

import argparse
import os
from pathlib import Path
import stat
import tempfile
import unittest
from unittest.mock import patch

import export_fixtures as fixtures


class ExportFixtures(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.work = Path(folder.name)
        self.target = self.work / "target"
        self.target.mkdir()
        self.sentinel = self.target / "preserve.txt"
        self.sentinel.write_bytes(b"preserve")
        self.link = self.work / "junction"

    @unittest.skipUnless(os.name == "nt", "requires Windows directory junctions")
    def test_junction_removed_after_success_and_failure(self):
        for fail in (False, True):
            with self.subTest(fail=fail):
                entry = self.work / ("failure" if fail else "success")
                try:
                    with fixtures.junction(entry, self.target) as link:
                        self.assertEqual(link.lstat().st_reparse_tag, stat.IO_REPARSE_TAG_MOUNT_POINT)
                        self.assertTrue(link.samefile(self.target))
                        if fail:
                            raise RuntimeError("synthetic test failure")
                except RuntimeError as error:
                    self.assertTrue(fail)
                    self.assertEqual(str(error), "synthetic test failure")
                self.assertFalse(os.path.lexists(entry))
                self.assertEqual(self.sentinel.read_bytes(), b"preserve")

    def test_partial_setup_is_removed(self):
        with patch.object(fixtures, "_set_junction", side_effect=OSError("setup failed")):
            with self.assertRaisesRegex(OSError, "setup failed"):
                with fixtures.junction(self.link, self.target):
                    self.fail("setup should have failed")
        self.assertFalse(os.path.lexists(self.link))
        self.assertEqual(self.sentinel.read_bytes(), b"preserve")

    def test_existing_directory_is_not_owned(self):
        self.link.mkdir()
        with self.assertRaises(FileExistsError):
            with fixtures.junction(self.link, self.target):
                self.fail("an existing directory was accepted")
        self.assertTrue(self.link.is_dir())

    @unittest.skipUnless(os.name == "nt", "requires Windows directory junctions")
    def test_replacement_is_not_owned(self):
        with self.assertRaisesRegex(RuntimeError, "replaced junction"):
            with fixtures.junction(self.link, self.target):
                self.link.rmdir()
                self.link.mkdir()
        self.assertTrue(self.link.is_dir())
        self.assertEqual(self.sentinel.read_bytes(), b"preserve")

    def test_only_the_disposable_package_is_removed(self):
        receipt = self.work / "results.json"
        receipt.write_text("[]", encoding="utf-8")
        with self.assertRaisesRegex(RuntimeError, "synthetic test failure"):
            with fixtures.package_copy(self.target, self.work, "negative") as copy:
                (copy / self.sentinel.name).unlink()
                raise RuntimeError("synthetic test failure")
        self.assertFalse(copy.exists())
        self.assertEqual(self.sentinel.read_bytes(), b"preserve")
        self.assertEqual(receipt.read_text(encoding="utf-8"), "[]")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--work", required=True, type=Path)
    args = parser.parse_args()
    args.work.mkdir(parents=True, exist_ok=True)
    tempfile.tempdir = str(args.work.resolve())
    unittest.main(argv=[__file__], verbosity=2)
