# SPDX-License-Identifier: GPL-3.0-only
"""Create the Orange Encoder Windows icon with the standard library."""
from pathlib import Path
import struct
import zlib


def color(x, y):
    dx = max(0, abs(x - .5) - .255)
    dy = max(0, abs(y - .5) - .255)
    if dx * dx + dy * dy > .237 ** 2:
        return (0, 0, 0, 0)
    if .3 <= x < .77 and abs(y - .5) <= (.77 - x) * .607:
        return (255, 255, 253, 255)
    if .21 <= x <= .26 and .29 < y < .71:
        return (255, 203, 124, 255)
    t = .38*x + .62*y
    return (255 - int(20*t), 148 - int(83*t), 35 - int(17*t), 255)


def png(n):
    def chunk(t, data):
        return struct.pack(">I", len(data)) + t + data + struct.pack(">I", zlib.crc32(t+data))
    buf = bytearray()
    for j in range(n):
        buf.append(0)
        for i in range(n):
            samples = [color((i+(x+.5)/4)/n, (j+(y+.5)/4)/n) for x in range(4) for y in range(4)]
            buf.extend(sum(c)//16 for c in zip(*samples))
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR",struct.pack(">2I5B", n,n,8,6,0,0,0))
            + chunk(b"IDAT",zlib.compress(buf,9)) + chunk(b"IEND",b""))


sizes = (16, 20, 24, 32, 40, 48, 64, 128, 256)
head = struct.pack("<HHH",0,1,len(sizes))
data = b""
for n in sizes:
    blob = png(n)
    head += struct.pack("<BBBBHHII",n%256,n%256,0,0,1,32,len(blob),6+16*len(sizes)+len(data))
    data += blob
Path(__file__).resolve().parents[1].joinpath("assets/orange.ico").write_bytes(head+data)
