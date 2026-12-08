#!/usr/bin/env python3
"""Slice a sprite sheet into PNG frames and a w/h/t txt file.

Usage:
    .venv\\Scripts\\python.exe utils\\sprite2img.py <image> <out_dir> \
        <prefix> --frame 64x64 --interval 100 [--count N] [-q]

The sheet is sliced row-major.  frame_w/frame_h default to the whole image
(one frame).  If --count is omitted, all complete cells are exported.
"""
from __future__ import annotations

import argparse
import sys
from pathlib import Path

try:
    from PIL import Image
except ImportError:  # pragma: no cover
    sys.exit("Pillow is required. Use the project .venv (pip install pillow).")


def parse_size(text: str) -> tuple[int, int]:
    try:
        w, h = text.lower().split("x", 1)
        return int(w), int(h)
    except Exception as exc:  # noqa: BLE001
        raise argparse.ArgumentTypeError("use WxH, e.g. 64x64") from exc


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("image", type=Path)
    parser.add_argument("out_dir", type=Path)
    parser.add_argument("prefix")
    parser.add_argument("--frame", type=parse_size, default=None,
                        help="frame size WxH; default whole image")
    parser.add_argument("--interval", type=int, default=100,
                        help="frame interval ms (default 100)")
    parser.add_argument("--count", type=int, default=0,
                        help="max frames, 0 = all")
    parser.add_argument("-q", "--quiet", action="store_true")
    args = parser.parse_args(argv)

    src = args.image
    if not src.is_file():
        parser.error(f"image not found: {src}")
    out_dir = args.out_dir
    out_dir.mkdir(parents=True, exist_ok=True)

    im = Image.open(src).convert("RGBA")
    iw, ih = im.size
    fw, fh = args.frame if args.frame else (iw, ih)
    if fw <= 0 or fh <= 0:
        parser.error("frame size must be positive")
    cols = max(1, iw // fw)
    rows = max(1, ih // fh)
    total = cols * rows
    if args.count > 0:
        total = min(total, args.count)

    made = 0
    for r in range(rows):
        for c in range(cols):
            if made >= total:
                break
            box = (c * fw, r * fh, c * fw + fw, r * fh + fh)
            frame = im.crop(box)
            path = out_dir / f"{args.prefix}_{made}.png"
            frame.save(path)
            made += 1
        if made >= total:
            break

    txt = out_dir / f"w{fw}h{fh}t{max(1, args.interval)}.txt"
    txt.write_text(
        f"w={fw}\nh={fh}\nt={max(1, args.interval)}\n", encoding="utf-8"
    )
    if not args.quiet:
        print(f"slice {src} -> {out_dir}: {made} frame(s) {fw}x{fh}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
