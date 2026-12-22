#!/usr/bin/env python3
"""Host orchestrator for the C17 proof and test runner.

This script only launches the C runner, reads its JSONL output and writes a
JSON report. Emulation, timing, pass/fail decisions and asset checks stay in C.
"""

from __future__ import annotations

import argparse
import datetime as _dt
import json
import os
import pathlib
import platform
import subprocess
import sys


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--suite", default="phase0", help="suite name")
    parser.add_argument("--binary", default="build/bbc-harness",
                        help="C runner binary")
    parser.add_argument("--report", default=None,
                        help="JSON report path "
                             "(default: build/<suite>-host.json)")
    parser.add_argument("--jsonl", default=None,
                        help="JSONL path (default: report path with .jsonl)")
    parser.add_argument("--scenario", action="append", default=[],
                        metavar="FILE",
                        help="scenario file to load (repeatable; implies the "
                             "scenarios suite)")
    parser.add_argument("--scenario-root", default="test/scenarios",
                        help="folder searched for *.scn when no --scenario "
                             "is given")
    parser.add_argument("--asset-index", default=None,
                        help="asset index JSON "
                             "(default: build/asset-index.json if present)")
    parser.add_argument("--asset-root", default=None,
                        help="folder used to resolve relative paths in the "
                             "asset index (default: $BBC_TEST_ASSETS or .)")
    return parser.parse_args()


def discover_scenarios(args: argparse.Namespace) -> list[pathlib.Path]:
    if args.scenario:
        paths = [pathlib.Path(item) for item in args.scenario]
        missing = [path for path in paths if not path.is_file()]
        if missing:
            raise SystemExit(f"error: scenario not found: {missing[0]}")
        return paths

    root = pathlib.Path(args.scenario_root)
    if not root.is_dir():
        raise SystemExit(f"error: scenario folder not found: {root}")
    paths = sorted(root.rglob("*.scn"))
    if not paths:
        raise SystemExit(f"error: no scenario files under: {root}")
    return paths


