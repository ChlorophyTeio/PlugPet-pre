#!/usr/bin/env python3
"""批量把 GIF 动图拆帧并导出为 PNG。

输出规则
--------
**一个 GIF 一个同名子文件夹**，并保持输入目录的相对结构：

    <输出目录>/<相对目录>/<GIF文件名>/<prefix>_<N>.png
    <输出目录>/<相对目录>/<GIF文件名>/w<W>h<H>t<T>.txt

例如：

    anim_prj/gif/mmm.gif
      -> anim_prj/output/gif/mmm/mmm_0.png
      -> anim_prj/output/gif/mmm/mmm_1.png
      -> anim_prj/output/gif/mmm/w240h135t100.txt
      ...

每个输出文件夹还会写一个 `w<宽>h<高>t<帧间隔>.txt`，内容为：

    w=240
    h=135
    t=100

t 取导出帧的 GIF 帧间隔（ms）；间隔不一致时取平均值四舍五入；GIF 未提供
间隔时默认 100ms。文件可直接对应 config.txt 的 w/h/t。

prefix 默认取 GIF 文件名（不含扩展名），可用 --prefix 覆盖；N 默认从 0 开始、
不补零，可用 --start / --pad 调整。

透明 GIF 会导出为 RGBA PNG（保留透明通道），后续用 utils/img2esp.py 转
.espimg 时会自动合成到黑底。

使用
----
    .venv\\Scripts\\python.exe utils\\gif2img.py anim_prj\\gif anim_prj\\output\\gif

    # 只导出第 2~5 帧，文件名补零到 3 位，并清掉旧帧
    .venv\\Scripts\\python.exe utils\\gif2img.py anim_prj\\gif anim_prj\\output\\gif \\
        --start 2 --limit 4 --pad 3 --clean

依赖：Pillow（已安装在项目 .venv；新环境执行 pip install pillow）。
"""

from __future__ import annotations

import argparse
import os
import re
import sys
from pathlib import Path

try:
    from PIL import Image
except ImportError:  # pragma: no cover - 仅在缺依赖时触发
    sys.exit(
        "缺少 Pillow。请使用项目虚拟环境并安装依赖：\n"
        "  .venv\\Scripts\\python.exe -m pip install pillow"
    )


GIF_EXTS = {".gif"}
OUTPUT_EXT = ".png"
META_PATTERN = re.compile(r"^w\d+h\d+t\d+\.txt$", re.IGNORECASE)
DEFAULT_INTERVAL_MS = 100


def parse_resize(value: str) -> tuple[int, int]:
    try:
        w_str, h_str = value.lower().split("x", 1)
        w, h = int(w_str), int(h_str)
    except (ValueError, AttributeError):
        raise argparse.ArgumentTypeError("--resize 需要 WxH 格式，例如 240x240")
    if w <= 0 or h <= 0:
        raise argparse.ArgumentTypeError("--resize 宽高必须大于 0")
    return w, h


def iter_gifs(src: Path, dst: Path):
    """递归扫描 GIF，跳过输出目录，返回 (gif 路径, 相对路径)。"""
    dst_resolved = dst.resolve()
    for root, dirs, files in os.walk(src):
        root_path = Path(root)
        dirs[:] = sorted(
            d for d in dirs if (root_path / d).resolve() != dst_resolved
        )
        for name in sorted(files):
            path = root_path / name
            if path.suffix.lower() in GIF_EXTS:
                yield path, path.relative_to(src)


def frame_name(prefix: str, index: int, pad: int) -> str:
    number = str(index)
    if pad > 0:
        number = number.zfill(pad)
    return f"{prefix}_{number}{OUTPUT_EXT}"


def pick_interval(durations) -> int:
    """把逐帧 GIF 间隔归并成一个 t：有值则取平均并四舍五入。"""
    valid = [d for d in durations if isinstance(d, (int, float)) and d > 0]
    if not valid:
        return DEFAULT_INTERVAL_MS
    return int(sum(valid) / len(valid) + 0.5)


def write_meta(out_dir: Path, w: int, h: int, t: int) -> Path:
    """写 w<W>h<H>t<T>.txt，内容可直接对应 config.txt 的 w/h/t。"""
    path = out_dir / f"w{w}h{h}t{t}.txt"
    path.write_text(f"w={w}\nh={h}\nt={t}\n", encoding="utf-8")
    return path


