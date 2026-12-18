# SPDX-License-Identifier: GPL-3.0-or-later
"""V2.73 boot-hook patch: derived only from the one pinned script, validated, and gated like the V2.57 hook."""
import hashlib
import subprocess
import tempfile
import unittest
from pathlib import Path

from diskos_installer import imagebuild as ib

STOCK = Path(__file__).with_name("fixtures_273_fiio_init.sh")


class Boot273(unittest.TestCase):
    def test_patch_validates_and_parses(self):
        raw = STOCK.read_bytes()
        self.assertIn(hashlib.sha256(raw).hexdigest(), ib.KNOWN_FIIO_INIT_273_SHA256)
        out = ib._patched_boot_bytes(raw)
        ib._validate_boot_hook(out)
        with tempfile.NamedTemporaryFile(suffix=".sh") as f:
            f.write(out); f.flush()
            self.assertEqual(subprocess.run(["sh", "-n", f.name]).returncode, 0)
        self.assertEqual(ib._patched_boot_bytes(raw), out)          # deterministic

    def test_unknown_script_refused(self):
        with self.assertRaises(ib.BuildError):
            ib._patched_boot_bytes(STOCK.read_bytes() + b"# changed\n")

    def test_every_usr_data_launch_is_gated(self):
        out = ib._patched_boot_bytes(STOCK.read_bytes()).decode()
        self.assertNotIn("PLAYER_BINARY=/usr/data", out)
        self.assertIn("killall -9 mq_ui udhcpc", out)

    def test_pins(self):
        self.assertEqual(ib.PINNED_ROOTFS["273"][1], 81620992)
        self.assertIn("273", ib.INSTALL_FW)


if __name__ == "__main__":
    unittest.main()
