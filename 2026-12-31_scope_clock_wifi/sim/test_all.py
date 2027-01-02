"""Test the Wi-Fi scope clock on the Mac and draw the results. Usage: python3 sim/test_all.py"""
import csv
import datetime as dt
import html.parser
import io
import os
import re
import subprocess
import sys
import tempfile
import zoneinfo

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "..", "2026-12-31_scope_clock", "sim"))
sys.dont_write_bytecode = True
from simulate import rc2  # noqa: E402  the filter model that matched the scope

zoneinfo.reset_tzpath(["/usr/share/zoneinfo"])      # macOS's own data: this Python carries an older copy
EXE = os.path.join(tempfile.mkdtemp(), "test")
subprocess.run(["clang++", "-std=c++17", "-O2", "-Wall", "-Wextra", "-o", EXE, os.path.join(HERE, "test.cpp")], check=True)
run = subprocess.run([EXE], capture_output=True, text=True)
lines = run.stdout.splitlines()
print("\n".join(l for l in lines if l[:2] not in ("Z|", "T|")))
ok = run.returncode == 0

# ---- zones against the Mac's own time zone data ----
UTC = dt.timezone.utc
off = lambda z, t: int(dt.datetime.fromtimestamp(t, UTC).astimezone(z).utcoffset().total_seconds())  # noqa: E731
rules = {int(l.split("|")[1]): [tuple(map(int, p.split())) for p in l.split("|")[2].split(",")] for l in lines if l.startswith("Z|")}
names = re.findall(r'\{"([^"]+)", (\d+), (?:true|false)\}', open(os.path.join(HERE, "..", "zones.h")).read())
A, B = 1798761600, 2398377600
wrong, tested, seen = [], 0, {}
for n, r in names:
    tr = rules[int(r)]
    z = zoneinfo.ZoneInfo(n)
    key = (open("/usr/share/zoneinfo/" + n, "rb").read(), r)
    if key not in seen:
        at = np.array([t for t, _ in tr])
        ts = sorted(set(range(A, B, 86400 * 2)) | {t + d for t, _ in tr[1:] for d in (-1, 0)})
        got = [tr[i][1] for i in np.searchsorted(at, ts, side="right") - 1]
        seen[key] = [t for t, g in zip(ts, got) if off(z, t) != g]
        tested += len(ts)
    if seen[key]:
        wrong.append((n, dt.datetime.fromtimestamp(seen[key][0], UTC).isoformat()))
print(f"zones: {len(names)} names, {tested} moments from 2027 to 2045 compared, {len(wrong)} zones wrong {wrong[:8]}")
ok &= not wrong


class Tags(html.parser.HTMLParser):
    def __init__(self):
        super().__init__()
        self.names, self.options = [], 0

    def handle_starttag(self, tag, attrs):
        self.names += [v for k, v in attrs if k == "name" and tag in ("input", "select", "button")]
        self.options += tag == "option"


for p, want in (("page", ["pick", "other", "pass", "zone"]), ("status", ["show"] * 4 + ["file", "fps", "zone"])):
    text = subprocess.run([EXE, p], capture_output=True, text=True, check=True).stdout
    t = Tags()
    t.feed(text)
    good = t.names == want
    ok &= good
    print(f"{p} page: {len(text)} bytes, fields {t.names}, {t.options} options", "ok" if good else "WRONG")

# ---- the views to pick from ----
def screen(args):
    """What the scope shows: 24 ms through the filters, as dots."""
    xy = np.array(subprocess.run([EXE, *args], capture_output=True, text=True, check=True).stdout.split(), float).reshape(-1, 2)
    x, y = (rc2(np.tile(xy[:, k], 3), 512, 220, 220) for k in (0, 1))
    window = round(len(x) * 0.024 / (3 * len(xy) * 512 / 150e6))
    x, y = x[-window:], y[-window:]
    img, rng = np.zeros((480, 480)), np.random.default_rng(1)
    px = [np.round(239.5 + s * (np.repeat(v, 3) + rng.normal(0, .004, 3 * len(v)) - 1.65) / .4 * 60).astype(int) for v, s in ((x, 1), (y, -1))]
    img[np.clip(px[1], 0, 479), np.clip(px[0], 0, 479)] = 1
    return np.dstack([img, img, img * 0])


fig, axes = plt.subplots(3, 4, figsize=(16, 12.6), facecolor="white")
for row, (title, views) in zip(axes, (("Clock", [[str(h * 3600 + m * 60 + s)] for h, m, s in ((10, 9, 36), (1, 30, 0), (6, 0, 15), (12, 45, 50))]),
                                      ("Globe", [["globe", str(k / 4)] for k in range(4)]), ("Tesseract", [["tesseract", str(k / 8)] for k in range(4)]))):
    for ax, v in zip(row, views):
        ax.imshow(screen(v), interpolation="nearest")
        ax.set(xticks=[], yticks=[])
    row[0].set_ylabel(title, fontsize=18)
