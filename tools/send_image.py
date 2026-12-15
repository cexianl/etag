#!/usr/bin/env python3
"""将图片编码为 128x296 1bpp 黑白原始数据并通过串口发送到 CC2630 uart_display 固件。

协议格式（小端）：
  Magic:   b"EPD1" (4 字节)
  Length:  uint16  (2 字节，固定 4736)
  Payload: 4736 字节 (128x296 1bpp，MSB 在左，1=黑，0=白)
  CRC32:   uint32  (4 字节，IEEE 802.3 CRC32)
"""

import argparse
import struct
import sys
import time
import zlib
from pathlib import Path

PANEL_W = 128
PANEL_H = 296
IMAGE_BYTES = PANEL_W * PANEL_H // 8


def encode_image(
    image_path: Path,
    rotate: int,
    dither: bool,
    threshold: int,
    invert: bool,
) -> bytes:
    if image_path.suffix.lower() == ".bin":
        raw = image_path.read_bytes()
        if len(raw) != IMAGE_BYTES:
            sys.exit(f".bin 文件大小必须为 {IMAGE_BYTES} 字节，当前为 {len(raw)} 字节")
        return raw

    try:
        from PIL import Image, ImageOps
    except ImportError:
        sys.exit("需要安装 Pillow 才能转换图片：pip install pillow")

    img = Image.open(image_path).convert("L")
    if rotate:
        img = img.rotate(rotate, expand=True)

    # 等比缩放并居中裁剪到 128x296
    img = ImageOps.fit(img, (PANEL_W, PANEL_H), method=Image.Resampling.LANCZOS)

    if dither:
        bw = img.convert("1", dither=Image.Dither.FLOYDSTEINBERG)
    else:
        bw = img.point(lambda p: 255 if p >= threshold else 0, mode="1")

    pixels = bw.load()
    out = bytearray(IMAGE_BYTES)
    for y in range(PANEL_H):
        row_off = y * (PANEL_W // 8)
        for x in range(PANEL_W):
            is_black = pixels[x, y] == 0
            if invert:
                is_black = not is_black
            if is_black:
                out[row_off + (x >> 3)] |= 0x80 >> (x & 7)
    return bytes(out)


def send_frame(port: str, baud: int, payload: bytes, timeout: float) -> None:
    try:
        import serial
    except ImportError:
        sys.exit("需要安装 pyserial：pip install pyserial")

    crc = zlib.crc32(payload) & 0xFFFFFFFF
    frame = b"EPD1" + struct.pack("<H", len(payload)) + payload + struct.pack("<I", crc)

    ser = serial.Serial()
    ser.port = port
    ser.baudrate = baud
    ser.timeout = 0.2
    # 保持 DTR/RTS 释放，避免打开串口时触发复位或 BL
    ser.dtr = False
    ser.rts = False
    ser.open()
    try:
        # Linux 打开串口时驱动可能瞬间拉动 RTS 导致板子复位，稍等芯片启动完成再发图
        time.sleep(0.35)
        ser.reset_input_buffer()
        ser.write(frame)
        ser.flush()
        print(f"已发送 {len(frame)} 字节 (payload={len(payload)}, crc=0x{crc:08x})，等待刷屏...")

        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            line = ser.readline()
            if not line:
                continue
            text = line.decode("utf-8", errors="replace").strip()
            if text:
                print(f"< {text}")
            if text == "OK":
                return
            if text.startswith("ERR"):
                sys.exit(f"设备返回错误: {text}")
        sys.exit("等待设备响应超时")
    finally:
        ser.close()


def main() -> int:
    parser = argparse.ArgumentParser(description="向 CC2630 uart_display 固件发送整屏黑白图片")
    parser.add_argument("port", help="串口设备路径，如 /dev/ttyUSB0 或 /dev/cu.usbserial-xxx")
    parser.add_argument("image", help="图片路径（PNG/JPG/BMP 等，或 4736 字节的 .bin）")
    parser.add_argument("-b", "--baud", type=int, default=115200, help="波特率（默认 115200）")
    parser.add_argument(
        "--rotate",
        type=int,
        default=90,
        choices=[0, 90, 180, 270],
        help="逆时针旋转角度（默认 90，使横屏 296x128 图片适配 128x296 物理屏）",
    )
    parser.add_argument("--no-dither", action="store_true", help="关闭抖动，改用固定阈值二值化")
    parser.add_argument("--threshold", type=int, default=128, help="二值化阈值 0-255（默认 128）")
    parser.add_argument("--invert", action="store_true", help="黑白反色")
    parser.add_argument("--save-bin", help="可选：将编码后的 4736 字节原始数据保存到文件")
    parser.add_argument("--timeout", type=float, default=20.0, help="等待刷屏完成超时秒数（默认 20）")
    args = parser.parse_args()

    payload = encode_image(
        Path(args.image),
        rotate=args.rotate,
        dither=not args.no_dither,
        threshold=args.threshold,
        invert=args.invert,
    )
    if args.save_bin:
        Path(args.save_bin).write_bytes(payload)
        print(f"已保存原始位图到 {args.save_bin}")

    send_frame(args.port, args.baud, payload, args.timeout)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
