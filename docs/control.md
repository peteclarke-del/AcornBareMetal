# Control port

A text protocol on TCP port 6500 for looking inside the running machine and
driving it: registers, memory, breakpoints, watchpoints, stepping and a
disassembler. It shares the network with the remote display, so it follows
the same link rules (see `network.md`). It is off by default.

## Switching it on

In `config/acorn.ini`:

```ini
control = on
control_password = at-least-8-characters
```

| Key | Meaning |
| --- | --- |
| `control` | `on` opens the port once the network is up. |
| `control_password` | At least 8 characters, stored in clear like the VNC one. |
| `control_open` | `on` accepts clients with no password. The serial log warns about it. |
| `control_firmware` | `on` lets clients touch firmware files on the card. |
| `control_log` | `on` writes connects and stops to `log/control.log`. |

The Display and remote page of the F11 menu has a Control port switch and a
line saying what the port is doing. Without a password (and without
`control_open`) the port stays shut and the line reads `control: set a
password`. The password is set in `acorn.ini` only.

Anyone who logs in can read all emulated memory and stop the machine. The
traffic is not encrypted, so use it on a network you trust. The password never
crosses the network: `hello` returns a random nonce and `auth` sends
HMAC-SHA256 of the nonce keyed with the password. Five failed logins from one
address close the connection and refuse that address for a minute. An
unauthenticated connection has five seconds to log in.

## Protocol

One command per line, up to 255 bytes; replies are one line unless noted.
`ok ...` and `err N text` answer commands. Lines starting `! ` are events,
sent only after `events on`: `! stopped reason=R pc=PPPP ...` and
`! resumed`. A payload reply is `data N`, N raw bytes, then a newline.

Before login only `hello`, `auth`, `ping` and `quit` work. The Elkulator test
channel commands keep their replies (`regs`, `peek`, `poke`, `key`, `shot`,
`watch`, `watched`).

| Command | What it does |
| --- | --- |
| `hello`, `version` | Name, protocol, machine, CPU and capabilities as `key=value`. |
| `auth HEX` | Log in. |
| `status` | State (`running` or `paused`), PC, field count. |
| `regs [full]`, `reg NAME VALUE` | Read the registers; write A X Y S P PC while stopped. |
| `peek`, `poke` | Memory by space: `ram:`, `shadow:`, `andy:`, `hazel:`, `mos:`, `io:` (read only, no side effects), `romN:`, `@N:` (sideways slot N). |
| `pause`, `resume`, `step [N]`, `stepover`, `stepout`, `run`, `wait [MS]` | Run control. |
| `bp add\|del\|list\|enable\|disable` | Breakpoints with ids, hit counts and conditions. |
| `watch add\|del\|list\|clear` | Stopping watchpoints on reads or writes. |
| `eval EXPR`, `dis ADDR [N]` | Evaluate a condition expression; disassemble. |

Conditions use `A X Y S PC P`, `@ADDR`, numbers (bare digits are hex, `#` is
decimal), `== != < > <= >=`, `& | ^ + -`, `&& ||` and parentheses.

While the machine is stopped the picture stays as it was, the sound is silent,
and the menu and the remote display keep working. Switching the control port
off, or changing the machine, clears all breakpoints and releases a stopped
machine.

## Cost

With nothing armed the machine runs the same loop as without the port. The
port itself is a few scheduler tasks that sleep until a client sends
something.