def resolve_assets(
    args: argparse.Namespace,
) -> dict[str, tuple[str, int | None, str | None]]:
    """Return existing assets with resolved path, size and expected SHA-256."""
    env_root = os.environ.get("BBC_TEST_ASSETS")
    asset_root = (args.asset_root if args.asset_root is not None
                  else (env_root or "."))
    if args.asset_index:
        index_path = pathlib.Path(args.asset_index)
    elif env_root and (pathlib.Path(env_root) / "index.json").is_file():
        index_path = pathlib.Path(env_root) / "index.json"
    else:
        index_path = pathlib.Path("build/asset-index.json")
    if not index_path.is_file():
        if args.asset_index:
            raise SystemExit(f"error: asset index not found: {index_path}")
        return {}

    try:
        index = json.loads(index_path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as exc:
        raise SystemExit(f"error: cannot read asset index {index_path}: {exc}")
    assets = index.get("assets")
    if not isinstance(assets, dict):
        raise SystemExit(f"error: bad asset index: {index_path}")

    root = pathlib.Path(asset_root)
    available: dict[str, tuple[str, int | None, str | None]] = {}
    for name, entry in assets.items():
        size: int | None = None
        sha256: str | None = None
        if isinstance(entry, dict):
            rel = entry.get("path")
            size = entry.get("size")
            sha256 = entry.get("sha256")
            if size is not None and (
                    isinstance(size, bool) or not isinstance(size, int)
                    or size < 0):
                raise SystemExit(
                    f"error: bad size for asset {name!r} in {index_path}"
                )
            if sha256 is not None:
                if (not isinstance(sha256, str) or len(sha256) != 64
                        or any(ch not in "0123456789abcdefABCDEF"
                               for ch in sha256)):
                    raise SystemExit(
                        f"error: bad sha256 for asset {name!r} in {index_path}"
                    )
                sha256 = sha256.lower()
        else:
            rel = entry
        if not isinstance(rel, str) or not rel:
            continue
        path = pathlib.Path(rel)
        if not path.is_absolute():
            path = root / path
        if path.is_file():
            available[name] = (str(path.resolve()), size, sha256)
    return available


def write_asset_map(
    path: pathlib.Path,
    assets: dict[str, tuple[str, int | None, str | None]],
) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    lines = []
    for name in sorted(assets):
        resolved, size, sha256 = assets[name]
        fields = [resolved]
        if size is not None:
            fields.append(f"size={size}")
        if sha256 is not None:
            fields.append(f"sha256={sha256}")
        lines.append(f"{name}=" + "\t".join(fields) + "\n")
    path.write_text("".join(lines), encoding="utf-8")


def main() -> int:
    args = parse_args()
    scenario_mode = args.suite == "scenarios" or bool(args.scenario)
    effective_suite = "scenarios" if scenario_mode else args.suite
    binary = pathlib.Path(args.binary)
    report_path = (pathlib.Path(args.report) if args.report
                   else pathlib.Path(f"build/{effective_suite}-host.json"))
    jsonl_path = (pathlib.Path(args.jsonl) if args.jsonl
                  else report_path.with_suffix(".jsonl"))

    if not binary.exists():
        print(f"error: runner binary not found: {binary}", file=sys.stderr)
        return 2

    command = [str(binary), "--suite", effective_suite,
               "--report", str(jsonl_path)]
    assets_file: pathlib.Path | None = None
    if scenario_mode:
        scenario_paths = discover_scenarios(args)
        assets = resolve_assets(args)
        assets_file = report_path.with_suffix(".assets.txt")
        write_asset_map(assets_file, assets)
        command += ["--assets", str(assets_file)]
        for path in scenario_paths:
            command += ["--scenario", str(path)]

    report_path.parent.mkdir(parents=True, exist_ok=True)
    proc = subprocess.run(
        command,
        text=True,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        check=False,
    )

    results = []
    if jsonl_path.exists():
        for line in jsonl_path.read_text(encoding="utf-8").splitlines():
            line = line.strip()
            if not line:
                continue
            try:
                results.append(json.loads(line))
            except json.JSONDecodeError as exc:
                print(f"error: bad JSONL line from runner: {exc}",
                      file=sys.stderr)
                return 2

    counts = {"PASS": 0, "FAIL": 0, "NOT RUN": 0, "ERROR": 0}
    for item in results:
        status = item.get("status", "ERROR")
        counts[status] = counts.get(status, 0) + 1

    if counts["FAIL"] or counts["ERROR"]:
        suite_status = "FAIL"
    elif counts["NOT RUN"]:
        suite_status = "INCOMPLETE"
    else:
        suite_status = "PASS"

    summary = {
        "suite": effective_suite,
        "target": results[0].get("target", "unknown") if results else "unknown",
        "total": len(results),
        "pass": counts["PASS"],
        "fail": counts["FAIL"],
        "not_run": counts["NOT RUN"],
        "error": counts["ERROR"],
        "status": suite_status,
    }
    runner = {
        "binary": str(binary),
        "returncode": proc.returncode,
        "stderr": proc.stderr,
    }
    if assets_file is not None:
        runner["assets_file"] = str(assets_file)
    report = {
        "schema": 1,
        "generated_utc": _dt.datetime.now(_dt.timezone.utc).isoformat(),
        "host": {
            "system": platform.system(),
            "release": platform.release(),
            "machine": platform.machine(),
            "python": platform.python_version(),
        },
        "runner": runner,
        "summary": summary,
        "results": results,
    }
    report_path.write_text(json.dumps(report, indent=2) + "\n",
                           encoding="utf-8")

    print(f"suite={effective_suite} target={summary['target']} "
          f"total={summary['total']} pass={summary['pass']} "
          f"fail={summary['fail']} not_run={summary['not_run']} "
          f"error={summary['error']} status={suite_status}")
    for item in results:
        status = item.get("status")
        if status in ("FAIL", "ERROR") or (scenario_mode and
                                           status == "NOT RUN"):
            print(f"  {item.get('id')}: {status}: {item.get('detail')}")
    print(f"report: {report_path}")
    print(f"jsonl:  {jsonl_path}")

    if proc.stderr:
        print(proc.stderr, file=sys.stderr, end="")

    return 0 if proc.returncode == 0 else 1


if __name__ == "__main__":
    raise SystemExit(main())
