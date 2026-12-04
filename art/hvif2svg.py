"""Turns a Haiku vector icon (HVIF) into SVG elements, following Haiku's FlatIconImporter."""
import struct, sys

class R:
    def __init__(s, d): s.d, s.i = d, 0
    def u8(s): s.i += 1; return s.d[s.i - 1]
    def take(s, n): s.i += n; return s.d[s.i - n:s.i]
    def coord(s):
        v = s.u8()
        return (((v & 127) << 8) | s.u8()) / 102.0 - 128.0 if v & 128 else v - 32.0
    def f24(s):
        b = s.take(3); v = b[0] << 16 | b[1] << 8 | b[2]
        if v == 0: return 0.0
        return struct.unpack('f', struct.pack('I', (v >> 23) << 31 | (((v & 0x7e0000) >> 17) - 32 + 127) << 23 | (v & 0x1ffff) << 6))[0]

def color(r, alpha, gray):
    if gray:
        g = r.u8(); return (g, g, g, r.u8() if alpha else 255)
    c = tuple(r.take(3)); return c + (r.u8() if alpha else 255,)

def parse(data):
    r = R(data); assert r.take(4) == b'ncif'
    styles = []
    for _ in range(r.u8()):
        t = r.u8()
        if t == 2:
            kind, flags, n = r.u8(), r.u8(), r.u8()
            m = [r.f24() for _ in range(6)] if flags & 2 else [1, 0, 0, 1, 0, 0]
            stops = [(r.u8() / 255.0, color(r, not flags & 4, flags & 16)) for _ in range(n)]
            styles.append(('g', kind, m, stops))
        else:
            styles.append(('c', color(r, t in (1, 4), t in (4, 5))))
    paths = []
    for _ in range(r.u8()):
        flags, n = r.u8(), r.u8(); pts = []
        if flags & 8:
            for _ in range(n):
                p = (r.coord(), r.coord()); pts.append((p, p, p))
        elif flags & 4:
            cmds = r.take((n + 3) // 4); last = (0, 0)
            for k in range(n):
                c = cmds[k // 4] >> (k % 4 * 2) & 3
                if c == 0: p = (r.coord(), last[1]); pts.append((p, p, p))
                elif c == 1: y = r.coord(); p = (last[0], y); pts.append((p, p, p))
                elif c == 2: p = (r.coord(), r.coord()); pts.append((p, p, p))
                else:
                    p = (r.coord(), r.coord()); i = (r.coord(), r.coord()); o = (r.coord(), r.coord()); pts.append((p, i, o))
                last = p
        else:
            for _ in range(n):
                p = (r.coord(), r.coord()); i = (r.coord(), r.coord()); o = (r.coord(), r.coord()); pts.append((p, i, o)); 
        paths.append((bool(flags & 2), pts))
    shapes = []
    for _ in range(r.u8()):
        assert r.u8() == 10
        style, n = r.u8(), r.u8(); use = [r.u8() for _ in range(n)]; flags = r.u8()
        m = [1, 0, 0, 1, 0, 0]; lod = (0, 4); trans = []
        if flags & 2: m = [r.f24() for _ in range(6)]
        elif flags & 32: m = [1, 0, 0, 1, r.coord(), r.coord()]
        if flags & 8: lod = (r.u8() / 63.75, r.u8() / 63.75)
        if flags & 16:
            for _ in range(r.u8()):
                t = r.u8()
                if t == 20: trans.append(('affine', struct.unpack('<6f', bytes(r.take(24)))))
                elif t == 21: trans.append(('contour', r.u8() - 128, r.u8(), r.u8()))
                elif t == 23: w, o, ml = r.u8() - 128, r.u8(), r.u8(); trans.append(('stroke', w, o & 15, o >> 4, ml))
                else: raise SystemExit('transformer %d' % t)
        shapes.append((styles[style], [paths[k] for k in use], m, lod, trans))
    assert r.i == len(data)
    return shapes

def f(v): return ('%.3f' % v).rstrip('0').rstrip('.')
def pt(p): return f(p[0]) + ' ' + f(p[1])

def svg(data, prefix, scale=2.0):
    defs, body = [], []
    for n, (style, paths, m, lod, trans) in enumerate(parse(data)):
        if not (lod[0] <= scale and (scale <= lod[1] or lod[1] >= 3.99)): continue
        d = ''
        for closed, pts in paths:
            d += 'M' + pt(pts[0][0])
            for a, b in zip(pts, pts[1:] + (pts[:1] if closed else [])):
                d += 'C%s %s %s' % (pt(a[2]), pt(b[1]), pt(b[0]))
            if closed: d += 'Z'
        if style[0] == 'c':
            c = style[1]; paint = '#%02x%02x%02x' % c[:3]; opacity = c[3] / 255.0
        else:
            _, kind, gm, stops = style; gid = '%s%d' % (prefix, n); opacity = 1
            s = ''.join('<stop offset="%s" stop-color="#%02x%02x%02x" stop-opacity="%s"/>' % ((f(o),) + c[:3] + (f(c[3] / 255.0),)) for o, c in stops)
            tm = 'matrix(%s)' % ' '.join('%.6f' % v for v in gm)
            if kind == 0: defs.append('<linearGradient id="%s" gradientUnits="userSpaceOnUse" x1="-64" y1="0" x2="64" y2="0" gradientTransform="%s">%s</linearGradient>' % (gid, tm, s))
            else: defs.append('<radialGradient id="%s" gradientUnits="userSpaceOnUse" cx="0" cy="0" r="64" gradientTransform="%s">%s</radialGradient>' % (gid, tm, s))
            paint = 'url(#%s)' % gid
        attrs = 'fill="%s" fill-opacity="%s"' % (paint, f(opacity))
        for t in trans:
            if t[0] == 'stroke':
                attrs = 'fill="none" stroke="%s" stroke-opacity="%s" stroke-width="%s" stroke-linejoin="%s" stroke-linecap="%s"' % (paint, f(opacity), f(t[1]), {2: 'round', 3: 'bevel'}.get(t[2], 'miter'), {1: 'square', 2: 'round'}.get(t[3], 'butt'))
            elif t[0] == 'contour' and t[1] > 0:
                attrs += ' stroke="%s" stroke-width="%s" stroke-linejoin="round" stroke-opacity="%s"' % (paint, f(t[1]), f(opacity))
            else: print('note: transformer', t, file=sys.stderr)
        body.append('<path d="%s" %s transform="matrix(%s)"/>' % (d, attrs, ' '.join('%.6f' % v for v in m)))
    return ''.join(defs), '\n'.join(body)

if __name__ == '__main__':
    defs, body = svg(open(sys.argv[1], 'rb').read(), 'p')
    print('<svg xmlns="http://www.w3.org/2000/svg" width="512" height="512" viewBox="0 0 64 64"><defs>%s</defs>\n%s\n</svg>' % (defs, body))
