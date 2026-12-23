"""lou-lib's verify_ota_channel.py, run as this base runs it, accepts only MeshCore-lou-gdpr's channel.

An image baked for the gdpr fork's own channel (observer-gdpr-ota), for lou-observer's or for the old
MeshCore-lou is refused (L24-59). Needs lou-lib where tools/lou-tool.sh finds it (lou-tests.sh installs it).
"""
from pathlib import Path
import subprocess
import tempfile
import unittest

BASE = Path(__file__).resolve().parents[2]
REPO = "sweden-mesh/MeshCore-lou-gdpr"


def image(stable, dev):
    return (b"\x00junk\x00ota-base-native:%s\x00ota-base-stable:%s\x00ota-base-dev:%s\x00"
            % (stable.encode(), stable.encode(), dev.encode()))


def github(repo):
    return ("https://github.com/%s/releases/latest/download" % repo,
            "https://github.com/%s/releases/download/beta" % repo)


class GdprChannelTest(unittest.TestCase):
    def verify(self, data):
        with tempfile.TemporaryDirectory() as d:
            path = Path(d) / "firmware.bin"
            path.write_bytes(data)
            r = subprocess.run(["bash", str(BASE / "tools/lou-tool.sh"), "verify_ota_channel.py",
                                "--repo", REPO, "--expect", "prod", "--no-compat", str(path)],
                               cwd=BASE, text=True, capture_output=True)
        self.assertNotEqual(r.returncode, 2, "lou-lib or its verify_ota_channel.py not found: " + r.stderr)
        return r.returncode

    def test_own_channel_passes(self):
        self.assertEqual(self.verify(image(*github(REPO))), 0)

    def test_gdpr_fork_channel_is_refused(self):
        self.assertEqual(self.verify(image("https://observer-gdpr-ota.meshcoresverige.se/v",
                                           "https://observer-gdpr-ota.meshcoresverige.se/beta/v")), 1)

    def test_lou_observer_channel_is_refused(self):
        self.assertEqual(self.verify(image(*github("sweden-mesh/MeshCore-lou-observer"))), 1)

    def test_old_lou_channel_is_refused(self):
        prod = github("sweden-mesh/MeshCore-lou")[0]
        self.assertEqual(self.verify(image(prod, prod)), 1)


if __name__ == "__main__":
    unittest.main()
