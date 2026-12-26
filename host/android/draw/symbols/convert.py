# Convert Fluent SVG files to compact relative integer path data on a 1200 grid.
# usage: python3 -I convert.py svgfile  -> prints path data
import re, sys

NARGS = {'m': 2, 'l': 2, 'h': 1, 'v': 1, 'c': 6, 's': 4, 'q': 4, 't': 2, 'a': 7, 'z': 0}

def tokenize(d):
    i, n = 0, len(d)
    num = re.compile(r'[+-]?(?:\d+\.?\d*|\.\d+)(?:[eE][+-]?\d+)?')
    out = []
    cmd = None; argi = 0
    while i < n:
        ch = d[i]
        if ch in ' ,\t\r\n':
            i += 1; continue
        if ch.isalpha():
            out.append(ch); cmd = ch.lower(); argi = 0; i += 1; continue
        # arc flags may be written as single digits without separators
        if cmd == 'a' and argi % 7 in (3, 4) and ch in '01':
            out.append(float(ch)); argi += 1; i += 1; continue
        m = num.match(d, i)
        if not m:
            raise ValueError('bad path at %d: %r' % (i, d[i:i+20]))
        out.append(float(m.group())); argi += 1; i = m.end()
    return out

def to_abs_segments(d):
    """Yield (cmd_lower, [absolute params]) with points absolute (float)."""
    toks = tokenize(d)
    segs = []
    cx = cy = sx = sy = 0.0
    i = 0; cmd = None
    while i < len(toks):
        t = toks[i]
        if isinstance(t, str):
            cmd = t; i += 1
            if cmd in 'zZ':
                segs.append(('z', [])); cx, cy = sx, sy
                continue
        elif cmd is None:
            raise ValueError('number before command')
        lc = cmd.lower(); rel = cmd.islower(); k = NARGS[lc]
        a = toks[i:i+k]; i += k
        if len(a) < k or any(isinstance(x, str) for x in a):
            raise ValueError('short args for ' + cmd)
        if lc == 'h':
            x = a[0] + (cx if rel else 0); segs.append(('h', [x])); cx = x
        elif lc == 'v':
            y = a[0] + (cy if rel else 0); segs.append(('v', [y])); cy = y
        elif lc == 'a':
            x = a[5] + (cx if rel else 0); y = a[6] + (cy if rel else 0)
            segs.append(('a', [a[0], a[1], a[2], a[3], a[4], x, y])); cx, cy = x, y
        else:
            p = []
            for j in range(0, k, 2):
                p += [a[j] + (cx if rel else 0), a[j+1] + (cy if rel else 0)]
            segs.append((lc, p)); cx, cy = p[-2], p[-1]
            if lc == 'm':
                sx, sy = cx, cy
                cmd = 'l' if rel else 'L'   # implicit lineto after moveto
    return segs

def fmt_num(v):
    v = int(v)
    return str(v)

def emit(segs, scale):
    R = lambda v: int(round(v * scale + 0.0))  # round half away? python rounds half-even; fine
    out = []
    cx = cy = sx = sy = 0  # in rounded integer space
    last = None
    def put(cmd, nums):
        nonlocal last
        s = ''
        if cmd != last or cmd in 'mz':
            s += cmd
            first = True
        else:
            first = False
        for v in nums:
            t = str(v)
            if first:
                s += t; first = False
            else:
                s += t if t.startswith('-') else ' ' + t
        out.append(s); last = cmd
    for c, p in segs:
        if c == 'z':
            put('z', []); cx, cy = sx, sy; last = 'z'; continue
        if c == 'h':
            x = R(p[0]); put('h', [x - cx]); cx = x
        elif c == 'v':
            y = R(p[0]); put('v', [y - cy]); cy = y
        elif c == 'a':
            x, y = R(p[5]), R(p[6])
            rx, ry = abs(R(p[0])), abs(R(p[1]))
            rot = p[2]; rot = int(rot) if rot == int(rot) else round(rot, 2)
            put('a', [rx, ry, rot, int(p[3]), int(p[4]), x - cx, y - cy]); cx, cy = x, y
        else:
            pts = [R(v) for v in p]
            rel = []
            for j in range(0, len(pts), 2):
                rel += [pts[j] - cx, pts[j+1] - cy]
            put(c, rel); cx, cy = pts[-2], pts[-1]
            if c == 'm':
                sx, sy = cx, cy
                last = 'm*'  # following implicit pairs would be l; force explicit letter
    return ''.join(out)

def convert_file(path):
    s = open(path).read()
    vb = re.search(r'viewBox="([^"]+)"', s).group(1).split()
    assert float(vb[0]) == 0 and float(vb[1]) == 0 and vb[2] == vb[3], vb
    scale = 1200 / float(vb[2])
    ds = re.findall(r'<path[^>]*\sd="([^"]+)"', s)
    assert ds
    return emit(to_abs_segments(' '.join(ds)), scale)

if __name__ == '__main__':
    for f in sys.argv[1:]:
        print(convert_file(f))
