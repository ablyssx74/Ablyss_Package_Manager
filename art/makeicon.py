"""The package manager's icon: an open cardboard box with a Linux penguin and the Haiku Person in it.
Writes ablyss_package_manager.hvif (Haiku's vector icon) and ablyss_package_manager.svg (made from the .hvif, so that the two are the same drawing).
usage: makeicon.py <Person.hvif> <output folder>"""
import re, struct, sys
import hvif2svg

shapes = []		# (style, paths, matrix, lod, transformers), as hvif2svg.parse() gives them

def path(d):
    """a path of M, L, C and Z, absolute"""
    tok = re.findall(r'[MLCZ]|-?\d+(?:\.\d+)?', d)
    pts, i, closed, cmd = [], 0, False, None
    def p():
        nonlocal i
        v = (float(tok[i]), float(tok[i + 1])); i += 2; return v
    while i < len(tok):
        if tok[i] in 'MLCZ': cmd = tok[i]; i += 1
        if cmd == 'Z': closed = True; continue
        if cmd in 'ML': q = p(); pts.append([q, q, q])
        else:
            o, n, q = p(), p(), p(); pts[-1][2] = o; pts.append([q, n, q])
    if closed and len(pts) > 1 and pts[-1][0] == pts[0][0]:
        pts[0][1] = pts[-1][1]; pts.pop()
    return (closed, [tuple(x) for x in pts])

def ellipse(cx, cy, rx, ry):
    kx, ky = rx * 0.5523, ry * 0.5523
    n = lambda v: '%.2f' % v
    P = lambda *a: ' '.join(n(v) for v in a)
    return 'M%s C%s C%s C%s C%s Z' % (P(cx + rx, cy),
        P(cx + rx, cy + ky, cx + kx, cy + ry, cx, cy + ry), P(cx - kx, cy + ry, cx - rx, cy + ky, cx - rx, cy),
        P(cx - rx, cy - ky, cx - kx, cy - ry, cx, cy - ry), P(cx + kx, cy - ry, cx + rx, cy - ky, cx + rx, cy))

def rgb(h, a=255): return (int(h[0:2], 16), int(h[2:4], 16), int(h[4:6], 16), a)

def solid(h, a=255): return ('c', rgb(h, a))

def grad(p0, p1, *colors):
    vx, vy = p1[0] - p0[0], p1[1] - p0[1]
    m = [vx / 128, vy / 128, -vy / 128, vx / 128, (p0[0] + p1[0]) / 2, (p0[1] + p1[1]) / 2]
    return ('g', 0, m, [(k / (len(colors) - 1), rgb(c)) for k, c in enumerate(colors)])

IDENTITY = [1, 0, 0, 1, 0, 0]
def add(d, style, outline=None, width=2):
    p = [path(d)]
    if outline:		# a line under the shape: half of it shows around it
        shapes.append((solid(outline), p, IDENTITY, (0, 4), [('stroke', width, 2, 2, 4)]))
    shapes.append((style, p, IDENTITY, (0, 4), []))

LINE = '3a2410'

# the shadow on the ground
add('M8 57 L43 63 L63 53 L58 49 Z', solid('000000', 70))
# the flaps at the back and at the left, behind everything in the box
add('M22 27 L59 30 L58 18 L23 15 Z', grad((40, 15), (40, 30), 'c99254', 'a87138'), LINE)
add('M5 34 L22 27 L15 18 L0 25 Z', grad((2, 20), (18, 33), 'e3b877', 'bd8748'), LINE)
# the inside of the box
add('M5 34 L22 27 L59 30 L42 38 Z', grad((32, 27), (32, 38), '4a2e14', '734a22'), LINE)

# the penguin
add('M20 8 C14 8 12.5 13 13 18 C13.5 22 8.5 27 8.5 35 L8.5 44 L31.5 44 L31.5 35 C31.5 27 26.5 22 27 18 C27.5 13 26 8 20 8 Z',
    grad((12, 10), (30, 40), '4a4d55', '101114'), '000000')
add('M11 27 C7 29 4.5 33 6 34.5 C8.5 34 10.5 32.5 12 31 Z', solid('1c1d22'), '000000')
add('M20 20 C15.5 20 12 28 12 37 L12 43 L28 43 L28 37 C28 28 24.5 20 20 20 Z', grad((20, 22), (20, 40), 'ffffff', 'd8dde4'))
add(ellipse(17.4, 13.8, 2.5, 3.1), solid('ffffff'))
add(ellipse(22.6, 13.8, 2.5, 3.1), solid('ffffff'))
add(ellipse(18.2, 14.3, 1.1, 1.5), solid('000000'))
add(ellipse(21.8, 14.3, 1.1, 1.5), solid('000000'))
add('M15.5 18.5 C17 16.3 18.8 15.7 20 15.7 C21.2 15.7 23 16.3 24.5 18.5 C23 20.5 21.5 22 20 22 C18.5 22 17 20.5 15.5 18.5 Z',
    grad((20, 16), (20, 22), 'ffcf3a', 'f28c00'), '8a4b00', 1)

