"""Client library for the Acorn control port (see docs/control.md).

    with connect("acorn.local", password="...") as ctl:
        ctl.command("pause")
        print(ctl.regs())
"""

from __future__ import annotations

import hmac
import socket
import time
import zlib

PORT = 6500


# Port commands with no method of their own: send them with Client.command
# (one-line reply) or Client.request (a reply that may carry a payload).
RAW_COMMANDS = frozenset({
    "auth", "bp", "case", "df", "dis", "eval", "events", "finish", "hello", "hw",
    "joy", "key", "mkdir", "mouse", "mv", "pause", "ping", "profile", "quit", "reboot", "reg",
    "resume", "rm", "rmdir", "rtc", "run", "shot", "speed", "stat", "status", "step",
    "stepout", "stepover", "sync", "trace", "version", "watch", "watched",
})


class CtlError(Exception):
    """An `err N text` reply."""

    def __init__(self, code: int, text: str):
        super().__init__(f"err {code} {text}")
        self.code = code
        self.text = text


def fields(reply: str) -> dict[str, str]:
    """The key=value words of a reply."""
    return dict(w.split("=", 1) for w in reply.split() if "=" in w)


class Client:
    def __init__(self, host: str, port: int = PORT, timeout: float = 30.0):
        self.sock = socket.create_connection((host, port), timeout=timeout)
        self.buf = b""
        self.events: list[str] = []
        self.symbols = None  # an acorn_syms.Symbols: labels in address arguments

    def __enter__(self) -> "Client":
        return self

    def __exit__(self, *_: object) -> None:
        self.close()

    def close(self) -> None:
        """Say quit first, so the Pi frees the connection slot at once."""
        try:
            self.sock.sendall(b"quit\n")
        except OSError:
            pass
        self.sock.close()

    def _fill(self) -> None:
        data = self.sock.recv(65536)
        if not data:
            raise EOFError("connection closed")
        self.buf += data

    def exact(self, size: int) -> bytes:
        while len(self.buf) < size:
            self._fill()
        out, self.buf = self.buf[:size], self.buf[size:]
        return out

    def line(self) -> str:
        """The next reply line; event lines are kept in self.events."""
        while True:
            while b"\n" not in self.buf:
                self._fill()
            text, self.buf = self.buf.split(b"\n", 1)
            text = text.decode("latin-1").rstrip("\r")
            if text.startswith("! "):
                self.events.append(text)
                continue
            return text

    def event(self, timeout: float | None = None) -> str:
        """The next event line, waiting for one if none has arrived."""
        if self.events:
            return self.events.pop(0)
        old = self.sock.gettimeout()
        self.sock.settimeout(timeout if timeout is not None else old)
        try:
            while True:
                while b"\n" not in self.buf:
                    self._fill()
                text, self.buf = self.buf.split(b"\n", 1)
                text = text.decode("latin-1").rstrip("\r")
                if text.startswith("! "):
                    return text
        finally:
            self.sock.settimeout(old)

    @staticmethod
    def _check(reply: str) -> str:
        if reply.startswith("err "):
            parts = reply.split(" ", 2)
            raise CtlError(int(parts[1]), parts[2] if len(parts) > 2 else "")
        return reply

    def command(self, *words: str) -> str:
        """Send one command and return its one-line reply. With `symbols`
        set, labels in its address arguments are sent as hex."""
        if self.symbols and words and not any(" " in w for w in words):
            words = (words[0], *self.symbols.rewrite(words[0], list(words[1:])))
        line = " ".join(words)
        if "\n" in line:
            raise ValueError("a command is one line")
        self.sock.sendall(line.encode("latin-1") + b"\n")
        return self._check(self.line())

    def ask(self, line: str) -> str:
        """Send one line and return the raw reply, an `err N text` included."""
        self.sock.sendall(line.encode("latin-1") + b"\n")
        return self.line()

    def request(self, *words: str) -> tuple[str, bytes | None]:
        """Send a command: its one-line reply, and the payload when that reply is `data N`."""
        head = self.command(*words)
        if not head.startswith("data "):
            return head, None
        body = self.exact(int(head.split()[1]))
        self.exact(1)
        return head, body

    def payload(self, *words: str) -> bytes:
        """A command whose reply is `data N`, N bytes and a newline."""
        head = self.command(*words)
        if not head.startswith("data "):
            raise CtlError(0, f"expected data, got {head}")
        size = int(head.split()[1])
        body = self.exact(size)
        self.exact(1)
        return body

    def login(self, password: str) -> None:
        nonce = fields(self.command("hello")).get("nonce")
        if nonce is None:
            return
        mac = hmac.new(password.encode(), nonce.encode(), "sha256")
        self.command("auth", mac.hexdigest())

    # State -------------------------------------------------------------

    def health(self) -> dict[str, str]:
        """The 5-second figures and the build id, as key=value."""
        return fields(self.command("health"))

    def health_windows(self, seconds: float, poll: float = 2.0):
        """Yield the health of each new 5-second window that closes within
        `seconds`. Polling is faster than the window so none is missed."""
        last = int(self.health()["window"])
        end = time.monotonic() + seconds
        while time.monotonic() < end:
            time.sleep(poll)
            h = self.health()
            window = int(h["window"])
            if window != last:
                last = window
                yield h

    def type_text(self, text: str) -> None:
        """Type a line into the machine as key presses, then Return."""
        self.command("basic", "type", quote(text))

    def screen_shot(self, which: str = "frame", fmt: str = "ppm") -> bytes:
        """The emulated frame or the composed display as PPM or PNG bytes."""
        return self.payload("screen", "shot", which, fmt)

    def screen_burst(self, count: int, fmt: str = "ppm",
                     which: str = "frame") -> list[tuple[int, bytes]]:
        """`count` copies from consecutive fields: (field, image) pairs."""
        images = []
        head = self.command("screen", "burst", str(count), which, fmt)
        for i in range(count):
            if not head.startswith("data "):
                raise CtlError(0, f"expected data, got {head}")
            body = self.exact(int(head.split()[1]))
            self.exact(1)
            images.append((int(fields(head)["field"]), body))
            if i + 1 < count:
                head = self.line()
        return images

    def log_get(self, lines: int = 40) -> str:
        """The last lines of the kernel's log."""
        return self.payload("log", "get", str(lines)).decode("latin-1")

    def log_last(self, clear: bool = False) -> str:
        """The crash record on the card; CtlError 7 when there is none."""
        return self.payload("log", "last", *(["clear"] if clear else [])).decode("latin-1")

    def screen_text(self) -> str:
        """The characters on the emulated screen, one line per row."""
        return self.payload("screen", "text").decode("latin-1")

    def menu_state(self) -> dict[str, object]:
        """The menu page on show: open, title, cursor, rows and each row.

        A row is (index, flags, label, value); flags are letters: s cursor,
        o on, d disabled, h heading, t toggle, r radio, m opens a page.
        """
        head = self.command("menu", "state")
        info = fields(head)
        size = int(head.split()[1])
        body = self.exact(size).decode("latin-1")
        self.exact(1)
        state: dict[str, object] = {"open": info["open"] == "1", "rows": []}
        if state["open"]:
            lines = body.split("\n")
            state["title"] = lines[0]
            state["cursor"] = int(info["cursor"])
            state["first"] = int(info["first"])
            state["count"] = int(info["rows"])
            for line in lines[1:]:
                if line:
                    i, flags, label, value = line.split("\t")
                    state["rows"].append((int(i), flags, label, value))  # type: ignore[union-attr]
        return state

    def config_get(self, key: str) -> str:
        """A setting from acorn.ini by name: KEY, or MODEL.KEY for a machine."""
        return self.payload("config", "get", key).decode("latin-1")

    def config_set(self, key: str, value: str) -> None:
        """Change a setting as the menu would. Machine, ROM and board changes
        wait for config_apply."""
        self.command("config", "set", key, quote(value))

    def config_apply(self) -> None:
        self.command("config", "apply")

    def config_save(self) -> None:
        self.command("config", "save")

    def config_load(self) -> None:
        self.command("config", "load")

    def config_defaults(self) -> None:
        self.command("config", "defaults")

    def config_list(self, prefix: str = "") -> dict[str, str]:
        args = ("config", "list", prefix) if prefix else ("config", "list")
        out = {}
        for line in self.payload(*args).decode("latin-1").split("\n"):
            if "=" in line:
                key, value = line.split("=", 1)
                out[key] = value
        return out

    def menu_open(self) -> None:
        self.command("menu", "open")

    def menu_close(self) -> None:
        self.command("menu", "close")

    def menu_key(self, *names: str) -> None:
        """Press menu keys by name: up down left right enter esc back delete
        pgup pgdn home end space, or one character. At most 8 a call."""
        self.command("menu", "key", *names)

    def wait_text(self, text: str, timeout_ms: int = 5000) -> None:
        """Block until text is on the screen; CtlError 14 on timeout."""
        self._wait(("text", quote(text), str(timeout_ms)), timeout_ms)

    def wait_pc(self, addr: int, timeout_ms: int = 5000) -> None:
        """Block until the program counter reads addr when sampled."""
        self._wait(("pc", f"{addr:04X}", str(timeout_ms)), timeout_ms)

    def wait_fields(self, count: int, timeout_ms: int = 5000) -> None:
        """Block until count more fields have run."""
        self._wait(("fields", str(count), str(timeout_ms)), timeout_ms)

    def wait_idle(self, timeout_ms: int = 5000) -> None:
        """Block until the typed keys have all been taken."""
        self._wait(("idle", str(timeout_ms)), timeout_ms)

    def _wait(self, words: tuple[str, ...], timeout_ms: int) -> None:
        old = self.sock.gettimeout()
        self.sock.settimeout(timeout_ms / 1000 + 5)
        try:
            self.command("wait", *words)
        finally:
            self.sock.settimeout(old)

    def regs(self) -> dict[str, int]:
        pc, a, x, y, s = self.command("regs").split()[:5]
        return {"pc": int(pc, 16), "a": int(a, 16), "x": int(x, 16),
                "y": int(y, 16), "s": int(s, 16)}

    def peek(self, address: str, length: int) -> bytes:
        return bytes.fromhex(self.command("peek", address, str(length)))

    def poke(self, address: str, data: bytes) -> None:
        self.command("poke", address, data.hex())

    def find(self, address: str, length: int, pattern: bytes) -> list[int]:
        """Addresses of up to 16 matches of pattern in length bytes."""
        words = self.command("find", address, str(length), pattern.hex()).split()
        return [int(w, 16) for w in words[2:]]

    def mem_save(self, address: str, length: int) -> bytes:
        """Read any length, in the 4 KB pieces `peek` allows."""
        base = int(address.rsplit(":", 1)[-1], 16)
        prefix = address[:len(address) - len(address.rsplit(":", 1)[-1])]
        out = bytearray()
        while len(out) < length:
            n = min(4096, length - len(out))
            out += self.peek(f"{prefix}{base + len(out):04X}", n)
        return bytes(out)

    def mem_load(self, address: str, data: bytes) -> None:
        """Write any length, in the 120 byte pieces `poke` allows."""
        base = int(address.rsplit(":", 1)[-1], 16)
        prefix = address[:len(address) - len(address.rsplit(":", 1)[-1])]
        for at in range(0, len(data), 120):
            self.poke(f"{prefix}{base + at:04X}", data[at:at + 120])

    def wait_stop(self, timeout: float = 30.0) -> str:
        """Wait for the machine to stop; returns the `! stopped` line."""
        while True:
            text = self.event(timeout)
            if text.startswith("! stopped"):
                return text

    # Card --------------------------------------------------------------

    def ls(self, path: str = "") -> list[tuple[str, int, bool]]:
        out: list[tuple[str, int, bool]] = []
        skip = 0
        while True:
            words = ["ls", path] if path else ["ls"]
            if skip:
                words = ["ls", path or '""', str(skip)]
            text = self.payload(*words).decode("latin-1")
            nxt = 0
            for row in text.splitlines():
                if row.startswith("# next="):
                    nxt = int(row[7:])
                elif row:
                    name, size, kind = row.split("\t")
                    out.append((name, int(size), kind == "d"))
            if not nxt:
                return out
            skip = nxt

    def get(self, remote: str, offset: int = 0,
            length: int | None = None) -> bytes:
        words = ["get", remote]
        if offset or length is not None:
            words.append(str(offset))
        if length is not None:
            words.append(str(length))
        return self.payload(*words)

    def put(self, remote: str, data: bytes) -> int:
        """Send a file; returns its CRC-32 after the card confirms it."""
        crc = zlib.crc32(data) & 0xFFFFFFFF
        reply = self.command("put", remote, str(len(data)), "%08X" % crc)
        if data:
            self.sock.sendall(data)
            reply = self._check(self.line())
        got = int(fields(reply)["crc"], 16)
        if got != crc:
            raise CtlError(10, "crc mismatch")
        return crc

    # BASIC -------------------------------------------------------------

    def basic_info(self) -> dict[str, str]:
        return fields(self.command("basic", "info"))

    def basic_get(self, lines: str | None = None, raw: bool = False) -> bytes:
        words = ["basic", "get"]
        if lines:
            words.append(lines)
        if raw:
            words.append("raw")
        return self.payload(*words)

    def basic_put(self, listing: bytes, force: bool = False, run: bool = False,
                  raw: bool = False) -> dict[str, str]:
        """Load a text listing as the program; returns the page, top and size."""
        words = ["basic", "put", str(len(listing))]
        for name, on in (("force", force), ("run", run), ("raw", raw)):
            if on:
                words.append(name)
        reply = self.command(*words)
        if reply == "ok go":
            self.sock.sendall(listing)
            reply = self._check(self.line())
        return fields(reply)

    # BASIC while the machine runs ---------------------------------------

    def pause_now(self, timeout_ms: int = 500) -> bool:
        """Pause and wait for the stop; false when it did not stop in time."""
        self.command("pause")
        return "state=paused" in self.command("wait", str(timeout_ms))

    def resume_quiet(self) -> None:
        """Resume; a machine that is already running is not an error."""
        try:
            self.command("resume")
        except CtlError as error:
            if error.code != 5:
                raise

    def basic_at_prompt(self, timeout: float = 3.0) -> bool:
        """Stop the machine at BASIC's input prompt, or return false.

        The prompt is a keyboard poll inside the MOS ROM: five stops, 30 ms
        apart, all at or above &C000 and within &800 bytes of each other. A
        program that is still running gets one ESC after a second. On success
        the machine is left paused.
        """
        deadline = time.monotonic() + timeout
        escaped = False
        while time.monotonic() < deadline:
            pcs = []
            for _ in range(5):
                if not self.pause_now():
                    break
                pcs.append(self.regs()["pc"])
                if len(pcs) < 5:
                    self.resume_quiet()
                    time.sleep(0.03)
            if len(pcs) == 5 and min(pcs) >= 0xC000 and max(pcs) - min(pcs) < 0x800:
                return True
            if not escaped and time.monotonic() > deadline - timeout + 1.0:
                escaped = True
                self.resume_quiet()
                self.command("key", "escape", "1")
                time.sleep(0.15)
                self.command("key", "escape", "0")
                time.sleep(0.3)
            else:
                self.resume_quiet()
                time.sleep(0.05)
        self.resume_quiet()
        return False

    def basic_holds_program(self) -> bool:
        """True when PAGE and TOP describe a program (it ends in &0D &FF).

        A game stuck in the same keyboard poll as the prompt fails this.
        """
        try:
            info = self.basic_info()
            page, top = int(info["page"], 16), int(info["top"], 16)
            return (page >= 0x400 and top >= page + 2
                    and self.peek(f"{page:X}", 1) == b"\x0d"
                    and self.peek(f"{top - 2:X}", 2) == b"\x0d\xff")
        except (CtlError, KeyError, ValueError):
            return False

    def basic_put_running(self, listing: bytes, run: bool = False,
                          raw: bool = False) -> dict[str, str]:
        """Load a listing while the machine runs: stop it at the prompt, put, resume."""
        was_paused = fields(self.command("status")).get("state") == "paused"
        if not was_paused and not self.basic_at_prompt():
            raise CtlError(14, "BASIC is not at its prompt")
        try:
            if not was_paused and not self.basic_holds_program():
                raise CtlError(14, "BASIC is not at its prompt")
            return self.basic_put(listing, run=run, raw=raw)
        finally:
            if not was_paused:
                self.resume_quiet()

    def basic_send(self, listing: bytes, run: bool = False,
                   timeout: float = 120.0) -> None:
        """Type a listing in line by line; works without a tokeniser."""
        deadline = time.monotonic() + timeout
        lines = listing.decode("latin-1").splitlines()
        if run:
            lines.append("RUN")
        for line in lines:
            while True:
                try:
                    self.command("basic", "line", quote(line))
                    break
                except CtlError as error:
                    if error.code != 6 or time.monotonic() > deadline:
                        raise
                    time.sleep(0.02)

    # Machine control ---------------------------------------------------

    def reset(self, kind: str = "break") -> None:
        """kind: break, power, ctrl or shift (SHIFT+BREAK boots the disc)."""
        self.command("reset", kind)

    def disc_insert(self, drive: int, path: str, read_only: bool = False,
                    boot: bool = False) -> None:
        """boot resets with SHIFT held after a drive 0 insert, as `boot`."""
        self.command("disc", "insert", str(drive), quote(path),
                     *(["ro"] if read_only else []),
                     *(["boot"] if boot else []))

    def boot(self) -> None:
        """Reset with SHIFT held so the disc in drive 0 boots."""
        self.command("boot")

    def disc_eject(self, drive: int) -> None:
        self.command("disc", "eject", str(drive))

    def disc_protect(self, drive: int, on: bool) -> None:
        self.command("disc", "protect", str(drive), "on" if on else "off")

    def tape_insert(self, path: str) -> None:
        self.command("tape", "insert", quote(path))

    def tape_eject(self) -> None:
        self.command("tape", "eject")

    def tape_rewind(self) -> None:
        self.command("tape", "rewind")

    def problems(self) -> str:
        """The start-up problems, one per line: level, source, code, file,
        line and text, separated by tabs. Empty when there are none."""
        head = self.command("problems")
        if head == "ok":
            return ""
        if not head.startswith("data "):
            raise CtlError(0, f"expected data, got {head}")
        body = self.exact(int(head.split()[1]))
        self.exact(1)
        return body.decode("latin-1") + "\n"

    def machine_info(self) -> dict[str, str]:
        text = self.payload("machine", "info").decode("latin-1")
        return dict(line.split("=", 1) for line in text.splitlines() if "=" in line)

    def crc(self, remote: str) -> int:
        return int(fields(self.command("crc", remote))["crc"], 16)


def quote(word: str) -> str:
    """A command word that may hold spaces."""
    if word and not any(c in word for c in ' \t"\\'):
        return word
    return '"' + word.replace("\\", "\\\\").replace('"', '\\"') + '"'


def connect(host: str, port: int = PORT, password: str | None = None,
            timeout: float = 30.0) -> Client:
    client = Client(host, port, timeout)
    try:
        if password is not None:
            client.login(password)
    except Exception:
        client.close()
        raise
    return client
