"""Developer build: Windows x64 CPython 3.12 + pyinstaller==6.16.0."""
from pathlib import Path
import os
import sys
import tempfile
import subprocess

root = Path(__file__).resolve().parents[2]
release = root / "release"
fw = release / "ESP_Firmware"
tools = fw / "tools"
src = root / "PlugPet" if (root / "PlugPet").is_dir() else root
os.environ["PYTHONPATH"] = str(tools)
os.environ["PYTHONDONTWRITEBYTECODE"] = "1"
with tempfile.TemporaryDirectory() as work:
    subprocess.run([sys.executable, "-m", "PyInstaller", "--clean", "--noconfirm", "--onefile",
        "--name", "PlugPetFlash", "--icon", str(src / "PC_Assistant/app/plugpet.ico"),
        "--paths", str(tools), "--collect-data", "esptool",
        "--hidden-import", "serial.tools.list_ports_windows",
        "--add-data", str(fw / "*.bin") + ":images",
        "--add-data", str(tools / "LICENSE.*.txt") + ":licenses",
        "--add-data", str(Path(sys.base_prefix) / "LICENSE.txt") + ":licenses",
        "--workpath", work, "--specpath", work, "--distpath", work, str(Path(__file__).with_name("flash.py"))],
        check=True)
    exe = Path(work) / "PlugPetFlash.exe"
    subprocess.run([exe, "--check"], check=True)
    (release / exe.name).write_bytes(exe.read_bytes())
