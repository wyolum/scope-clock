"""Draw the wiring picture. Usage: python3 sim/draw_wiring.py"""
import os
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
from matplotlib.patches import Circle, FancyBboxPatch, Rectangle

INK, GND, XC, YC = "#222222", "#111111", "#d08a00", "#0b7fab"
fig, ax = plt.subplots(figsize=(15.5, 11.2), facecolor="white")

def wire(color, *pts, lw=3.4):
    ax.plot(*zip(*pts), color=color, lw=lw, solid_capstyle="round", solid_joinstyle="round", zorder=2)
def dot(x, y, color): ax.add_patch(Circle((x, y), .11, color=color, zorder=5))
def text(x, y, s, size=12, ha="center", va="center", color=INK, bold=False):
    ax.text(x, y, s, fontsize=size, ha=ha, va=va, color=color, fontweight="bold" if bold else "normal", zorder=8)
def resistor(x, y, below):
    ax.add_patch(FancyBboxPatch((x, y - .2), 1.3, .4, boxstyle="round,pad=0,rounding_size=.15", fc="#e3cc9c", ec=INK, lw=1.2, zorder=4))
    for dx, c in ((.25, "#c62020"), (.47, "#c62020"), (.69, "#7a4418"), (1.02, "#c9a227")):
        ax.add_patch(Rectangle((x + dx, y - .2), .11, .4, color=c, zorder=5))
    text(x + .65, y + (-.45 if below else .45), "220 ohm", 12)
def cap(x, y0, y1, color):
    """Film capacitor from the signal at y0 to the ground rail at y1."""
    m = (y0 + y1) / 2
    wire(color, (x, y0), (x, m)); wire(GND, (x, m), (x, y1))
    ax.add_patch(Rectangle((x - .42, m - .36), .84, .72, fc="#c8452e", ec=INK, lw=1.2, zorder=4))
    text(x, m, "100 nF", 10.5, color="white", bold=True)
    dot(x, y0, color); dot(x, y1, GND)

# Pico, USB at the top, seen from above
ax.add_patch(FancyBboxPatch((0, .1), 3.2, 10.2, boxstyle="round,pad=0,rounding_size=.15", fc="#1d6b3c", ec=INK, lw=1.5, zorder=1))
ax.add_patch(Rectangle((1.1, 9.85), 1, .75, fc="#c9c9c9", ec=INK, zorder=3))
text(1.6, 10.9, "USB to the Mac", 12)
text(1.6, 5.7, "Pico 2 W", 17, color="white", bold=True); text(1.6, 5.2, "seen from above", 11, color="white")
USED = {21: ("GP16", XC), 22: ("GP17", YC), 23: ("GND", GND), 18: (" ", GND)}
def pin_y(p): return .5 + .485 * (20 - p if p <= 20 else p - 21)
for p in range(1, 41):
    left = p <= 20
    x, y = (.2 if left else 3.0), pin_y(p)
    name, c = USED.get(p, ("", None))
    ax.add_patch(Circle((x, y), .13, fc=c or "#d9b64a", ec="white" if c else "#8a6d1c", lw=1.3, zorder=6))
    if name or p in (1, 20, 40):
        text(x + (.25 if left else -.25), y, (f"{p}  {name}" if left else f"{name}  {p}").strip(), 11.5, "left" if left else "right", color="white", bold=bool(name))

TOP, YS, XS, BOT, END = 7.9, 5.2, pin_y(21), -2.3, 12.6
# ground: pin 23 to the top rail, pin 18 to the bottom rail (all GND pins are joined inside the Pico)
wire(GND, (3.0, pin_y(23)), (3.95, pin_y(23)), (3.95, TOP), (END + 1.2, TOP), lw=4.5)
wire(GND, (.2, pin_y(18)), (-.75, pin_y(18)), (-.75, BOT), (END + 1.2, BOT), lw=4.5)
text(8.2, TOP + .33, "ground rail, from pin 23", 12.5); text(8.2, BOT - .35, "ground rail, from pin 18", 12.5)
text(-.42, pin_y(18) + .3, "GND", 11.5, bold=True)
# signals
for color, y, start, rail, below in ((YC, YS, 22, TOP, True), (XC, XS, 21, BOT, False)):
    if start == 22: wire(color, (3.0, pin_y(22)), (4.6, pin_y(22)), (4.6, y), (END, y))
    else: wire(color, (3.0, y), (END, y))
    resistor(5.2, y, below); cap(7.4, y, rail, color); resistor(8.3, y, below); cap(10.5, y, rail, color)
# probes
for color, y, rail, ch, axis in ((YC, YS, TOP, "CH2", "Y"), (XC, XS, BOT, "CH1", "X")):
    dot(END, y, color)
    ax.add_patch(plt.Polygon([(END + .1, y), (END + .75, y + .2), (END + .75, y - .2)], fc="#999", ec=INK, zorder=4))
    ax.add_patch(FancyBboxPatch((END + .75, y - .3), 1.7, .6, boxstyle="round,pad=0,rounding_size=.12", fc="#333", ec=INK, zorder=4))
    text(END + 1.6, y, f"{ch} probe", 12.5, color="white", bold=True)
    text(END + 1.6, y + (-.62 if rail > y else .62), f"{axis} signal, switch at 10X", 12, color=color, bold=True)
    dot(END + 1.2, rail, GND)
    wire("#666", (END + 1.2, rail), (END + 1.2, y + (.3 if rail > y else -.3)), lw=2.4)
    text(END + 1.35, (rail + y) / 2, f"{ch} ground clip", 12, "left", color="#444")
text(5.0, 9.85, "Scope clock wiring", 20, "left", bold=True)
text(5.0, 9.3, "Black = ground.  Blue = Y, GP17 to CH2.  Orange = X, GP16 to CH1.  A dot is a joint. No wires cross.", 12.5, "left")
text(5.0, 8.85, "Resistor bands: red, red, brown, gold. The resistors and film capacitors go in either way around.", 12.5, "left")
ax.set(xlim=(-1.2, 15.9), ylim=(-3, 11.2), aspect="equal"); ax.axis("off")
fig.savefig(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "2026-12-31_wiring.png"), dpi=110, bbox_inches="tight")
