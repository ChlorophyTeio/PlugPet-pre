#!/usr/bin/env python3
"""批量把图片转换为 ESP32 可直接动态加载的 .espimg 文件。

用途
----
ESP32 端从 SD 卡 / LittleFS / SPIFFS 按需 fopen 读取单帧图片，不需要把图片
编译进固件。输出保持输入目录的相对结构，例如：

    anim_prj/test/neco_arc0.png  ->  anim_prj/output/test/neco_arc0.espimg

文件格式（小端字段，固定 32 字节头 + 像素数据）
------------------------------------------------
偏移  长度  字段
0     4    magic = b"ESPI"
4     1    version = 1
5     1    pixel_format = 0 (RGB565) / 1 (RGB565 + alpha8)
6     1    endianness: 1 = 大端/高字节在前（ST7789 原生，默认）；0 = 小端
7     1    flags, 保留 = 0
8     2    width  (uint16, 小端)
10    2    height (uint16, 小端)
12    4    data_size (uint32, 小端) = width * height * (2 或 3)
16    4    crc32 (uint32, 小端)，对像素数据计算
20    12   保留，填 0

像素数据：
  format=0：每像素 2 字节 RGB565。
  format=1：每像素 3 字节 = RGB565（2B）+ alpha（1B），对应 LVGL
            LV_IMG_CF_TRUE_COLOR_ALPHA；alpha=0 完全透明。
RGB565 默认大端（R5G6B5 高字节在前），和本项目 ST7789 刷屏时的 lcd_color()
结果一致；若固件希望按 CPU 小端处理，转换时加 --endian le。

透明通道（--alpha）：
  auto（默认）  源图带 alpha 就导出 format=1，否则 format=0
  on            强制输出 alpha（无 alpha 的源图 alpha=255）
  off           旧行为：透明区域合成到黑底，导出 format=0

使用
----
    .venv\\Scripts\\python.exe utils\\img2esp.py <输入目录> <输出目录> [选项]

示例：
    # 扫描 anim_prj 下所有图片，按相同相对路径导出到 anim_prj/output
    # （auto：PNG 带 alpha 就导出 RGB565+alpha）
    .venv\\Scripts\\python.exe utils\\img2esp.py anim_prj anim_prj/output

    # 强制导出 alpha / 旧行为（透明合成黑底）
    .venv\\Scripts\\python.exe utils\\img2esp.py in out --alpha on
    .venv\\Scripts\\python.exe utils\\img2esp.py in out --alpha off

    # 统一缩放到 240x240（拉伸），小端输出
    .venv\\Scripts\\python.exe utils\\img2esp.py anim_prj anim_prj/output --resize 240x240 --endian le

依赖：Pillow（已安装在项目 .venv；新环境执行 pip install pillow）。
"""

from __future__ import annotations

import argparse
import os
import struct
import sys
import zlib
from pathlib import Path

try:
    from PIL import Image
except ImportError:  # pragma: no cover - 仅在缺依赖时触发
    sys.exit(
        "缺少 Pillow。请使用项目虚拟环境并安装依赖：\n"
        "  .venv\\Scripts\\python.exe -m pip install pillow"
    )


IMAGE_EXTS = {
    ".png", ".jpg", ".jpeg", ".bmp", ".gif", ".webp", ".tif", ".tiff",
}

MAGIC = b"ESPI"
VERSION = 1
PIXEL_FORMAT_RGB565 = 0
PIXEL_FORMAT_RGB565_ALPHA = 1
HEADER_SIZE = 32
OUTPUT_EXT = ".espimg"

# < magic, version, pixel_format, endianness, flags, width, height,
#   data_size, crc32, 12 bytes reserved
HEADER_STRUCT = struct.Struct("<4sBBBBHHII12x")


def parse_resize(value: str) -> tuple[int, int]:
    try:
        w_str, h_str = value.lower().split("x", 1)
        w, h = int(w_str), int(h_str)
    except (ValueError, AttributeError):
        raise argparse.ArgumentTypeError("--resize 需要 WxH 格式，例如 240x240")
    if w <= 0 or h <= 0 or w > 65535 or h > 65535:
        raise argparse.ArgumentTypeError("--resize 宽高必须在 1..65535 之间")
    return w, h


def image_has_alpha(im) -> bool:
    return im.mode in ("RGBA", "LA") or (
        im.mode == "P" and "transparency" in im.info
    )


def load_image(path: Path, alpha_mode: str):
    """读取图片，返回 (图像, 是否导出 alpha)。

    alpha_mode: auto = 源图有 alpha 就保留；on = 强制 RGBA；off = 合成黑底。
    """
    with Image.open(path) as im:
        if getattr(im, "n_frames", 1) > 1:
            im.seek(0)  # 动图只取第一帧
        src_alpha = image_has_alpha(im)
        want_alpha = alpha_mode == "on" or (alpha_mode == "auto" and src_alpha)
        if want_alpha:
            return im.convert("RGBA"), True
        if src_alpha:
            rgba = im.convert("RGBA")
            background = Image.new("RGBA", rgba.size, (0, 0, 0, 255))
            return Image.alpha_composite(background, rgba).convert("RGB"), False
        return im.convert("RGB"), False


