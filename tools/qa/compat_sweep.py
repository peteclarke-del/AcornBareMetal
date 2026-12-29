#!/usr/bin/env python3
"""Boot every disc, tape and ROM image in a folder and classify what happens.

Each image runs on the host harness (build/bbc-harness) for a fixed number of
fields. The harness prints a probe line for each interval: the field count, a
hash of the picture, the program counter, whether the CPU has jammed and the
screen text. The classes are

  picture_changing  the picture keeps changing at the end of the run
  error_text        the picture has stopped on an error message, which is
                    recorded; a picture still changing is never this class
  trap              the CPU jammed, or the 8271 was given a command it does not
                    carry out; the program counter and the command are recorded
  prompt            the machine is idle at a BASIC or filing system prompt
  waiting_for_key   a constant picture with the CPU in the operating system
                    ROM, which is where a program waits at OSRDCH
  hang              a constant picture with no error and no prompt, the CPU
                    running outside the operating system
  harness_error     the scenario did not run; the harness message is recorded

ROM images (--roms) boot in sideways slot 13 of a Model B, and *HELP must list
the ROM's title: class ok, or no_help_entry when it does not. Output is a CSV and
a Markdown table in --out, which must be outside the repository.

  compat_sweep.py --images DIR --out DIR [--roms DIR] [--fields N]
"""

from __future__ import annotations

import argparse
import csv
import json
import pathlib
import re
import subprocess
import sys
import tempfile

REPO_ROOT = pathlib.Path(__file__).resolve().parents[2]
HARNESS = REPO_ROOT / "build" / "bbc-harness"
INDEX = REPO_ROOT / "build" / "asset-index.json"

DISC_EXT = {".ssd", ".dsd", ".adf", ".adl"}
TAPE_EXT = {".uef", ".csw", ".wav"}
ROM_SIZES = {8192, 16384}
PROBES = 8

# Machine name -> (required assets, profile). ADFS discs need the Master.
MACHINES = {
    "modelb": ("modelb_mos_rom, basic2_rom, dnfs120_rom",
               "slots=15:basic2_rom,14:dnfs120_rom"),
    "bplus": ("bplus_system_rom, bplus_dfs_rom", "slots=14:bplus_dfs_rom"),
    "master128": ("master128_system_rom", ""),
}

ERROR_RE = re.compile(
    r"(Bad (?:program|command|key|name|string|call|DIM|MODE|address|filename|"
    r"drive|option)|No room|Disc (?:fault|error|changed)|Not found|File not found|"
    r"Can't|Escape|Mistake|No such|Type mismatch|Subscript|Syntax error|"
    r"Silly|Too many|Out of range|Locked|Data lost|Line space|Not listed|"
    r"No at line|Division by zero|Missing|Bad ROM)")
PROMPT_RE = re.compile(r"(?:^|\| )[>*$](?: |$)|[>*$] \|?\s*$")


def screen_class(probes: list[dict]) -> tuple[str, str]:
    """Class and detail from the probe lines of one run."""
    if not probes:
        return "harness_error", "no probe output"
    for p in probes:
        if p["jam"]:
            return "trap", f"CPU jam at PC={p['pc']}"
    last = probes[-1]
    if last["fdc"]:
        return "trap", (f"8271 command {last['fdc_cmd']} not carried out "
                        f"({last['fdc']} times), PC={last['pc']}")
    hashes = {p["hash"] for p in probes[-4:]}
    texts = {p["text"] for p in probes[-4:]}
    if len(hashes) > 2 or len(texts) > 1:
        return "picture_changing", last["text"]
    if ERROR_RE.search(last["text"]):
        return "error_text", last["text"]
    if PROMPT_RE.search(last["text"]):
        return "prompt", last["text"]
    if all(int(p["pc"], 16) >= 0xC000 for p in probes[-4:]):
        return "waiting_for_key", last["text"]
    return "hang", last["text"]


def judge(status: str, detail: str, probes: list[dict]) -> tuple[str, str]:
    """Class of one run. A CPU jam counts even if later steps could not run."""
    if status == "PASS" or any(p["jam"] for p in probes):
        return screen_class(probes)
    return "harness_error", detail


def parse_probes(stderr: str) -> list[dict]:
    out = []
    for line in stderr.splitlines():
        m = re.match(r"probe fields=(\d+) hash=(\w+) pc=(\w+) jam=(\d) "
                     r"fdc=(\d+):(\w+) text=(.*)", line)
        if m:
            out.append({"fields": int(m[1]), "hash": m[2], "pc": m[3],
                        "jam": m[4] == "1", "fdc": int(m[5]), "fdc_cmd": m[6],
                        "text": m[7]})
    return out


