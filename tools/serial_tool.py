#!/usr/bin/env python3
"""CC2630 串口自动烧录与调试工具（基于 DTR/RTS 控制 BL 与 RST）。

默认接线：
  DTR -> BL  (6号焊盘 / DIO11，低有效，建议串二极管或 1k 电阻)
  RTS -> RST (2号焊盘 / RESET_N，低有效，建议串二极管或 1k 电阻)
"""

import argparse
import hashlib
import subprocess
import sys
import tempfile
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
TOOLS_DIR = ROOT / "tools"
BSL_SCRIPT = TOOLS_DIR / "cc2538-bsl.py"
CHECK_SCRIPT = TOOLS_DIR / "check.py"


def get_python() -> str:
    venv_py = ROOT / ".venv" / "bin" / "python"
    if venv_py.exists():
        return str(venv_py)
    return sys.executable


def bsl_base_cmd(args: argparse.Namespace) -> list[str]:
    cmd = [get_python(), str(BSL_SCRIPT), "-p", args.port, "-b", str(args.baud)]
    if args.invert:
        cmd.append("--bootloader-invert-lines")
    if args.sonoff:
        cmd.append("--bootloader-sonoff-usb")
    if args.active_high:
        cmd.append("--bootloader-active-high")
    return cmd


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(65536), b""):
            h.update(chunk)
    return h.hexdigest()


def cmd_ports(_args: argparse.Namespace) -> int:
    return subprocess.call([get_python(), "-m", "serial.tools.list_ports", "-v"])


def cmd_read(args: argparse.Namespace, size: int, prefix: str) -> int:
    backups_dir = ROOT / "backups"
    backups_dir.mkdir(exist_ok=True)
    out_dir = Path(tempfile.mkdtemp(prefix=f"{prefix}.", dir=backups_dir))
    out_file = out_dir / "read.bin"

    cmd = bsl_base_cmd(args) + ["-r", "-a", "0", "-l", str(size), str(out_file)]
    rc = subprocess.call(cmd)
    if rc != 0:
        return rc
    if not out_file.exists() or out_file.stat().st_size != size:
        print(f"读取长度异常，期望 {size} 字节", file=sys.stderr)
        return 1
    print(f"{sha256_file(out_file)}  {out_file.relative_to(ROOT)}")
    return 0


def cmd_flash(args: argparse.Namespace) -> int:
    fw_path = Path(args.file)
    if not fw_path.is_file():
        print(f"找不到固件文件: {fw_path}", file=sys.stderr)
        return 1

    rc = subprocess.call([get_python(), str(CHECK_SCRIPT), str(fw_path)])
    if rc != 0:
        return rc

    cmd = bsl_base_cmd(args) + ["-e", "-w", "-v", str(fw_path)]
    rc = subprocess.call(cmd)
    if rc != 0:
        return rc

    if args.monitor:
        return cmd_monitor(args)
    return 0


def cmd_reset(args: argparse.Namespace) -> int:
    try:
        import serial
    except ImportError:
        # 如果当前解释器没有 pyserial，切到 .venv/bin/python 重跑
        py = get_python()
        if py != sys.executable:
            return subprocess.call([py, *sys.argv])
        print("未安装 pyserial，请先激活虚拟环境或安装 pyserial", file=sys.stderr)
        return 1

    ser = serial.Serial()
    ser.port = args.port
    ser.baudrate = args.baud
    ser.dtr = False
    ser.rts = False
    ser.open()
    try:
        # 释放 BL，拉低 RST 50ms 后释放
        if args.invert:
            ser.rts = False
            ser.dtr = True
            time.sleep(0.05)
            ser.dtr = False
        else:
            ser.dtr = False
            ser.rts = True
            time.sleep(0.05)
            ser.rts = False
    finally:
        ser.close()
    print(f"已通过串口复位 {args.port}")
    return 0


def cmd_monitor(args: argparse.Namespace) -> int:
    # 显式保持 DTR=0, RTS=0，避免打开串口时拉低 RST 或 BL
    cmd = [
        get_python(),
        "-m",
        "serial.tools.miniterm",
        "--dtr",
        "0",
        "--rts",
        "0",
        args.port,
        str(args.baud),
    ]
    return subprocess.call(cmd)


def add_common_serial_args(p: argparse.ArgumentParser) -> None:
    p.add_argument("port", help="串口设备路径，如 /dev/cu.usbserial-xxx 或 /dev/ttyUSB0")
    p.add_argument("-b", "--baud", type=int, default=115200, help="波特率（默认 115200）")
    p.add_argument(
        "--invert",
        action="store_true",
        help="反转 DTR/RTS 映射（改为 RTS->BL, DTR->RST）",
    )
    p.add_argument(
        "--sonoff",
        action="store_true",
        help="使用 ESP32/Sonoff 双三极管自动下载时序",
    )
    p.add_argument(
        "--active-high",
        action="store_true",
        help="BL 引脚高电平有效（本板默认低有效，一般无需开启）",
    )


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        description="CC2630 串口自动烧录与调试工具（DTR->BL, RTS->RST）"
    )
    sub = parser.add_subparsers(dest="action", required=True)

    sub.add_parser("ports", help="列出可用串口")

    p_probe = sub.add_parser("probe", help="自动进 ROM 并读取前 64 字节验证连接")
    add_common_serial_args(p_probe)

    p_backup = sub.add_parser("backup", help="自动进 ROM 并备份 128 KiB 内部 Flash")
    add_common_serial_args(p_backup)

    p_flash = sub.add_parser("flash", help="校验镜像、自动进 ROM 并擦除写入校验")
    add_common_serial_args(p_flash)
    p_flash.add_argument("file", help="编译生成的 .bin 固件路径")
    p_flash.add_argument(
        "-m", "--monitor", action="store_true", help="烧录完成后自动打开串口监听"
    )

    p_reset = sub.add_parser("reset", help="通过 RTS 脉冲硬件复位板子")
    add_common_serial_args(p_reset)

    p_monitor = sub.add_parser("monitor", help="打开串口监听（不拉低 DTR/RTS）")
    add_common_serial_args(p_monitor)

    return parser


def main() -> int:
    parser = build_parser()
    args = parser.parse_args()

    if args.action == "ports":
        return cmd_ports(args)
    if args.action == "probe":
        return cmd_read(args, 64, "probe")
    if args.action == "backup":
        return cmd_read(args, 131072, "backup")
    if args.action == "flash":
        return cmd_flash(args)
    if args.action == "reset":
        return cmd_reset(args)
    if args.action == "monitor":
        return cmd_monitor(args)
    return 1


if __name__ == "__main__":
    raise SystemExit(main())