def to_pixels(im, big_endian: bool, with_alpha: bool) -> bytes:
    width, height = im.size
    bpp = 3 if with_alpha else 2
    out = bytearray(width * height * bpp)
    j = 0
    if with_alpha:
        rgba = im.tobytes("raw", "RGBA")
        for i in range(0, len(rgba), 4):
            r, g, b, a = rgba[i], rgba[i + 1], rgba[i + 2], rgba[i + 3]
            value = ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)
            if big_endian:
                out[j] = value >> 8
                out[j + 1] = value & 0xFF
            else:
                out[j] = value & 0xFF
                out[j + 1] = value >> 8
            out[j + 2] = a
            j += 3
    else:
        rgb = im.tobytes("raw", "RGB")
        for i in range(0, len(rgb), 3):
            r = rgb[i]
            g = rgb[i + 1]
            b = rgb[i + 2]
            value = ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)
            if big_endian:
                out[j] = value >> 8
                out[j + 1] = value & 0xFF
            else:
                out[j] = value & 0xFF
                out[j + 1] = value >> 8
            j += 2
    return bytes(out)


def build_espimg(im, big_endian: bool, with_alpha: bool) -> bytes:
    width, height = im.size
    pixels = to_pixels(im, big_endian, with_alpha)
    header = HEADER_STRUCT.pack(
        MAGIC,
        VERSION,
        PIXEL_FORMAT_RGB565_ALPHA if with_alpha else PIXEL_FORMAT_RGB565,
        1 if big_endian else 0,
        0,
        width,
        height,
        len(pixels),
        zlib.crc32(pixels) & 0xFFFFFFFF,
    )
    assert len(header) == HEADER_SIZE
    return header + pixels


def iter_images(src: Path, dst: Path):
    """递归遍历 src，跳过输出目录本身，返回 (源文件, 相对路径)。"""
    dst_resolved = dst.resolve()
    for root, dirs, files in os.walk(src):
        root_path = Path(root)
        # 输出目录若在输入目录内部，必须跳过，避免重复扫描/自我覆盖
        dirs[:] = sorted(
            d for d in dirs if (root_path / d).resolve() != dst_resolved
        )
        for name in sorted(files):
            path = root_path / name
            if path.suffix.lower() in IMAGE_EXTS:
                yield path, path.relative_to(src)


def convert_tree(
    src: Path,
    dst: Path,
    big_endian: bool,
    resize: tuple[int, int] | None,
    overwrite: bool,
    verbose: bool,
    alpha_mode: str,
) -> tuple[int, int, int]:
    converted = skipped = errors = 0

    for path, rel in iter_images(src, dst):
        out_path = (dst / rel).with_suffix(OUTPUT_EXT)
        if out_path.exists() and not overwrite:
            skipped += 1
            if verbose:
                print(f"skip   {rel} -> {out_path.relative_to(dst)} (已存在)")
            continue

        try:
            im, with_alpha = load_image(path, alpha_mode)
            if resize is not None:
                im = im.resize(resize, Image.Resampling.LANCZOS)
            data = build_espimg(im, big_endian, with_alpha)
            out_path.parent.mkdir(parents=True, exist_ok=True)
            out_path.write_bytes(data)
        except Exception as exc:  # 单张损坏不拖垮整批
            errors += 1
            print(f"error  {rel}: {exc}", file=sys.stderr)
            continue

        converted += 1
        if verbose:
            w, h = im.size
            print(
                f"ok     {rel} -> {out_path.relative_to(dst)}"
                f"  ({w}x{h}, {'RGBA' if with_alpha else 'RGB'}, {len(data)} B)"
            )

    return converted, skipped, errors


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="批量把图片转换为 ESP32 动态加载用的 .espimg (RGB565)",
    )
    parser.add_argument("input_dir", type=Path, help="输入目录（递归扫描图片）")
    parser.add_argument("output_dir", type=Path, help="输出目录（保持相对路径结构）")
    parser.add_argument(
        "--endian",
        choices=("be", "le"),
        default="be",
        help="像素字节序：be=高字节在前/ST7789 原生（默认），le=小端",
    )
    parser.add_argument(
        "--resize",
        type=parse_resize,
        default=None,
        metavar="WxH",
        help="统一缩放到 WxH（拉伸，例如 240x240）；默认保持原尺寸",
    )
    parser.add_argument(
        "--alpha",
        choices=("auto", "on", "off"),
        default="auto",
        help="透明通道：auto=源图有 alpha 就导出（默认）；"
             "on=强制 alpha；off=合成黑底、不导出 alpha",
    )
    parser.add_argument(
        "--no-overwrite",
        action="store_true",
        help="输出文件已存在时跳过（默认覆盖）",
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

    verbose = not args.quiet
    converted, skipped, errors = convert_tree(
        src,
        dst,
        big_endian=(args.endian == "be"),
        resize=args.resize,
        overwrite=not args.no_overwrite,
        verbose=verbose,
        alpha_mode=args.alpha,
    )

    print(
        f"\n完成：converted={converted} skipped={skipped} errors={errors}\n"
        f"输入：{src}\n输出：{dst}"
    )
    return 1 if errors else 0


if __name__ == "__main__":
    raise SystemExit(main())
