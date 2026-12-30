# SPDX-License-Identifier: MIT
# Looks at the screen of an Xvfb started with -fbdir, the pointer included (which no screenshot shows).
#   px FILE X Y            the colour there, as rrggbb
#   grey FILE X Y          the mean of 80x80 pixels around it, 0..255
#   copy FILE TO           keeps the picture as it is now
#   differ FILE OTHER      how many pixels are not the same, and where: count x0 y0 x1 y1
import struct, sys


def read(name):
    data = open(name, "rb").read()
    h = struct.unpack(">25I", data[:100])
    return h[4], h[5], h[12], data[h[0] + h[19] * 12:]


what, name = sys.argv[1:3]
if what == "copy":
    open(sys.argv[3], "wb").write(open(name, "rb").read())
    sys.exit()
w, h, line, data = read(name)
if what == "px":
    x, y = int(sys.argv[3]), int(sys.argv[4])
    b, g, r = data[y * line + 4 * x:][:3]
    print("%02x%02x%02x" % (r, g, b))
elif what == "grey":
    x, y = int(sys.argv[3]), int(sys.argv[4])
    rows = [data[(y + k) * line + 4 * (x - 40):][:320] for k in range(-40, 40)]
    print(round(sum(sum(r[0::4]) + sum(r[1::4]) + sum(r[2::4]) for r in rows) / (80 * 80 * 3)))
elif what == "differ":
    other = read(sys.argv[3])[3]
    n, box = 0, [w, h, -1, -1]
    for y in range(h):
        a, b = data[y * line:][:4 * w], other[y * line:][:4 * w]
        if a == b:
            continue
        at = [x for x in range(w) if a[4 * x:4 * x + 3] != b[4 * x:4 * x + 3]]
        if at:
            n += len(at)
            box = [min(box[0], at[0]), min(box[1], y), max(box[2], at[-1]), max(box[3], y)]
    print(n, *box)