def dfs_catalogue(data: bytes) -> tuple[int, list[str]]:
    """Boot option and file names (DIR.NAME) of a DFS image, [] if not DFS."""
    if len(data) < 512:
        return 0, []
    count = data[0x105] // 8
    if count > 31:
        return 0, []
    names = []
    for i in range(count):
        e = data[8 + 8 * i: 16 + 8 * i]
        name = e[:7].decode("latin-1").rstrip(" \0")
        names.append(f"{chr(e[7] & 0x7F)}.{name}")
    return (data[0x106] >> 4) & 3, names


def quote(text: str) -> str:
    return text.replace("\\", "\\\\").replace('"', '\\"')


def boot_steps(image: pathlib.Path, machine: str) -> tuple[str, list[str]]:
    """The boot method and the scenario steps that start the image."""
    ext = image.suffix.lower()
    if ext in TAPE_EXT:
        return "tape", ['  insert tape sweep_image', "  reset cold",
                        '  run_fields 200', '  type "*TAPE"',
                        "  press RETURN", "  run_fields 20",
                        '  type "CHAIN \\"\\""', "  press RETURN"]
    steps = ["  insert floppy 0 sweep_image"]
    if ext in {".adf", ".adl"} or machine == "master128" and ext not in {".ssd", ".dsd"}:
        return "shift-break", steps + ["  boot"]
    opt, names = dfs_catalogue(image.read_bytes()[:512])
    if opt != 0 and any(n.upper().endswith(".!BOOT") for n in names):
        return "shift-break", steps + ["  boot"]
    runnable = [n for n in names if not n.upper().endswith(".!BOOT")]
    if not runnable:
        return "catalogue", steps + ["  reset cold", '  run_fields 200',
                                     '  type "*CAT"', "  press RETURN"]
    return "run", steps + ["  reset cold", '  run_fields 200',
                           f'  type "*RUN {quote(runnable[0])}"', "  press RETURN"]


def rom_title(data: bytes) -> str | None:
    """The title of a sideways ROM, None when the header is not valid."""
    if len(data) < 16 or data[7] >= len(data) - 4:
        return None
    if data[data[7] + 1: data[7] + 4] != b"(C)" or data[6] & 0x8F == 0:
        return None
    end = data.index(0, 9) if 0 in data[9:] else len(data)
    return data[9:end].decode("latin-1").strip() or None


