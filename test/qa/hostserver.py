"""A host control server for a test, and a client logged in to it."""

from __future__ import annotations

import pathlib
import shutil
import socket
import subprocess
import sys
import tempfile
import time
import unittest

REPO_ROOT = pathlib.Path(__file__).resolve().parents[2]
SERVER = REPO_ROOT / "build" / "ctl-host-server"
sys.path.insert(0, str(REPO_ROOT / "tools"))

import acorn_ctl  # noqa: E402


@unittest.skipUnless(SERVER.exists(), "build/ctl-host-server not built")
class HostServerCase(unittest.TestCase):
    """Starts build/ctl-host-server on a free port with a scratch card root."""

    def start(self, *extra: str) -> acorn_ctl.Client:
        with socket.socket() as s:
            s.bind(("127.0.0.1", 0))
            port = s.getsockname()[1]
        self.root = pathlib.Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.root, True)
        proc = subprocess.Popen([str(SERVER), str(port), str(self.root), *extra],
                                stdout=subprocess.DEVNULL)
        self.addCleanup(self.stop, proc)
        for _ in range(100):
            try:
                socket.create_connection(("127.0.0.1", port), 0.2).close()
                break
            except OSError:
                time.sleep(0.05)
        client = acorn_ctl.Client("127.0.0.1", port)
        self.addCleanup(client.close)
        return client

    @staticmethod
    def show_mode0(c: acorn_ctl.Client) -> None:
        """Program a MODE 0 display with a block of pixels, then pause."""
        c.pause_now()
        for reg, val in enumerate((127, 80, 98, 0x28, 38, 0, 32, 34, 1, 7)):
            c.poke("FE00", bytes([reg]))
            c.poke("FE01", bytes([val]))
        c.poke("FE20", bytes([0x9C]))
        c.mem_load("3000", bytes([0xFF, 0x0F]) * 60)
        c.resume_quiet()
        time.sleep(0.2)
        c.pause_now()

    @staticmethod
    def stop(proc: subprocess.Popen) -> None:
        proc.kill()
        proc.wait(timeout=5)
