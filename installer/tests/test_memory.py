import json
import pathlib
import tempfile
import unittest

from acorn_installer import memory
from acorn_installer.settings import Settings


class MemoryTests(unittest.TestCase):
    def setUp(self) -> None:
        self.dir = tempfile.TemporaryDirectory()
        self.addCleanup(self.dir.cleanup)
        self.path = pathlib.Path(self.dir.name) / "sub" / "settings.json"

    def test_round_trip(self) -> None:
        s = Settings(machine="master128", remote=False, hostname="beeb",
                     wifi=True, ssid="Home", country="GB", wifi_driver=False,
                     rom_tree=pathlib.Path("/r"), mmb=pathlib.Path("/m.mmb"),
                     use_mmb=False, to_image=True,
                     image=pathlib.Path("/i.img"))
        memory.save(s, self.path)
        self.assertEqual(memory.load(self.path), s)

    def test_skipping_the_kernel_build_is_not_remembered(self) -> None:
        memory.save(Settings(use_built=True), self.path)
        self.assertFalse(memory.load(self.path).use_built)

    def test_secrets_and_card_are_not_saved(self) -> None:
        s = Settings(password="topsecret", passphrase="hunter22hunter",
                     device="/dev/sdb")
        memory.save(s, self.path)
        text = self.path.read_text()
        for word in ("topsecret", "hunter22", "/dev/sdb"):
            self.assertNotIn(word, text)
        loaded = memory.load(self.path)
        self.assertEqual((loaded.password, loaded.passphrase, loaded.device),
                         ("", "", ""))

    def test_missing_or_broken_file_gives_defaults(self) -> None:
        self.assertEqual(memory.load(self.path), Settings())
        self.path.parent.mkdir(parents=True)
        for text in ("not json", "[]", "null"):
            self.path.write_text(text)
            self.assertEqual(memory.load(self.path), Settings())

    def test_values_of_the_wrong_type_are_ignored(self) -> None:
        self.path.parent.mkdir(parents=True)
        self.path.write_text(json.dumps(
            {"remote": "yes", "hostname": 5, "wifi_driver": False,
             "machine": "bplus", "rom_tree": 3, "password": "x"}))
        loaded = memory.load(self.path)
        self.assertTrue(loaded.remote)
        self.assertEqual(loaded.hostname, "acorn")
        self.assertFalse(loaded.wifi_driver)
        self.assertEqual(loaded.machine, "bplus")
        self.assertIsNone(loaded.rom_tree)
        self.assertEqual(loaded.password, "")


if __name__ == "__main__":
    unittest.main()
