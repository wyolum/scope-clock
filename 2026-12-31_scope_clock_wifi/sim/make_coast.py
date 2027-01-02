# Writes coast.h in the current folder. Usage: python3 sim/make_coast.py land-110m.json
# From Natural Earth 1:110m land (public domain): land-110m.json in the npm package world-atlas@2.
import json, math, sys
T = json.load(open(sys.argv[1])); s, t = T['transform']['scale'], T['transform']['translate']
arcs = []
for a in T['arcs']:
    x = y = 0; out = []
    for dx, dy in a: x += dx; y += dy; out.append((x*s[0]+t[0], y*s[1]+t[1]))
    arcs.append(out)
def xyz(p):
    a, b = map(math.radians, p); return (math.cos(b)*math.cos(a), math.cos(b)*math.sin(a), math.sin(b))
def rings(g):
    if g['type'] == 'GeometryCollection':
        for q in g['geometries']: yield from rings(q)
    else:
        for poly in ([g['arcs']] if g['type'] == 'Polygon' else g['arcs']):
            for r in poly: yield [p for i in r for p in (arcs[i] if i >= 0 else arcs[~i][::-1])]
edge = lambda p: abs(p[0]) > 179.9 or p[1] < -89
pieces = []
for r in rings(T['objects']['land']):
    run = [r[0]]
    for a, b in zip(r, r[1:]):
        if edge(a) and edge(b):                                     # the map's own border is not a coast
            if len(run) > 1: pieces.append(run)
            run = [b]
        else: run.append(b)
    if len(run) > 1: pieces.append(run)
near = lambda a, b: math.dist(xyz(a), xyz(b)) < 1e-3
loops = []
while pieces:                                                       # sew the pieces back together across the border
    c = pieces.pop(0)
    while not near(c[0], c[-1]):
        for i, q in enumerate(pieces):
            if near(c[-1], q[0]) or near(c[-1], q[-1]):
                q = pieces.pop(i); c += (q if near(c[-1], q[0]) else q[::-1])[1:]; break
        else:
            size = sum(math.dist(xyz(a), xyz(b)) for a, b in zip(c, c[1:]))
            if size > .1: sys.exit(f'a coast does not close: starts {c[0]}, ends {c[-1]}, length {size:.2f}')
            print('skipped a speck cut by the map border at', tuple(round(v) for v in c[0])); break
    if not near(c[0], c[-1]): continue
    c[-1] = c[0]; loops.append(c)
def area(c):                                                        # of the flat polygon, as a part of the sphere
    P = list(map(xyz, c)); v = [sum(p[(i+1)%3]*q[(i+2)%3]-p[(i+2)%3]*q[(i+1)%3] for p, q in zip(P, P[1:])) for i in range(3)]
    return math.hypot(*v)/2
loops.sort(key=area, reverse=True)
# The grid is what the beam travels on, so land is kept only if a grid line runs through it: no jumps.
LONS, LATS = range(0, 180, 30), (-30, 0, 30, 60)
crosses = lambda v, m: any((a-m)*(b-m) <= 0 and abs(a-b) < 180 for a, b in zip(v, v[1:]))
on_grid = lambda c: any(crosses([p[1] for p in c], m) for m in LATS) or any(crosses([p[0] for p in c], m) for m in range(-180, 181, 30))
big = [c for c in loops if area(c) > .003]
keep = [c for c in big if on_grid(c)]
for c in big: print('area %.3f' % area(c), 'at', tuple(round(v) for v in c[len(c)//2]), '' if c in keep else 'LEFT OUT, no grid line through it')
runs = []
for r in keep:
    run = [r[0]]
    for p in r[1:]:
        d = math.dist(xyz(run[-1]), xyz(p))
        if d < .012 and p is not r[-1]: continue
        n = math.ceil(d/.06); A, B = xyz(run[-1]), xyz(p)
        for j in range(1, n):
            q = [u+(v-u)*j/n for u, v in zip(A, B)]; run.append((math.degrees(math.atan2(q[1], q[0])), math.degrees(math.atan2(q[2], math.hypot(q[0], q[1])))))
        run.append(p)
    runs.append(run)
GRID = 3                                                            # degrees between points
TOP = 78                                                            # the meridians stop at this ring, so they don't pile up at the pole
for k, m in enumerate(LONS):                                        # down one side, up the other, and back round half the ring
    ring = range(180, 0, -GRID) if k % 2 else range(-180, 0, GRID)
    runs.append([(m, v) for v in range(TOP, -90, -GRID)] + [(m+180, v) for v in range(-90, TOP, GRID)] + [(m+v, TOP) for v in ring] + [(m, TOP)])
runs += [[(v, m) for v in range(0, 361, GRID)] for m in LATS]
n = sum(map(len, runs))
with open('coast.h', 'w') as f:
    f.write('// Made by make_coast.py from Natural Earth 1:110m land (public domain).\n// Longitude, latitude in hundredths of a degree, one closed loop after another:\n// the land first, then the grid lines.\n#pragma once\n#include <stdint.h>\n')
    f.write(f'const int COAST_RUNS = {len(runs)}, COAST_POINTS = {n};\nconst uint16_t COAST_LEN[COAST_RUNS] = {{{",".join(str(len(r)) for r in runs)}}};\nconst int16_t COAST[COAST_POINTS][2] = {{\n')
    for r in runs: f.write(','.join('{%d,%d}' % (round(((a+180)%360-180)*100), round(b*100)) for a, b in r) + ',\n')
    f.write('};\n')
print(len(runs), 'runs,', n, 'points')