fig.suptitle("The three views, simulated from the Pico's own code and the filters", fontsize=18)
fig.tight_layout()
fig.savefig(os.path.join(HERE, "..", "2027-01-02_three_views_simulated.png"), dpi=75)

# ---- drawings from CSV ----
def reference(data):
    """What a CSV file should turn into, worked out separately: [picture, x, y, draw] rows, fitted to -1 to 1."""
    rows = [[c.strip() for c in r] for r in csv.reader(io.StringIO(data.decode("utf-8-sig"), newline=""))]
    rows = [r for r in rows if any(r) and not r[0].startswith("#")]
    try:
        float(rows[0][1])
        names = [["x", "y"], ["frame", "x", "y"], ["frame", "x", "y", "draw"]][len(rows[0]) - 2]
    except ValueError:
        names = [c.lower() for c in rows.pop(0)]
    d = [dict(zip(names, r)) for r in rows]
    f = [r.get("frame") for r in d]
    n = np.cumsum([0] + [a != b for a, b in zip(f, f[1:])])
    p = np.array([[float(r["x"]), float(r["y"])] for r in d])
    if abs(p).max() > 1:
        lo, hi = p.min(0), p.max(0)
        p = (p - (lo + hi) / 2) / ((hi - lo).max() / 2)
    return np.column_stack([n, p, [r.get("draw", "1").lower() in ("1", "1.0", "true", "yes") for r in d]])


t = np.linspace(0, 2 * np.pi, 201)
rows = lambda *c: "".join(",".join(f"{v:.9g}" for v in r) + "\n" for r in zip(*c)).encode()  # noqa: E731
knot = b"frame,x,y\n" + b"".join(rows(np.full(201, k), (np.sin(t) + 2 * np.sin(2 * t)) / 3.2 * np.cos(a) - np.sin(3 * t) / 3.2 * np.sin(a), (np.cos(t) - 2 * np.cos(2 * t)) / 3.2)
                                  for k, a in enumerate(np.linspace(0, 2 * np.pi, 41)[:-1]))
example = lambda n: open(os.path.join(HERE, "..", "examples", n), "rb").read()  # noqa: E731
GOOD = (("heart.csv: a still", example("heart.csv"), 0), ("cube.csv: draw 0 travels", example("cube.csv"), 15), ("An animated knot", knot, 6), ("No header row", rows(np.cos(t), np.sin(2 * t)), 0),
        ("Too large, so scaled to fit", rows(300 + 200 * np.cos(t), 50 + 80 * np.sin(t)), 0), ("A map track, small steps", rows(-73.98 + 1e-3 * np.cos(3 * t), 40.75 + 1e-3 * np.sin(2 * t)), 0),
        ("Excel: marks, quotes, CRLF", b'\xef\xbb\xbf"Y","note","X"\r\n' + b"".join(b'"%.3f","a, b",%.3f\r\n' % (b, a) for a, b in ((-1, -1), (1, -1), (0, .8), (-1, -1))), 0),
        ("Comments, blanks, old Mac ends", b"# a star\rx,y\r\r" + rows(np.sin(4 * np.pi / 5 * np.arange(6)), np.cos(4 * np.pi / 5 * np.arange(6))).replace(b"\n", b"\r"), 0))
