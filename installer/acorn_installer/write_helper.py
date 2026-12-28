"""The one program that runs as root: write a built image to an SD card.

Started by pkexec with --image, --device, --progress-json, --size and
--model. Every check on the device is make_card's write_device (whole disk,
removable or MMC, not mounted, not the running system, opened exclusively,
read back and compared by SHA-256). This file only checks the image and its
caller.
"""

from __future__ import annotations

import argparse
import os
import pathlib
import stat
import sys

TOOLS = pathlib.Path(__file__).resolve().parent.parent.parent / "tools"
sys.path.insert(0, str(TOOLS))

import make_card  # noqa: E402


def parse(argv: list[str]) -> argparse.Namespace:
    p = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    p.add_argument("--image", type=pathlib.Path, required=True)
    p.add_argument("--device", required=True)
    p.add_argument("--size", type=int, help="size in bytes the person confirmed")
    p.add_argument("--model", help="model the person confirmed")
    p.add_argument("--progress-json", action="store_true")
    return p.parse_args(argv)


def open_image(path: pathlib.Path, owner: int | None) -> int:
    """Open the image without following a link, and only when it is a
    regular file belonging to the person who asked, so that root cannot be
    used to copy somebody else's file onto a card."""
    try:
        fd = os.open(path, os.O_RDONLY | os.O_NOFOLLOW)
    except OSError as exc:
        raise make_card.CardError(f"{path}: {exc.strerror}") from exc
    info = os.fstat(fd)
    if not stat.S_ISREG(info.st_mode):
        os.close(fd)
        raise make_card.CardError(f"{path}: not a regular file")
    if owner is not None and info.st_uid != owner:
        os.close(fd)
        raise make_card.CardError(f"{path}: not your file")
    return fd


def confirmed(args: argparse.Namespace) -> None:
    """Refuse a disk other than the one the person confirmed, which can
    happen when the card is swapped while the image is being built."""
    if args.size is None and args.model is None:
        return
    _, node = make_card.find_device(args.device, False)
    model = (node.get("model") or "").strip() or "unknown model"
    if args.size is not None and int(node.get("size") or 0) != args.size:
        raise make_card.CardError(
            f"{args.device} is not the disk that was confirmed (size differs)")
    if args.model is not None and model != args.model:
        raise make_card.CardError(
            f"{args.device} is not the disk that was confirmed (model differs)")


def main(argv: list[str] | None = None, *, require_root: bool = True) -> int:
    args = parse(sys.argv[1:] if argv is None else argv)
    make_card.PROGRESS_JSON = args.progress_json
    try:
        if require_root and os.geteuid() != 0:
            raise make_card.CardError("this helper is run by pkexec")
        owner = os.environ.get("PKEXEC_UID")
        confirmed(args)
        fd = open_image(args.image, int(owner) if owner else None)
        try:
            # The descriptor is what was checked; the path under /proc is
            # that same file, whatever happens to the name afterwards.
            make_card.write_device(
                pathlib.Path(f"/proc/self/fd/{fd}"), args.device,
                yes=True, force_large=False)
        finally:
            os.close(fd)
    except make_card.CardError as exc:
        print(f"error: {exc}", file=sys.stderr)
        return 2
    return 0


if __name__ == "__main__":
    sys.exit(main())