# the Haiku Person, from its own icon (without the shadow it casts there)
person = hvif2svg.parse(open(sys.argv[1], 'rb').read())
S, TX, TY = 0.66, 27.0, 4.5
for style, paths, m, lod, trans in person:
    if style[0] == 'c' and style[1][3] < 255:
        continue
    placed = [m[0] * S, m[1] * S, m[2] * S, m[3] * S, m[4] * S + TX, m[5] * S + TY]
    shapes.append((style, paths, placed, lod, trans))

# the front and the side of the box
add('M5 34 L42 38 L42 61 L5 55 Z', grad((5, 36), (42, 60), 'd8a461', 'b57d40'), LINE)
add('M42 38 L59 30 L59 51 L42 61 Z', grad((43, 40), (59, 50), 'a06c35', '845425'), LINE)
# the tape down the front
add('M20 40 L28 41 L28 49 L26 47.5 L24 49 L22 47 L20 48 Z', solid('ecd9a8', 210))
# the flaps at the front and at the right, folded out
add('M5 34 L42 38 L39 45 L1 40 Z', grad((22, 34), (20, 44), 'efc98b', 'cd9a57'), LINE)
add('M42 38 L59 30 L63 36 L47 46 Z', grad((46, 36), (56, 44), 'd2a05f', 'ab763c'), LINE)

# ---- written as HVIF ----
def coord(v):
    v = min(192.0, max(-128.0, v))
    if v == int(v) and -32 <= v <= 95: return bytes([int(v) + 32])
    n = int(round((v + 128.0) * 102.0)) | 0x8000
    return bytes([n >> 8, n & 255])

def f24(v):
    i = struct.unpack('I', struct.pack('f', v))[0]
    e = ((i >> 23) & 255) - 127
    if e >= 32 or e < -32: return b'\0\0\0'
    n = (i >> 31) << 23 | (e + 32) << 17 | (i & 0x7fffff) >> 6
    return bytes([n >> 16, n >> 8 & 255, n & 255])

styles, paths = [], []
def index(items, what):
    if what not in items: items.append(what)
    return items.index(what)

body = b''
for style, ps, m, lod, trans in shapes:
    si = index(styles, style)
    pis = [index(paths, p) for p in ps]
    flags, extra = 0, b''
    if list(m) != IDENTITY: flags |= 2; extra += b''.join(f24(v) for v in m)
    if tuple(lod) != (0, 4):
        flags |= 8; extra += bytes([int(round(lod[0] * 63.75)), min(255, int(round(lod[1] * 63.75)))])
    if trans:
        flags |= 16; extra += bytes([len(trans)])
        for t in trans:
            if t[0] == 'stroke': extra += bytes([23, t[1] + 128, t[2] | t[3] << 4, t[4]])
            elif t[0] == 'contour': extra += bytes([21, t[1] + 128, t[2], t[3]])
            else: raise SystemExit(t)
    body += bytes([10, si, len(pis)] + pis + [flags]) + extra

out = b'ncif' + bytes([len(styles)])
for s in styles:
    if s[0] == 'c': out += bytes([1]) + bytes(s[1])
    else:
        _, kind, m, stops = s
        out += bytes([2, kind, 2, len(stops)]) + b''.join(f24(v) for v in m)
        out += b''.join(bytes([int(round(o * 255))]) + bytes(c) for o, c in stops)
out += bytes([len(paths)])
for closed, pts in paths:
    out += bytes([2 if closed else 0, len(pts)])
    for p, i, o in pts: out += b''.join(coord(v) for v in p + i + o)
out += bytes([len(shapes)]) + body

open(sys.argv[2] + '/ablyss_package_manager.hvif', 'wb').write(out)
defs, drawn = hvif2svg.svg(out, 'g')
open(sys.argv[2] + '/ablyss_package_manager.svg', 'w').write('<svg xmlns="http://www.w3.org/2000/svg" width="64" height="64" viewBox="0 0 64 64">\n<defs>%s</defs>\n%s\n</svg>\n' % (defs, drawn))
print('%d shapes, %d styles, %d paths, %d bytes' % (len(shapes), len(styles), len(paths), len(out)))
