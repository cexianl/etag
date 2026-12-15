import sys, struct
from pathlib import Path
data = Path(sys.argv[1]).read_bytes()
if len(data) != 131072:
    sys.exit("Unexpected CC2630F128 image size")
sp, reset = struct.unpack_from("<II", data)
bl, = struct.unpack_from("<I", data, 0x1ffd8)
if not (0x20000000 < sp <= 0x20005000 and reset & 1 and reset < 0x1ffa8):
    sys.exit("Invalid vector table")
if bl & 0xff01ffff != 0xc5000bc5:
    sys.exit(f"Unexpected BL_CONFIG {bl:08x}")
print("OK: vectors, 128 KiB, ROM bootloader DIO11 active low")