BAD = (("A word for a number", b"x,y\n0,0\n1,0\n0.5,abc\n", 'Line 4 has "abc" for y, which isn\'t a number.'),
       ("A missing value", b"x,y\n0,0\n,1\n", "Line 3 has no x."),
       ("A short line", b"frame,x,y\n0,0,0\n0,1\n", "Line 3 has 2 columns, not 3 like the first line."),
       ("Semicolons", b"x;y\n0;0\n", "Line 1 has only one column. The columns must be x,y or frame,x,y or frame,x,y,draw, with commas between them."),
       ("The wrong header", b"time,volts\n0,1\n", "Line 1 is a header row without both x and y. The columns must be x,y or frame,x,y or frame,x,y,draw, with commas between them."),
       ("draw is 2", b"0,0,0,1\n0,1,1,2\n", 'Line 2 has "2" for draw, which must be 0 or 1.'),
       ("Not finite", b"0,0\n1,nan\n", 'Line 2 has "nan" for y, which isn\'t a number.'),
       ("Huge", b"0,0\n1,1e99\n", 'Line 2 has "1e99" for y, which is too large.'),
       ("A one-point picture", b"0,0,0\n0,1,1\n1,0,0\n2,1,1\n2,0,0\n", "Line 4 starts a new picture, but the one before it has only 1 point. Each needs at least 2."),
       ("One point at the end", b"0,0,0\n0,1,1\n1,0,0\n", "The last picture has only 1 point. Each needs at least 2."),
       ("All one point", b"5,5\n5,5\n", "Every point is the same, so there is nothing to draw."),
       ("Empty", b"", "That file has no points in it."),
       ("Only a header", b"x,y\n", "That file has no points in it."),
       ("Too many points", b"0.5,0\n0,1\n" * 75000 + b"1,1\n", "Line 150001 is point 150,001. The most the Pico can keep is 150,000."),
       ("A very long line", b"0,0\n1," + b"1" * 500, "Line 2 is too long. The most is 400 characters."),
       ("A picture file", b"\x89PNG\r\n\x1a\n\0\0\0\rIHDR", "Line 1 has only one column. The columns must be x,y or frame,x,y or frame,x,y,draw, with commas between them."),
       ("A UTF-16 file", "x,y\n0,0\n".encode("utf-16"), "That isn't a plain CSV text file. If it came from a spreadsheet, export it as CSV (UTF-8)."))
name = os.path.join(os.path.dirname(EXE), "test.csv")


def read_as(data, piece, picture=-1):
    open(name, "wb").write(data)
    return subprocess.run([EXE, "csv", name, str(piece), str(picture)], capture_output=True, text=True)


fig, axes = plt.subplots(2, 4, figsize=(16, 13.5), facecolor="white")
for ax, (title, data, k) in zip(axes.flat, GOOD):
    want, worst = reference(data), 0
    for piece in (1436, 11):
        r = read_as(data, piece)
        got = np.array(r.stdout.split(), float).reshape(-1, 4) if r.returncode == 0 else np.zeros((0, 4))
        same = got.shape == want.shape and (got[:, [0, 3]] == want[:, [0, 3]]).all() and abs(got - want).max() < 2e-4
        worst = max(worst, abs(got - want).max()) if got.shape == want.shape else np.inf
        ok &= bool(same)
    print(f"CSV, {title}: {len(want)} points, at most {worst:.6f} off", "ok" if same else "WRONG " + r.stdout[:200])
    ax.imshow(screen(["csv", name, "1436", str(k)]), interpolation="nearest")
    ax.set(xticks=[], yticks=[])
    ax.set_title(title, fontsize=14)
fig.subplots_adjust(left=.01, right=.99, top=.94, bottom=.40, wspace=.04, hspace=.1)
fig.suptitle("Draw from CSV, simulated from the Pico's own code and the filters", fontsize=18, y=.985)
fig.text(.02, .37, "Files it refuses, and what the page says", fontsize=15, fontweight="bold")
for i, (title, data, want) in enumerate(BAD):
    good = all(read_as(data, p).stdout.strip() == want and read_as(data, p).returncode == 4 for p in (1436, 1000))
    ok &= good
    print(f"CSV refused, {title}:", "ok" if good else "WRONG " + read_as(data, 1436).stdout[:200])
    fig.text(.02, .345 - .0198 * i, title, fontsize=11.5)
    fig.text(.17, .345 - .0198 * i, want, fontsize=11.5, color="#333" if good else "red")
fig.savefig(os.path.join(HERE, "..", "2027-01-02_csv_tests.png"), dpi=80)
plt.close(fig)

# ---- the picture ----
fig = plt.figure(figsize=(16, 16.5), facecolor="white")
gs = fig.add_gridspec(3, 4, height_ratios=[1.02, 1.0, 1.1], hspace=.27, wspace=.12, left=.05, right=.98, top=.915, bottom=.045)
fig.text(.05, .968, "Scope clock with Wi-Fi: tests on the Mac, before loading", fontsize=20, fontweight="bold")
fig.text(.05, .948, "All panels come from the Pico's own code. " + ("All checks passed." if ok else "SOME CHECKS FAILED."), fontsize=13, color="#444")
for i, (arg, title) in enumerate((("unset", "Time not set, joining Wi-Fi"), ("join", "Setup: join this hotspot"),
                                  ("open", "A phone has joined: open this page"), (str(10 * 3600 + 9 * 60 + 36), "Time set"))):
    xy = np.array(subprocess.run([EXE, arg], capture_output=True, text=True, check=True).stdout.split(), float).reshape(-1, 2)
    x, y = (rc2(xy[:, k], 512, 220, 220) for k in (0, 1))
    img = np.zeros((240, 240))
    rng = np.random.default_rng(1)
    px = [np.round(119.5 + s * (np.repeat(v, 3) + rng.normal(0, .004, 3 * len(v)) - 1.65) / .4 * 30).astype(int) for v, s in ((x, 1), (y, -1))]
    img[np.clip(px[1], 0, 239), np.clip(px[0], 0, 239)] = 1
    ax = fig.add_subplot(gs[0, i])
    ax.imshow(np.dstack([img, img, img * 0]), interpolation="nearest")
    ax.set(xticks=[], yticks=[])
    ax.set_title(title, fontsize=12.5)
