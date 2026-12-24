"""Tests for tools/wifi_firmware.py with a fake fetcher."""

import hashlib
import pathlib
import sys
import tempfile
import unittest
from unittest import mock

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))

import wifi_firmware as wf  # noqa: E402

COPYRIGHT = """Files: *
License: GPL-2+
 Some other text
 that is not wanted.

License: binary-redist-Cypress
 CYPRESS EULA
 .
 First paragraph of the
 Cypress agreement.

License: binary-redist-Other
 Not ours.

License: Synaptics
 ### SYNAPTICS EULA
 .
 Binary only.
 Second line.
"""


def digest(data):
    return hashlib.sha256(data).hexdigest()


class WifiFirmwareTest(unittest.TestCase):
    def setUp(self):
        self.blobs = {}
        self.data = {}
        for name, (path, _) in wf.BLOBS.items():
            body = name.encode() * 3
            self.blobs[name] = (path, digest(body))
            self.data[wf.BASE_URL.format(rev=wf.REVISION, path=path)] = body
        text = COPYRIGHT.encode()
        url = wf.BASE_URL.format(rev=wf.REVISION, path=wf.COPYRIGHT)
        self.data[url] = text
        self.calls = []
        for patch in (mock.patch.object(wf, "BLOBS", self.blobs),
                      mock.patch.object(wf, "COPYRIGHT_SHA256",
                                        digest(text))):
            patch.start()
            self.addCleanup(patch.stop)
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.cache = pathlib.Path(tmp.name) / "wifi"

    def fetcher(self, url):
        self.calls.append(url)
        return self.data[url]

    def test_extract_licences(self):
        found = wf.extract_licences(COPYRIGHT)
        self.assertEqual(found["binary-redist-Cypress"],
                         "CYPRESS EULA\n\nFirst paragraph of the\n"
                         "Cypress agreement.\n")
        self.assertIn("Binary only.", found["Synaptics"])

    def test_missing_licence_is_an_error(self):
        with self.assertRaises(wf.FirmwareError):
            wf.extract_licences("License: GPL-2\n text\n")

    def test_fetch_and_card_files(self):
        wf.fetch(self.cache, self.fetcher)
        files = wf.card_files(self.cache)
        for name in self.blobs:
            self.assertEqual(files[name], name.encode() * 3)
        for ext in (".bin", ".clm_blob", ".txt"):
            self.assertEqual(
                files["brcmfmac43455-sdio.raspberrypi,5-model-b" + ext],
                files["brcmfmac43455-sdio" + ext])
        self.assertIn("LICENCE.cypress", files)
        self.assertIn(wf.REVISION.encode(), files["SOURCE"])

    def test_second_fetch_uses_the_cache(self):
        wf.fetch(self.cache, self.fetcher)
        count = len(self.calls)
        wf.fetch(self.cache, self.fetcher)
        self.assertEqual(len(self.calls), count)

    def test_changed_revision_refetches(self):
        wf.fetch(self.cache, self.fetcher)
        (self.cache / "REVISION").write_text("old\n")
        self.assertFalse(wf.cached(self.cache))

    def test_bad_checksum_is_refused(self):
        url = wf.BASE_URL.format(rev=wf.REVISION,
                                 path=next(iter(self.blobs.values()))[0])
        self.data[url] = b"tampered"
        with self.assertRaises(wf.FirmwareError):
            wf.fetch(self.cache, self.fetcher)
        self.assertFalse((self.cache / "REVISION").exists())

    def test_bad_copyright_is_refused(self):
        url = wf.BASE_URL.format(rev=wf.REVISION, path=wf.COPYRIGHT)
        self.data[url] = b"License: Synaptics\n x\n"
        with self.assertRaises(wf.FirmwareError):
            wf.fetch(self.cache, self.fetcher)

    def test_pinned_revision_matches_circle(self):
        makefile = (ROOT / "external" / "circle" / "addon" / "wlan" /
                    "firmware" / "Makefile")
        if not makefile.is_file():
            self.skipTest("Circle is not checked out")
        self.assertIn("FIRMWARE ?= " + wf.REVISION, makefile.read_text())


class DeviceCheckTests(unittest.TestCase):
    """remote.cpp checks these sets on the card before starting the driver."""

    def test_every_set_is_complete_and_known_to_the_device_code(self):
        source = (ROOT / "src/platform_circle/remote.cpp").read_text()
        bases = {n[:-4] for n in wf.BLOBS if n.endswith(".bin")}
        for base in bases:
            self.assertIn(f'"{base}"', source)
            self.assertIn(base + ".clm_blob", wf.BLOBS)
            self.assertIn(base + ".txt", wf.BLOBS)


if __name__ == "__main__":
    unittest.main()
