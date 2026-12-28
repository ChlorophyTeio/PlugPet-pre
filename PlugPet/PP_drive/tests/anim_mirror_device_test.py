"""Run with pyserial and the stock TF assets: python anim_mirror_device_test.py COM4

Disconnect Monitor and WebUI first. This changes playback and volatile caches
only. The first play log is essential: retrying the same request masks the bug.
"""
import re
import sys
import time

import serial


def request(port, command, pattern):
    port.write((command + "\n").encode("ascii"))
    deadline = time.monotonic() + 8
    lines = []
    while time.monotonic() < deadline:
        line = port.readline().decode("utf8", "replace").strip()
        if line:
            lines.append(line)
            if re.search(pattern, line):
                return "\n".join(lines)
    raise TimeoutError((command, lines[-6:]))


def frames(port):
    data = request(port, "cn:lcd", r"^lcd:ms=")
    return re.search(r"frames=(\d+),.*errors=(\d+)", data).groups()


def run(port):
    request(port, "cn:esp", r"^bk:esp$")
    info = request(port, "sa:list", r"^boot: storage=")
    for i, name in enumerate("idle fly look anger dance happy run".split()):
        assert re.search(rf"\[\s*{i}\]\s+{name}\s", info), info
    assert "storage=TF" in info and "cache=pinned" in info, info
    try:
        for old, new in [(3, 6), (4, 0)]:
            for mirror in ["x", "y", "xy"]:
                for suffix, mode in [(",0", "replace"), ("", "legacy"), (",1", "overlay")]:
                    request(port, "clr:anim", "clr: mask=")
                    for i in [0, 2, 3, 4, 5, 6]:
                        request(port, f"ul:anim,{i}", rf"sys: ul:anim,{i}:")
                    request(port, f"sa:{old},,,,0,,,0,0", rf"sys: play \[{old}\]")
                    cmd = f"sa:{new},,,{mirror},0,,,0{suffix}"
                    result = request(port, cmd, rf"sys: play \[{new}\]")
                    play = result.splitlines()[-1]
                    print(old, "->", cmd, play, flush=True)
                    assert "cache=loaded" in play, result
                    assert play.endswith(f"mirror={mirror} mode={mode}"), result
                    ram = request(port, "cn:ram", r"^bk:ram,")
                    assert re.search(r"cache anim\[1\].*pinned", ram), ram
                    before, errors = frames(port)
                    time.sleep(0.5)
                    after, last_errors = frames(port)
                    assert int(after) - int(before) >= 3 and errors == last_errors, cmd
    finally:
        request(port, "sa:0,44,72,,0,,,0,0", r"sys: play \[0\]")


if __name__ == "__main__":
    device = serial.Serial(port=None, baudrate=115200, timeout=0.25, write_timeout=2)
    device.port = sys.argv[1]
    device.dtr = device.rts = False
    with device:
        run(device)
    print("18 first-play mirror switches passed")