def scenario(machine: str, steps: list[str], fields: int, extra_slot: bool) -> str:
    requires, profile = MACHINES[machine]
    requires += ", sweep_image"
    if extra_slot:
        profile += ("," if profile else "slots=") + "13:sweep_image"
    chunk = max(fields // PROBES, 1)
    body = "\n".join(steps)
    probes = "\n".join(f"  run_fields {chunk}\n  probe" for _ in range(PROBES))
    return (f"id: sweep.run\ntags: sweep\nmodel: {machine}\nrequires: {requires}\n"
            f"timeout_fields: {fields * 4 + 4000}\n"
            + (f"profile: {profile}\n" if profile else "")
            + f"run_in: host\n\nsteps:\n  reset cold\n{body}\n{probes}\n")


def run_scenario(text: str, assets: dict[str, str], work: pathlib.Path,
                 timeout: int) -> tuple[str, str, list[dict]]:
    scn = work / "sweep.scn"
    scn.write_text(text, encoding="utf-8")
    amap = work / "assets.txt"
    amap.write_text("".join(f"{k}={v}\n" for k, v in assets.items()), encoding="utf-8")
    try:
        proc = subprocess.run(
            [str(HARNESS), "--suite", "scenarios", "--scenario", str(scn),
             "--assets", str(amap)],
            capture_output=True, text=True, timeout=timeout, check=False)
    except subprocess.TimeoutExpired:
        return "ERROR", "harness timeout", []
    status, detail = "ERROR", proc.stdout[-200:]
    for line in proc.stdout.splitlines():
        if line.startswith("{"):
            rec = json.loads(line)
            status, detail = rec["status"], rec.get("detail", "")
    return status, detail, parse_probes(proc.stdout)


def base_assets() -> dict[str, str]:
    index = json.loads(INDEX.read_text(encoding="utf-8"))["assets"]
    out = {}
    for name, entry in index.items():
        path = pathlib.Path(entry["path"])
        if not path.is_absolute():
            path = REPO_ROOT / path
        if path.is_file():
            out[name] = str(path.resolve())
    return out


def sweep_images(root: pathlib.Path, machines: list[str] | None, fields: int,
                 assets: dict[str, str], work: pathlib.Path) -> list[dict]:
    rows = []
    for image in sorted(p for p in root.rglob("*") if p.suffix.lower() in DISC_EXT | TAPE_EXT):
        ext = image.suffix.lower()
        chosen = machines or (["master128"] if ext in {".adf", ".adl"} else ["modelb"])
        for machine in chosen:
            if ext in {".adf", ".adl"} and machine != "master128":
                continue
            how, steps = boot_steps(image, machine)
            run_fields = fields * 4 if ext in TAPE_EXT else fields
            text = scenario(machine, steps, run_fields, False)
            status, detail, probes = run_scenario(
                text, {**assets, "sweep_image": str(image)}, work, 600)
            cls, info = judge(status, detail, probes)
            rows.append({"image": str(image.relative_to(root)), "machine": machine,
                         "boot": how, "class": cls,
                         "pc": probes[-1]["pc"] if probes else "", "detail": info})
    return rows


def sweep_roms(root: pathlib.Path, fields: int, assets: dict[str, str],
               work: pathlib.Path) -> list[dict]:
    rows = []
    steps = ["  run_fields 200", "  probe", '  type "*HELP"', "  press RETURN",
             "  run_fields 30"]
    for rom in sorted(p for p in root.rglob("*") if p.suffix.lower() == ".rom"):
        data = rom.read_bytes()
        if len(data) not in ROM_SIZES:
            continue
        title = rom_title(data)
        if title is None:
            rows.append({"image": str(rom.relative_to(root)), "machine": "modelb",
                         "boot": "rom", "class": "no_header", "pc": "", "detail": ""})
            continue
        text = scenario("modelb", steps, fields, True)
        status, detail, probes = run_scenario(
            text, {**assets, "sweep_image": str(rom)}, work, 300)
        cls, info = judge(status, detail, probes)
        if cls != "harness_error":
            if cls in {"prompt", "picture_changing", "hang", "error_text"}:
                cls = "ok" if title.lower() in probes[-1]["text"].lower() else "no_help_entry"
            info = f"{title}: {info}" if cls != "trap" else info
        rows.append({"image": str(rom.relative_to(root)), "machine": "modelb",
                     "boot": "rom", "class": cls,
                     "pc": probes[-1]["pc"] if probes else "", "detail": info})
    return rows


def write_reports(rows: list[dict], out: pathlib.Path) -> None:
    out.mkdir(parents=True, exist_ok=True)
    cols = ["image", "machine", "boot", "class", "pc", "detail"]
    with open(out / "sweep.csv", "w", newline="", encoding="utf-8") as fh:
        writer = csv.DictWriter(fh, fieldnames=cols)
        writer.writeheader()
        writer.writerows(rows)
    counts: dict[str, int] = {}
    for r in rows:
        counts[r["class"]] = counts.get(r["class"], 0) + 1
    lines = ["# Compatibility sweep", "", f"{len(rows)} runs.", "",
             "The classes are read off the screen text and picture hashes, so "
             "they point at images to look at and are not verdicts: error_text "
             "and hang in particular can be a program working as designed, and "
             "`.mmb` containers are not swept.", "",
             "| Class | Runs |", "| --- | ---: |"]
    lines += [f"| {k} | {v} |" for k, v in sorted(counts.items())]
    lines += ["", "| " + " | ".join(cols) + " |", "| " + " | ".join("---" for _ in cols) + " |"]
    for r in rows:
        lines.append("| " + " | ".join(str(r[c]).replace("|", "/")[:120] for c in cols) + " |")
    (out / "sweep.md").write_text("\n".join(lines) + "\n", encoding="utf-8")


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--images", help="folder of disc and tape images")
    ap.add_argument("--roms", help="folder of sideways ROM images")
    ap.add_argument("--out", required=True, help="report folder, outside the repository")
    ap.add_argument("--fields", type=int, default=1500, help="fields per run")
    ap.add_argument("--machines", help="comma list of modelb, bplus, master128")
    args = ap.parse_args(argv)
    out = pathlib.Path(args.out).resolve()
    if REPO_ROOT in (out, *out.parents):
        print("error: --out must be outside the repository", file=sys.stderr)
        return 2
    if not (args.images or args.roms):
        print("error: give --images or --roms", file=sys.stderr)
        return 2
    if not HARNESS.is_file() or not INDEX.is_file():
        print("error: build/bbc-harness and build/asset-index.json are needed",
              file=sys.stderr)
        return 2
    machines = args.machines.split(",") if args.machines else None
    if machines and any(m not in MACHINES for m in machines):
        print("error: unknown machine", file=sys.stderr)
        return 2
    assets = base_assets()
    rows: list[dict] = []
    with tempfile.TemporaryDirectory(prefix="sweep-") as tmp:
        work = pathlib.Path(tmp)
        if args.images:
            rows += sweep_images(pathlib.Path(args.images), machines, args.fields,
                                 assets, work)
        if args.roms:
            rows += sweep_roms(pathlib.Path(args.roms), args.fields, assets, work)
    write_reports(rows, out)
    print(f"{len(rows)} runs; reports in {out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
