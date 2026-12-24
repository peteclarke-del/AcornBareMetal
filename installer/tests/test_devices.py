from __future__ import annotations

import contextlib
import io
import unittest
from unittest import mock

from acorn_installer import devices
from acorn_installer.card import make_card


def disk(**over) -> dict:
    node = {"name": "sdb", "path": "/dev/sdb", "size": 31_900_000_000,
            "rm": True, "tran": "usb", "type": "disk", "model": "SD Reader ",
            "mountpoints": [None], "children": [
                {"name": "sdb1", "path": "/dev/sdb1", "type": "part",
                 "mountpoints": [None]}]}
    node.update(over)
    return node


MOUNTED = disk(name="sdc", path="/dev/sdc")
MOUNTED["children"][0]["mountpoints"] = ["/media/x"]
NODES = [
    disk(),
    disk(name="sda", path="/dev/sda", rm=False, tran="sata", model="System"),
    MOUNTED,
    disk(name="sdd", path="/dev/sdd", size=0, model=None),
    disk(name="sde", path="/dev/sde", size=2_000_000_000_000),
    {"name": "sdb1", "path": "/dev/sdb1", "type": "part"},
]


class Scan(unittest.TestCase):
    def test_offered_and_refused(self) -> None:
        found = devices.scan(NODES)
        self.assertEqual([d.path for d in devices.offered(found)],
                         ["/dev/sdb"])
        self.assertEqual([d.path for d in devices.refused(found)],
                         ["/dev/sda", "/dev/sdc", "/dev/sdd", "/dev/sde"])
        self.assertTrue(all(d.reasons for d in devices.refused(found)))
        self.assertTrue(any("unmount" in r for r in found[2].reasons))

    def test_label_names_size_and_model(self) -> None:
        card = devices.scan(NODES)[0]
        self.assertEqual(card.label, "/dev/sdb  31.9 GB  SD Reader")
        self.assertEqual(card.size_text, "31.9 GB")
        self.assertEqual(devices.scan(NODES)[3].model, "unknown model")

    def test_same_verdicts_as_list(self) -> None:
        out = io.StringIO()
        with mock.patch.object(make_card, "lsblk_devices",
                               return_value=NODES), \
                contextlib.redirect_stdout(out):
            make_card.list_devices()
            found = devices.scan()
        listed = out.getvalue().splitlines()
        self.assertEqual(len(listed), len(found))
        for line, d in zip(listed, found):
            self.assertEqual(line.endswith("[ok]"), d.offered)

    def test_recheck(self) -> None:
        self.assertEqual(devices.recheck("/dev/sdb", NODES).path, "/dev/sdb")
        self.assertIsNone(devices.recheck("/dev/sda", NODES))
        self.assertIsNone(devices.recheck("/dev/sdz", NODES))
        self.assertIsNone(devices.recheck("/dev/sdb", [MOUNTED]))


if __name__ == "__main__":
    unittest.main()
