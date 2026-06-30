#!/usr/bin/env python3
"""
Convert a PNG into a native inkview bitmap (.ibm) for weather.app.

The on-device JPEG/PNG decoders on the PocketBook 614W (fw 4.4) fail, so instead
of relying on LoadJPEG we feed DrawBitmap a raw inkview `ibitmap`:

    struct { u16 width; u16 height; u16 depth; u16 scanline; u8 data[]; }  (little-endian)

DrawBitmap on this firmware renders 2-bit bitmaps (4 gray levels), so we pack the
image at depth=2: 4 pixels per byte, leftmost pixel in the high bits,
value 0=black .. 3=white.

Usage:  python3 make_ibm.py [src.png] [dst.ibm]
"""
import struct
import sys

from PIL import Image

SRC = sys.argv[1] if len(sys.argv) > 1 else "kindle_weather.png"
DST = sys.argv[2] if len(sys.argv) > 2 else "kindle_weather.ibm"

W, H = 600, 800
DEPTH = 2
SCANLINE = W // 4  # 150 bytes/row at 2 bpp

im = Image.open(SRC).convert("L").resize((W, H))
# If the device shows it inverted, change `>> 6` line to: v = 3 - (g >> 6)
src = im.tobytes()  # row-major, 0=black .. 255=white

out = bytearray(SCANLINE * H)
for y in range(H):
    rbase = y * W
    obase = y * SCANLINE
    for xb in range(SCANLINE):
        x = rbase + xb * 4
        b = 0
        for k in range(4):
            v = src[x + k] >> 6           # 0..3
            b |= v << (6 - 2 * k)         # k=0 (leftmost) -> high bits
        out[obase + xb] = b

header = struct.pack("<HHHH", W, H, DEPTH, SCANLINE)
with open(DST, "wb") as f:
    f.write(header + bytes(out))

print(f"Wrote {DST}: {W}x{H} depth={DEPTH} scanline={SCANLINE} "
      f"({8 + SCANLINE * H} bytes)")
