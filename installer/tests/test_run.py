import os
import pathlib
import tempfile
import unittest
from unittest import mock

from acorn_installer import job
from acorn_installer.devices import Disk
from acorn_installer.run import Run
from acorn_installer.settings import Settings

CARD = Disk("/dev/sdb", 31_900_000_000, "SD Reader")


class Fake:
    """A job that records being run and replays a result."""

    def __init__(self, result, touch=None):
        self.result, self.touch = result, touch
        self.ran = False

    def run(self, on_event):
        self.ran = True
        if self.touch:
            self.touch.write_bytes(b"image")
        on_event(job.Event("log", "line"))
        return self.result

    def cancel(self):
        pass


class RunTests(unittest.TestCase):
    def setUp(self) -> None:
        self.dir = tempfile.TemporaryDirectory()
        self.image = pathlib.Path(self.dir.name) / "sub" / "card.img"
        self.addCleanup(self.dir.cleanup)
        self.events = []
        self.argv = None
        self.write_args = None

    def run_with(self, settings, disk, build, write=None, recheck=lambda p: CARD):
        def make_build(argv):
            self.argv = argv
            return build

        def make_write(image, device):
            self.write_args = (image, device)
            return write

        run = Run(settings, disk, image=self.image, make_build=make_build,
                  make_write=make_write, recheck=recheck)
        return run, run.execute(self.events.append)

    def settings(self, **kw):
        return Settings(machine="modelb", device="/dev/sdb", **kw)

    def test_image_mode_builds_to_the_chosen_file(self) -> None:
        s = self.settings(to_image=True, image=self.image)
        _, out = self.run_with(s, None, Fake(job.Result(0), touch=self.image))
        self.assertTrue(out.ok)
        self.assertEqual(out.image, self.image)
        self.assertIsNone(self.write_args)
        self.assertTrue(self.image.exists())
        self.assertEqual(self.argv[self.argv.index("--image") + 1], str(self.image))

    def test_card_mode_builds_then_writes_then_removes_the_image(self) -> None:
        build = Fake(job.Result(0), touch=self.image)
        write = Fake(job.Result(0, verified=True))
        _, out = self.run_with(self.settings(), CARD, build, write)
        self.assertTrue(out.ok)
        self.assertEqual(out.message, "Card written and verified")
        self.assertEqual(self.write_args, (self.image, "/dev/sdb"))
        self.assertFalse(self.image.exists())
        self.assertIn(job.Event("step", "authorise"), self.events)

    def test_unverified_write_is_a_failure(self) -> None:
        build = Fake(job.Result(0), touch=self.image)
        write = Fake(job.Result(0, verified=False, last_error="odd"))
        _, out = self.run_with(self.settings(), CARD, build, write)
        self.assertFalse(out.ok)
        self.assertEqual(out.detail, "odd")

    def test_build_failure_does_not_write(self) -> None:
        build = Fake(job.Result(2, last_error="error: no toolchain"),
                     touch=self.image)
        _, out = self.run_with(self.settings(), CARD, build, Fake(job.Result(0)))
        self.assertFalse(out.ok)
        self.assertEqual(out.detail, "error: no toolchain")
        self.assertIsNone(self.write_args)
        self.assertFalse(self.image.exists())

    def test_refused_disk_is_not_written(self) -> None:
        build = Fake(job.Result(0), touch=self.image)
        _, out = self.run_with(self.settings(), CARD, build, Fake(job.Result(0)),
                               recheck=lambda p: None)
        self.assertFalse(out.ok)
        self.assertIn("no longer available", out.message)
        self.assertIsNone(self.write_args)
        self.assertFalse(self.image.exists())

    def test_a_different_disk_under_the_same_name_is_not_written(self) -> None:
        build = Fake(job.Result(0), touch=self.image)
        other = Disk("/dev/sdb", 64_000_000_000, "Other Reader")
        _, out = self.run_with(self.settings(), CARD, build, Fake(job.Result(0)),
                               recheck=lambda p: other)
        self.assertFalse(out.ok)
        self.assertIn("changed", out.message)
        self.assertIsNone(self.write_args)
        self.assertFalse(self.image.exists())

    def test_discard_removes_the_card_image_but_not_a_saved_one(self) -> None:
        self.image.parent.mkdir()
        self.image.write_bytes(b"image")
        run = Run(self.settings(), CARD, image=self.image)
        run.discard()
        self.assertFalse(self.image.exists())
        self.image.write_bytes(b"image")
        run = Run(self.settings(to_image=True, image=self.image), None)
        run.discard()
        self.assertTrue(self.image.exists())

    def test_the_cache_folder_is_private(self) -> None:
        cache = pathlib.Path(self.dir.name) / "cache"
        with mock.patch.dict(os.environ, {"XDG_CACHE_HOME": str(cache)}):
            run = Run(self.settings(), CARD,
                      make_build=lambda argv: Fake(job.Result(0)))
            run.execute(self.events.append)
        self.assertEqual(run.settings.image.parent.stat().st_mode & 0o777,
                         0o700)

    def test_cancel_at_the_password_prompt_is_allowed(self) -> None:
        build = Fake(job.Result(0), touch=self.image)
        holder = {}

        class Prompt(Fake):
            def run(inner, on_event):
                holder["cancel"] = holder["run"].cancel()
                return job.Result(143, cancelled=True)

        run = Run(self.settings(), CARD, image=self.image,
                  make_build=lambda a: build,
                  make_write=lambda i, d: Prompt(None), recheck=lambda p: CARD)
        holder["run"] = run
        out = run.execute(lambda e: None)
        self.assertTrue(holder["cancel"])
        self.assertTrue(out.cancelled)
        self.assertFalse(self.image.exists())

    def test_a_dismissed_password_prompt_is_explained(self) -> None:
        build = Fake(job.Result(0), touch=self.image)
        _, out = self.run_with(self.settings(), CARD, build,
                               Fake(job.Result(126)))
        self.assertFalse(out.ok)
        self.assertIn("password was not given", out.detail)

    def test_cancel_before_the_build_starts(self) -> None:
        build = Fake(job.Result(130, cancelled=True))
        run = Run(self.settings(), CARD, image=self.image,
                  make_build=lambda a: build)
        self.assertTrue(run.cancel())
        out = run.execute(lambda e: None)
        self.assertTrue(out.cancelled)
        self.assertFalse(build.ran)

    def test_cancel_refused_while_writing(self) -> None:
        build = Fake(job.Result(0), touch=self.image)
        holder = {}

        class Writer(Fake):
            def run(inner, on_event):
                holder["before"] = holder["run"].writing
                on_event(job.Event("step", "write"))
                holder["writing"] = holder["run"].writing
                holder["cancel"] = holder["run"].cancel()
                return job.Result(0, verified=True)

        run = Run(self.settings(), CARD, image=self.image,
                  make_build=lambda a: build,
                  make_write=lambda i, d: Writer(None), recheck=lambda p: CARD)
        holder["run"] = run
        out = run.execute(lambda e: None)
        self.assertFalse(holder["before"])
        self.assertTrue(holder["writing"])
        self.assertFalse(holder["cancel"])
        self.assertTrue(out.ok)

    def test_wifi_passphrase_is_removed_after_the_run(self) -> None:
        s = self.settings(wifi=True, ssid="Home", passphrase="hunter22hunter",
                          country="GB", to_image=True, image=self.image)
        self.run_with(s, None, Fake(job.Result(0), touch=self.image))
        name = self.argv[self.argv.index("--wifi-pass-file") + 1]
        self.assertFalse(pathlib.Path(name).exists())
        self.assertNotIn("hunter22hunter", " ".join(self.argv))

    def test_control_password_file_exists_during_the_build_only(self) -> None:
        s = self.settings(control=True, control_password="controlpass1",
                          to_image=True, image=self.image)
        seen = {}

        class Peek(Fake):
            def run(inner, on_event):
                name = self.argv[self.argv.index("--control-password-file") + 1]
                seen["text"] = pathlib.Path(name).read_text()
                seen["name"] = name
                return super().run(on_event)

        self.run_with(s, None, Peek(job.Result(1)))
        self.assertEqual(seen["text"], "controlpass1")
        self.assertFalse(pathlib.Path(seen["name"]).exists())
        self.assertNotIn("controlpass1", " ".join(self.argv))


if __name__ == "__main__":
    unittest.main()
