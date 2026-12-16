#!/usr/bin/env python3
# raw2png.py <in.raw> <width> <height> <out.ppm> [layout]
# Tegra114 VI writes RAW10 as 16-bit words with the 10-bit value expanded to 14 bits and
# stored 7 bits per byte (UniSphere's measurement). layout=t114 (default) undoes that;
# layout=v4l2 treats the data as standard little-endian 10-bit-in-16.
# Writes a half-resolution colour PPM from a BGGR mosaic (no deps besides python3).
import sys, struct

src, W, H, out = sys.argv[1], int(sys.argv[2]), int(sys.argv[3]), sys.argv[4]
layout = sys.argv[5] if len(sys.argv) > 5 else "t114"
data = open(src, "rb").read()
frame = W * H * 2
data = data[-frame:] if len(data) >= frame else data  # last frame in the file
px = struct.unpack("<%dH" % (len(data) // 2), data[: (len(data) // 2) * 2])

def val(w):
    if layout == "t114":
        v14 = ((w >> 8) & 0x7F) << 7 | (w & 0x7F)
        return v14 >> 4
    return w & 0x3FF

stats = [val(w) for w in px[:: max(1, len(px) // 20000)]]
print("min %d max %d mean %.1f distinct %d" % (min(stats), max(stats), sum(stats) / len(stats), len(set(stats))))
h2, w2 = H // 2, W // 2
rows = []
mx = max(1, sorted(stats)[int(len(stats) * 0.99)])
for y in range(h2):
    r0 = (2 * y) * W
    r1 = r0 + W
    row = bytearray()
    for x in range(w2):
        b = val(px[r0 + 2 * x]); g1 = val(px[r0 + 2 * x + 1])
        g2 = val(px[r1 + 2 * x]); r = val(px[r1 + 2 * x + 1])
        for c in (r, (g1 + g2) // 2, b):
            row.append(min(255, c * 255 // mx))
    rows.append(bytes(row))
with open(out, "wb") as f:
    f.write(b"P6\n%d %d\n255\n" % (w2, h2))
    for r in rows:
        f.write(r)
print("wrote", out, w2, "x", h2)
