#!/usr/bin/env python3
"""Copy a built ESP-IDF or PlatformIO image set into a canonical folder.

Usage: stage_fw.py <build-dir> <out-dir>

ESP-IDF builds are described by flasher_args.json; PlatformIO builds use
well-known file names. Output names are bootloader.bin, partition-table.bin
and firmware.bin so DL_FW.bat always flashes the same paths.
"""

import json
import os
import shutil
import sys

ROLES = (
    ("bootloader", "bootloader.bin"),
    ("partition-table", "partition-table.bin"),
    ("app", "firmware.bin"),
)

PIO_FILES = (
    ("bootloader.bin", "bootloader.bin"),
    ("partitions.bin", "partition-table.bin"),
    ("partition_table.bin", "partition-table.bin"),
    ("firmware.bin", "firmware.bin"),
)


def fail(message):
    sys.stderr.write("[FAIL] %s\n" % message)
    return 1


def copy_file(src, dst):
    if not os.path.isfile(src):
        raise IOError("missing %s" % src)
    shutil.copyfile(src, dst)
    print("[stage] %s -> %s (%d bytes)"
          % (os.path.basename(src), os.path.basename(dst),
             os.path.getsize(dst)))


def stage_idf(build, out):
    path = os.path.join(build, "flasher_args.json")
    with open(path, "r", encoding="utf-8-sig") as handle:
        args = json.load(handle)
    for role, name in ROLES:
        entry = args.get(role)
        if not entry or "file" not in entry:
            raise IOError("flasher_args.json has no %s entry" % role)
        copy_file(os.path.join(build, entry["file"]), os.path.join(out, name))


def stage_pio(build, out):
    for src_name, dst_name in PIO_FILES:
        src = os.path.join(build, src_name)
        if os.path.isfile(src):
            copy_file(src, os.path.join(out, dst_name))


def main(argv):
    if len(argv) != 3:
        return fail("usage: stage_fw.py <build-dir> <out-dir>")
    build, out = argv[1], argv[2]
    os.makedirs(out, exist_ok=True)
    try:
        if os.path.isfile(os.path.join(build, "flasher_args.json")):
            stage_idf(build, out)
        else:
            stage_pio(build, out)
    except (IOError, OSError, ValueError) as exc:
        return fail(str(exc))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