zones = (("America/New_York", "US Eastern", 2027), ("Europe/London", "London", 2027), ("Australia/Sydney", "Sydney, south of the equator", 2027),
         ("America/Phoenix", "Phoenix, no daylight saving", 2027))
rule_of = {n: int(r) for n, r in names}
for i, (n, title, year) in enumerate(zones):
    ax = fig.add_subplot(gs[1, i])
    lo, hi = (int(dt.datetime(y, 1, 1, tzinfo=UTC).timestamp()) for y in (year, year + 1))
    tr = rules[rule_of[n]]
    o = [v for t, v in tr if t <= lo][-1]
    inside = [(t, v) for t, v in tr if lo < t < hi]
    ts, vs = [lo] + [t for t, _ in inside] + [hi], [o] + [v for _, v in inside]
    day = lambda t: (t - lo) / 86400  # noqa: E731
    ax.step([day(t) for t in ts], [v / 3600 for v in vs + vs[-1:]], where="post", color="#257de0", lw=2.5, label="clock's code")
    dd = np.arange(lo + 43200, hi, 86400 * 9)
    ax.plot(day(dd), [off(zoneinfo.ZoneInfo(n), int(t)) / 3600 for t in dd], "o", ms=5, color="#f47230", label="Mac's zone data", zorder=3)
    mid = (min(vs) + max(vs)) / 7200
    ax.set(xlim=(0, 365), ylim=(mid - 2.3, mid + 2.3), xticks=[0, 90, 181, 273], xticklabels=["Jan", "Apr", "Jul", "Oct"])
    ax.set_yticks(sorted({v / 3600 for v in vs}))
    ax.set_title(title, fontsize=12.5)
    ax.grid(color="#e4e4e0")
    ax.spines[["top", "right"]].set_visible(False)
    if i == 0:
        ax.set_ylabel("hours from UTC, 2027")
        ax.legend(frameon=False, loc="upper right", fontsize=10)
    text, prev = [], o
    for t, v in inside:
        loc = lambda q, s: (dt.datetime.fromtimestamp(q, UTC) + dt.timedelta(seconds=s))  # noqa: E731
        text.append(f"{loc(t, prev):%b %-d}:  {loc(t - 1, prev):%H:%M:%S} then {loc(t, v):%H:%M:%S}")
        prev = v
    ax.text(182, mid - 1.75, "\n".join(text) or "no changes all year", ha="center", va="center", fontsize=11)
ax = fig.add_subplot(gs[2, :])
rows = {}
for l in lines:
    if l.startswith("T|"):
        _, n, m, st, ts = l.split("|")
        rows.setdefault(n, []).append((float(m), int(st), int(ts)))
shown = [n for n in rows if "26 hours" not in n and n != "Radio test"]
color = {1: "#c9c9c9", 2: "#257de0", 3: "#f47230"}
for i, n in enumerate(shown):
    for (a, st, ts), (b, _, _) in zip(rows[n], rows[n][1:]):
        ax.barh(-i, b - a, left=a, height=.42, color=color.get(st, "white"), edgecolor="white", linewidth=.5)
        ax.barh(-i - .33, b - a, left=a, height=.13, color="#333" if ts else "white")
ax.set(yticks=[-i for i in range(len(shown))], yticklabels=[n.replace(", ", ",\n", 1) if len(n) > 32 else n for n in shown], xlim=(0, 40), xlabel="minutes after power-up")
ax.tick_params(axis="y", length=0, labelsize=11.5)
ax.spines[["top", "right", "left"]].set_visible(False)
ax.legend([plt.Rectangle((0, 0), 1, 1, color=c) for c in (color[1], color[2], color[3], "#333")],
          ["trying the saved Wi-Fi", "connected", "hotspot open", "thin bar: time is set"], ncol=4, frameon=False, loc="lower center", bbox_to_anchor=(.42, 1.0), fontsize=12)
b = ax.get_position()
ax.set_position([.22, b.y0, .76, b.height - .01])
fig.savefig(os.path.join(HERE, "..", "2026-12-31_wifi_clock_tests.png"), dpi=100)
print("ALL PASSED" if ok else "FAILED")
sys.exit(not ok)
