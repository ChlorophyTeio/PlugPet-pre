"""PlugPet Windows flasher. Build with build.py, run without a Python install."""
import argparse
import hashlib
import re
import sys
from pathlib import Path

if not getattr(sys, "frozen", False):
    sys.path.insert(0, str(Path(__file__).with_name("vendor")))

import esptool
from esptool.loader import StubFlasher
from serial.tools import list_ports
import stage_fw

ROOT = Path(sys.executable).parent if getattr(sys, "frozen", False) else Path(__file__).resolve().parents[2] / "release"
FW = ROOT / "ESP_Firmware"
APPS = {"normal": "firmware.bin", "diag": "tf_diag.bin", "gpio": "tf_gpio.bin"}
LABEL = {"normal": "正式固件", "diag": "TF 卡只读诊断", "gpio": "空卡座万用表诊断"}


def images(mode):
    bundled = Path(getattr(sys, "_MEIPASS", Path(__file__).parent)) / "images"
    support = ("bootloader.bin", "partition-table.bin", "ota_data_initial.bin")
    staged = any((FW / name).exists() for name in support)
    if staged and not all((FW / name).is_file() for name in support):
        raise ValueError("本地引导镜像不完整，请重新 --stage 或使用全新发布包")
    files = {0x10000: APPS[mode], 0x3F0000: "ota_data_initial.bin"}
    if mode == "normal":
        files.update({0: "bootloader.bin", 0x8000: "partition-table.bin"})
    args = []
    for offset, name in sorted(files.items()):
        external = (name == "firmware.bin" and FW.exists()) or (staged and name in support)
        path = (FW if external else bundled) / name
        data = path.read_bytes()
        if offset == 0x3F0000:
            valid = data == bytes([255]) * 8192
        elif offset == 0x8000:
            valid = len(data) == 3072 and data[:2] == b"\xaa\x50" and b"ota_0\0" in data and b"otadata\0" in data
        else:
            valid = (len(data) <= (0x8000 if offset == 0 else 0x1F0000)
                     and data[:1] == b"\xe9" and data[12:14] == b"\x09\0"
                     and hashlib.sha256(data[:-32]).digest() == data[-32:])
        if not valid:
            raise ValueError(f"镜像损坏或与 ESP32-S3 不兼容：{path}")
        args.extend([hex(offset), str(path)])
    return args


def main():
    parser = argparse.ArgumentParser(description="PlugPet ESP32-S3 N16R8")
    parser.add_argument("port", nargs="?")
    parser.add_argument("baud", nargs="?", type=int, default=460800)
    parser.add_argument("--mode", choices=APPS)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--stage", action="store_true")
    opts = parser.parse_args()
    if opts.stage:
        for base in (ROOT.parent / "PlugPet", ROOT.parent):
            for sub, marker in (("build", "flasher_args.json"), (".pio/build/esp32s3_n16r8", "firmware.bin")):
                src = base / "ESP_drive" / sub
                if (src / marker).is_file():
                    return stage_fw.main(["stage", str(src), str(FW)])
        raise ValueError("找不到 ESP-IDF 或 PlatformIO 构建产物")
    print("PlugPet  |  ESP32-S3 N16R8")
    ports = list(list_ports.comports())
    for p in ports:
        print(f"  {p.device}  {p.description}")
    if opts.check:
        for mode in APPS:
            images(mode)
        if not (Path(StubFlasher.STUB_DIR) / "1/esp32s3.json").is_file():
            raise ValueError("缺少 ESP32-S3 下载程序")
        esptool.main(["--chip", "esp32s3", "image_info", images("normal")[5]])
        print("OK: esptool", esptool.__version__, " / images, serial, stub")
        return 0
    mode = opts.mode or "normal"
    if not opts.port and not opts.mode:
        choice = input("1 正式固件   2 TF 卡诊断   3 空卡座测试   0 退出\n请选择 [1]：").strip() or "1"
        if choice == "0":
            return 0
        mode = {"1":"normal", "2":"diag", "3":"gpio"}.get(choice)
        if not mode:
            raise ValueError("请选择 1、2 或 3")
    args = images(mode)
    port = (opts.port or input("输入串口号（例如 COM3，直接回车取消）：")).strip().upper()
    if not port:
        return 0
    if port.isdigit():
        port = "COM" + port
    if not re.fullmatch(r"COM[1-9][0-9]{0,4}", port) or not 9600 <= opts.baud <= 2000000:
        raise ValueError("串口号或波特率无效")
    if port not in {p.device.upper() for p in ports}:
        raise ValueError(f"未找到 {port}，请检查 USB 连接及串口驱动")
    print(f"{LABEL[mode]} · {port} · {opts.baud}。将覆盖应用并重置 OTA 启动槽。")
    if mode != "normal":
        print("诊断期间屏幕无画面。完成后请刷回正式固件。")
    if mode == "gpio":
        print("请先断电拔出 TF 卡，测试全程保持空卡座。")
    if not opts.port and input("确认烧录请输入 Y：").strip().lower() != "y":
        return 0
    print("如连接超时，请按住 BOOT、点按 RESET，再松开 BOOT。")
    esptool.main(["--chip","esp32s3","--port",port,"--baud",str(opts.baud),
                  "write_flash","--flash_mode","dio","--flash_size","16MB","--flash_freq","80m",*args])
    print("烧录完成。", {"normal":"请等待设备启动。","diag":"插卡后重新上电，串口 115200 查看 TF RESULT。",
          "gpio":"保持空卡座，串口 115200 发送 EMPTY G，发送 S 停止。"}[mode])
    return 0


if __name__ == "__main__":
    try:
        code = main()
    except SystemExit as exc:
        code = exc.code
    except KeyboardInterrupt:
        code = 130
    except Exception as exc:
        print("烧录失败：", exc)
        print("请关闭占用串口的程序，确认完整解压发布包后重试。")
        code = 1
    if not sys.argv[1:]:
        try:
            input("按回车键退出…")
        except (EOFError, KeyboardInterrupt):
            pass
    sys.exit(code)
