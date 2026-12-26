"""Tests for tools/parts.py. Downloads come from files and a server on the
loopback interface; nothing reaches the network."""

import functools
import hashlib
import http.server
import io
import pathlib
import sys
import tarfile
import tempfile
import threading
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))

import parts  # noqa: E402

PAYLOAD = b"pinned payload\n" * 40


def part_for(url, data=PAYLOAD):
    return parts.Part(name="demo", title="Demo", enables="nothing",
                      licence="none", kind="source", url=url,
                      version="v1", sha256=hashlib.sha256(data).hexdigest())


class Served:
    """A directory served on 127.0.0.1."""

    def __init__(self, folder):
        class Quiet(http.server.SimpleHTTPRequestHandler):
            def log_message(self, *args):
                pass

        handler = functools.partial(Quiet, directory=str(folder))
        self.httpd = http.server.ThreadingHTTPServer(("127.0.0.1", 0),
                                                     handler)
        self.thread = threading.Thread(target=self.httpd.serve_forever,
                                       daemon=True)

    def __enter__(self):
        self.thread.start()
        return f"http://127.0.0.1:{self.httpd.server_address[1]}"

    def __exit__(self, *exc):
        self.httpd.shutdown()
        self.httpd.server_close()
        self.thread.join()


class FetchTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.root = pathlib.Path(self.tmp.name)
        self.src = self.root / "src"
        self.src.mkdir()
        (self.src / "demo.tar.gz").write_bytes(PAYLOAD)
        self.cache = self.root / "cache"

    def test_file_url_matches_the_pin(self):
        url = (self.src / "demo.tar.gz").as_uri()
        path = parts.fetch(part_for(url), self.cache)
        self.assertEqual(path.read_bytes(), PAYLOAD)
        self.assertTrue(str(path).startswith(str(self.cache)))

    def test_http_server(self):
        with Served(self.src) as base:
            path = parts.fetch(part_for(base + "/demo.tar.gz"), self.cache)
        self.assertEqual(path.read_bytes(), PAYLOAD)

    def test_mismatch_is_refused_and_leaves_nothing(self):
        url = (self.src / "demo.tar.gz").as_uri()
        with self.assertRaises(parts.PartError) as ctx:
            parts.fetch(part_for(url, b"something else"), self.cache)
        self.assertIn("not using it", str(ctx.exception))
        self.assertEqual(list(self.cache.rglob("*.*")), [])

    def test_offline_says_so(self):
        with Served(self.src) as base:
            pass
        with self.assertRaises(parts.PartError) as ctx:
            parts.fetch(part_for(base + "/demo.tar.gz"), self.cache)
        self.assertIn("cannot download", str(ctx.exception))
        self.assertEqual(list(self.cache.rglob("*.*")), [])

    def test_cache_is_reused_without_a_download(self):
        url = (self.src / "demo.tar.gz").as_uri()
        part = part_for(url)
        first = parts.fetch(part, self.cache)

        def no_network(_url):
            raise AssertionError("downloaded again")

        self.assertEqual(parts.fetch(part, self.cache, no_network), first)

    def test_corrupt_cache_is_fetched_again(self):
        url = (self.src / "demo.tar.gz").as_uri()
        part = part_for(url)
        path = parts.fetch(part, self.cache)
        path.write_bytes(b"damaged")
        self.assertEqual(parts.fetch(part, self.cache).read_bytes(), PAYLOAD)

    def test_a_part_without_a_download(self):
        with self.assertRaises(parts.PartError):
            parts.fetch(parts.Part(name="x", title="X", enables="", licence="",
                                   kind="source"), self.cache)

    def test_cache_folder_follows_xdg(self):
        self.assertEqual(parts.cache_dir({"XDG_CACHE_HOME": "/x"}),
                         pathlib.Path("/x/acorn-pi/parts"))
        self.assertEqual(parts.cache_dir({}).parts[-3:],
                         (".cache", "acorn-pi", "parts"))


class RomTests(unittest.TestCase):
    def rom(self):
        data = bytearray(parts.ROM_SIZE)
        data[6] = 0x82
        data[7] = 0x0E
        data[0x0E:0x12] = b"\0(C)"
        return bytes(data)

    def test_good_rom(self):
        parts.check_rom(self.rom())

    def test_bad_roms(self):
        with self.assertRaises(parts.PartError):
            parts.check_rom(self.rom()[:8192])
        with self.assertRaises(parts.PartError):
            parts.check_rom(bytes(parts.ROM_SIZE))

    def test_build_runs_beebasm_on_the_top_file(self):
        archive = pathlib.Path(tempfile.mkdtemp()) / "mmfs.tar.gz"
        self.addCleanup(archive.unlink)
        with tarfile.open(archive, "w:gz") as tar:
            body = b"INCLUDE x\n"
            info = tarfile.TarInfo("MMFS-abc/" + parts.MMFS_TOP)
            info.size = len(body)
            tar.addfile(info, io.BytesIO(body))
        calls = []
        rom = self.rom()

        def fake_run(cmd, cwd, **kw):
            calls.append((cmd, cwd.name))
            assert (cwd / "DEVICE.asm").read_text() == parts.DEVICE_ASM
            pathlib.Path(cmd[-1]).write_bytes(rom)
            return type("R", (), {"returncode": 0, "stdout": "",
                                  "stderr": ""})()

        self.assertEqual(parts.build_mastersd_rom(archive, fake_run), rom)
        self.assertEqual(calls[0][0][:2], ["beebasm", "-i"])
        self.assertEqual(calls[0][1], "MMFS-abc")

    def test_build_failure_is_reported(self):
        archive = pathlib.Path(tempfile.mkdtemp()) / "mmfs.tar.gz"
        self.addCleanup(archive.unlink)
        with tarfile.open(archive, "w:gz") as tar:
            info = tarfile.TarInfo("MMFS-abc/" + parts.MMFS_TOP)
            tar.addfile(info, io.BytesIO(b""))

        def fail(cmd, cwd, **kw):
            return type("R", (), {"returncode": 1, "stdout": "",
                                  "stderr": "syntax error"})()

        with self.assertRaises(parts.PartError) as ctx:
            parts.build_mastersd_rom(archive, fail)
        self.assertIn("syntax error", str(ctx.exception))


class ListTests(unittest.TestCase):
    def test_every_part_is_listed_with_its_licence(self):
        text = parts.list_text()
        for part in parts.PARTS.values():
            self.assertIn(part.name, text)
            self.assertIn(part.licence, text)
        self.assertIn(parts.MMFS_SHA256, text)

    def test_missing_tools(self):
        self.assertEqual(
            parts.missing_tools(parts.PARTS["mastersd-rom"], lambda t: None),
            ["beebasm"])


if __name__ == "__main__":
    unittest.main()
