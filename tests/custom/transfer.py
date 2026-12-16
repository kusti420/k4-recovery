"""Offline tests, no ADB server or device required."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

TOOL = Path(__file__).resolve().parents[2] / "tools/harness_push.py"


class Push(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.source = self.root / "file ' ; $ 🐟.zip"
        self.source.write_bytes(bytes(range(256)) * 8192)
        self.dest = self.root / "out ' ; $ 🐟.zip"
        adb = self.root / "adb"
        adb.write_text("""#!/usr/bin/env python3
import os, sys, subprocess
assert sys.argv[1:5] == ['-s', 'FAKE', 'shell', '-T']
cmd = sys.argv[5].replace('/tmp/harness.', os.environ['ROOT'] + '/harness.')
if cmd.startswith('cat ') and os.getenv('FAIL') == 'drop':
    sys.exit(9)
if cmd.startswith('cat ') and os.getenv('FAIL') == 'slow':
    import time
    time.sleep(0.9)
if cmd.startswith('sha256sum') and os.getenv('FAIL') == 'digest':
    print('0'*64)
    sys.exit()
r = subprocess.run(['/bin/sh', '-c', cmd])
if 'mv -f' in cmd and r.returncode == 0:
    with open('history', 'a') as f:
        f.write(open('harness.progress').read())
sys.exit(r.returncode)
""")
        adb.chmod(0o700)

    def push(self, failure=""):
        return subprocess.run(
            [sys.executable, TOOL, "-s", "FAKE", self.source, self.dest],
            cwd=self.root, timeout=15, capture_output=True,
            env=dict(os.environ, PATH=str(self.root)+":/usr/bin", ROOT=str(self.root),
                     FAIL=failure))

    def test_roundtrip(self):
        result = self.push('slow')
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(self.dest.read_bytes(), self.source.read_bytes())
        rows = [line.split() for line in (self.root / "history").read_text().splitlines()]
        self.assertEqual(rows[0][4], "Running")
        self.assertEqual(rows[1][4], "Running")
        self.assertTrue(0 < int(rows[1][2]) < int(rows[1][3]))
        self.assertEqual(rows[-2][4], "Verifying")
        self.assertEqual(rows[-1][1:5], ["100", "2097152", "2097152", "Done"])
        for row in rows:
            self.assertEqual(len(row), 6)
            self.assertRegex(row[-1], r"^[A-Za-z0-9._-]+$")

    def test_existing(self):
        self.dest.write_bytes(b"keep")
        self.assertNotEqual(self.push().returncode, 0)
        self.assertEqual(self.dest.read_bytes(), b"keep")

    def test_failure(self):
        for error in ("drop", "digest"):
            self.assertNotEqual(self.push(error).returncode, 0)
            self.assertFalse(self.dest.exists())
            self.assertIn(" Failed ", (self.root / "harness.progress").read_text())
            self.assertFalse(list(self.root.glob(".harness-*")))


if __name__ == "__main__":
    unittest.main()