def export_gif(
    gif_path: Path,
    out_dir: Path,
    prefix: str,
    start: int,
    limit: int | None,
    pad: int,
    resize: tuple[int, int] | None,
    clean: bool,
    verbose: bool,
) -> int:
    with Image.open(gif_path) as im:
        total = getattr(im, "n_frames", 1)
        if limit is not None:
            count = max(0, min(limit, total - start))
        else:
            count = max(0, total - start)
        if count == 0:
            raise ValueError(
                f"帧范围为空（total={total}, start={start}, limit={limit}）"
            )

        out_dir.mkdir(parents=True, exist_ok=True)

        if clean:
            # 兼容旧命名 <prefix>_arc<N>.png 与新命名 <prefix>_<N>.png；
            # 同时清掉旧的 w<W>h<H>t<T>.txt，避免尺寸/间隔变化后残留
            pattern = re.compile(
                rf"^{re.escape(prefix)}_(?:arc)?\d+{re.escape(OUTPUT_EXT)}$",
                re.IGNORECASE,
            )
            for old in out_dir.iterdir():
                if old.is_file() and (pattern.match(old.name) or
                                      META_PATTERN.match(old.name)):
                    old.unlink()

        written = 0
        durations = []
        frame = None
        for out_index in range(count):
            im.seek(start + out_index)
            durations.append(im.info.get("duration"))
            # 转 RGBA：透明背景保留 alpha，P 模式调色板也会被正确展开
            frame = im.convert("RGBA")
            if resize is not None:
                frame = frame.resize(resize, Image.Resampling.LANCZOS)

            out_path = out_dir / frame_name(prefix, out_index, pad)
            frame.save(out_path, format="PNG")
            written += 1
            if verbose:
                w, h = frame.size
                print(
                    f"ok     {gif_path.name}[{start + out_index}] -> "
                    f"{out_path}  ({w}x{h})"
                )

        # 导出帧的尺寸/平均间隔 -> w<W>h<H>t<T>.txt
        w, h = frame.size if frame is not None else im.size
        t = pick_interval(durations)
        meta_path = write_meta(out_dir, w, h, t)
        if verbose:
            print(f"meta   {meta_path}  (w={w} h={h} t={t})")

    return written


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="批量把 GIF 动图拆帧导出为 PNG（保持相对目录结构）",
    )
    parser.add_argument("input_dir", type=Path, help="输入目录（递归扫描 .gif）")
    parser.add_argument("output_dir", type=Path, help="输出目录")
    parser.add_argument(
        "--prefix",
        default=None,
        help="帧文件名前缀（默认取 GIF 文件名），输出为 <prefix>_<N>.png",
    )
    parser.add_argument(
        "--start",
        type=int,
        default=0,
        help="从第几帧开始导出（0 起，默认 0）",
    )
    parser.add_argument(
        "--limit",
        type=int,
        default=None,
        help="最多导出多少帧（默认全部）",
    )
    parser.add_argument(
        "--pad",
        type=int,
        default=0,
        help="帧号补零位数（默认 0，即不补零）",
    )
    parser.add_argument(
        "--resize",
        type=parse_resize,
        default=None,
        metavar="WxH",
        help="统一缩放帧尺寸（拉伸，例如 240x240）；默认保持原尺寸",
    )
    parser.add_argument(
        "--clean",
        action="store_true",
        help="导出前删除同前缀旧帧（<prefix>_<N>.png，兼容旧的 <prefix>_arc<N>.png）",
    )
    parser.add_argument(
        "-q", "--quiet",
        action="store_true",
        help="只打印错误和最终统计",
    )
    args = parser.parse_args(argv)

    src = args.input_dir.resolve()
    dst = args.output_dir.resolve()
    if not src.is_dir():
        parser.error(f"输入目录不存在或不是目录：{src}")
    if args.start < 0:
        parser.error("--start 不能为负数")
    if args.limit is not None and args.limit < 0:
        parser.error("--limit 不能为负数")
    if args.pad < 0:
        parser.error("--pad 不能为负数")

    verbose = not args.quiet
    gifs = 0
    frames = 0
    errors = 0

    for gif_path, rel in iter_gifs(src, dst):
        gifs += 1
        prefix = args.prefix if args.prefix else gif_path.stem
        # 一个 GIF 一个同名子文件夹（保持相对目录结构）
        out_dir = dst / rel.with_suffix("")
        try:
            written = export_gif(
                gif_path,
                out_dir,
                prefix,
                args.start,
                args.limit,
                args.pad,
                args.resize,
                args.clean,
                verbose,
            )
        except Exception as exc:  # 单个 GIF 失败不影响其它文件
            errors += 1
            print(f"error  {rel}: {exc}", file=sys.stderr)
            continue
        frames += written

    print(
        f"\n完成：gifs={gifs} frames={frames} errors={errors}\n"
        f"输入：{src}\n输出：{dst}"
    )
    return 1 if errors else 0


if __name__ == "__main__":
    raise SystemExit(main())
