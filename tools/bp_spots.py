"""Pick test positions from a --mm2bp-scan file (terrain classes per 8x8 tile, columns every 8 px).

  python tools/bp_spots.py scan.txt            low tunnels (16 px gaps) with an open approach, ladders, water, ice, conveyors

A low tunnel is a run of columns where the free height between a floor and a ceiling is exactly 16 px (a slide fits,
Mega Man's 24 px stand does not), entered from a column with more headroom on the same floor line.
"""
import sys

rows = {}
for l in open(sys.argv[1]).read().splitlines()[1:]:
    x, r = l.split()
    rows[int(x, 16)] = r
xs = sorted(rows)


def solid(c):
    return c in '1567'


def spans(x):
    r, out, ty = rows[x], [], 0
    while ty < 30:
        if solid(r[ty]) or r[ty] == '3':
            ty += 1
            continue
        s = ty
        while ty < 30 and not (solid(r[ty]) or r[ty] == '3'):
            ty += 1
        if ty < 30 and solid(r[ty]):
            out.append((s * 8, ty * 8, (ty - s) * 8))   # (top of free run, floor y, height)
    return out


tunnels = []
for x in xs:
    for top, floor, h in spans(x):
        if h != 16 or top == 0:
            continue
        # a run of >= 6 columns with the same floor and height 16
        n = 0
        while x + 8 * n in rows and (top, floor, 16) in spans(x + 8 * n):
            n += 1
        prev = x - 8 in rows and any(f == floor and hh >= 32 for _, f, hh in spans(x - 8))
        if n >= 6 and prev:
            tunnels.append((x, floor, n * 8))
seen, out = set(), []
for t in tunnels:
    if (t[0] - 8, t[1]) in seen:
        seen.add((t[0], t[1]))
        continue
    seen.add((t[0], t[1]))
    out.append(t)
print('low tunnels (mouth x16, floor y, length px):')
for x, f, n in out[:12]:
    print(f'  x={x:#06x} floor={f} len={n}  -> stand at x={x - 40:#06x} (screen {(x - 40) >> 8}, x {(x - 40) & 255}), y={f - 12}')
for name, cls in (('ladder', '2'), ('water', '4'), ('ice', '7'), ('conveyor', '56'), ('spike', '3')):
    cols = sorted({x for x in xs if any(c in cls for c in rows[x])})
    print(name, len(cols), 'columns', ' '.join(f'{c:#06x}' for c in cols[:6]))
