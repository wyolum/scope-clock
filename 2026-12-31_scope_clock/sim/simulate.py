"""Check the PWM and filter choice, and draw what the scope should show.

Usage: python3 sim/simulate.py        (from the project folder)
Runs the real face.h, then solves the two-stage RC filter exactly between PWM edges.
"""
import os
import subprocess
import tempfile

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
V, C, RO = 3.3, 100e-9, 40.0      # volts, farads, a guess at the pin's own resistance
SYS, COUNTS = 150e6, 512


def frame(arg):
    exe = os.path.join(tempfile.gettempdir(), "scope_clock_frame")
    subprocess.run(["clang++", "-std=c++17", "-O2", "-Wall", "-Wextra", "-o", exe, os.path.join(HERE, "frame.cpp")], check=True)
    out = subprocess.run([exe, str(arg)], check=True, capture_output=True, text=True).stdout
    return np.array(out.split(), float).reshape(-1, 2)


def rc2(levels, counts, r1, r2, c=C, stages=2, sub=8):
    """Filter output volts, `sub` points per PWM period, second of two frames (settled).

    High for level/counts of each period, then low. Exact: matrix exponential per segment."""
    r1 += RO
    if stages == 1:
        A, B = np.array([[-1 / (r1 * c)]]), np.array([1 / (r1 * c)])
    else:
        A = np.array([[-(1 / r1 + 1 / r2) / c, 1 / (r2 * c)], [1 / (r2 * c), -1 / (r2 * c)]])
        B = np.array([1 / (r1 * c), 0])
    w, M = np.linalg.eig(A)
    Mi = np.linalg.inv(M)
    b = Mi @ B * V
    T = counts / SYS
    th = np.arange(1, sub + 1) * T / sub
    q = Mi @ np.full(len(B), levels[-1] / counts * V)      # modal state
    out = np.empty((len(levels), sub))
    for rep in range(2):
        for k, lv in enumerate(levels):
            ton = lv / counts * T
            e = np.exp(np.outer(th, w))
            on = np.minimum(th, ton)[:, None]
            # response of each mode to a pulse that is high during [0, ton)
            z = q * e + b / w * (np.exp(w * (th[:, None])) - np.exp(w * (th[:, None] - on)))
            out[k] = (z @ M.T)[:, -1].real
            q = z[-1]
    return out.ravel()


def report(name, xy, counts, r1, r2, stages=2):
    T = counts / SYS
    # ripple at the worst place, half scale, after settling
    rip = rc2(np.full(600, counts / 2), counts, r1, r2, stages=stages, sub=64)[-64 * 20:]
    x, y = (rc2(xy[:, i] * counts / COUNTS, counts, r1, r2, stages=stages) for i in (0, 1))
    ideal = xy / COUNTS * V
    # how far the filtered picture strays from the drawn line, and how short the tips fall
    pts = np.column_stack([x, y])[::8]
    d = np.array([np.min(np.hypot(*(ideal - p).T)) for p in pts[::4]])
    tips = np.array([np.min(np.hypot(*(pts - p).T)) for p in ideal[::20]])
    print(f"{name:34} PWM {1e-3 / T:6.1f} kHz  ripple {1e3 * np.ptp(rip):6.1f} mV pp  off the line, worst {1e3 * d.max():5.0f} mV"
          f"  missed tips, worst {1e3 * tips.max():5.0f} mV  pin peak {1e3 * 3.05 / (r1 + RO):4.0f} mA")
    return x, y


def screen(ax, x, y, title):
    """What the scope would plot: 24 ms at 250 kSa/s, 8 bits, 500 mV per division, as dots."""
    dt = COUNTS / SYS / 8
    t = np.arange(6000) / 250e3
    rng = np.random.default_rng(1)
    lsb = 0.5 / 25                       # 25 levels per division
    def adc(v):
        s = np.interp(t % (len(v) * dt), np.arange(len(v)) * dt, v) + rng.normal(0, 0.004, len(t))
        return (np.round((s - 1.65) / lsb) * lsb) / 0.5
    ax.set_facecolor("black")
    for g in range(-4, 5):
        ax.axhline(g, color="#333", lw=.6 if g else 1.2)
        ax.axvline(g, color="#333", lw=.6 if g else 1.2)
    ax.plot(adc(x), adc(y), ".", color="#ffe81a", ms=2.4, alpha=.55, mew=0)
    ax.set(xlim=(-4, 4), ylim=(-4, 4), xticks=[], yticks=[], aspect="equal")
    ax.set_title(title, fontsize=12)


if __name__ == "__main__":
    s = 10 * 3600 + 9 * 60 + 36          # 10:09:36
    xy = frame(s)
    hop = np.hypot(*np.diff(np.vstack([xy, xy[:1]]), axis=0).T) / COUNTS * V
    print(f"frame: {len(xy)} samples, {len(xy) * COUNTS / SYS * 1e3:.3f} ms, levels {xy.min():.0f} to {xy.max():.0f}; "
          f"jumps over 20 mV: {[round(float(h), 2) for h in hop[hop > .02]]} V")
    for name, counts, r1, r2, st in (
            ("1 stage 220", 512, 220, 0, 1), ("1 stage 1k", 512, 1000, 0, 1), ("2 stages 100 + 100", 512, 100, 100, 2),
            ("2 stages 220 + 100", 512, 220, 100, 2), ("2 stages 220 + 220, 8-bit PWM", 256, 220, 220, 2),
            ("2 stages 220 + 220, 10-bit PWM", 1024, 220, 220, 2), ("2 stages 330 + 330", 512, 330, 330, 2)):
        if counts == 512 or counts == 256:
            report(name, xy if counts == 512 else np.repeat(xy, 2, axis=0), counts, r1, r2, st)
        else:
            report(name, xy[::2], counts, r1, r2, st)
    x, y = report("CHOSEN: 2 stages 220 + 220", xy, COUNTS, 220, 220)
    un = frame("unset")
    ux, uy = report("same, time not set", un, COUNTS, 220, 220)
    fig, a = plt.subplots(1, 2, figsize=(12, 6.5), facecolor="white")
    screen(a[0], x, y, "Simulated scope screen at 10:09:36")
    screen(a[1], ux, uy, "Simulated: time never set")
    fig.text(.5, .02, "PWM, filter, 8-bit sampling and a little noise included. 500 mV per division, CH1 across, CH2 up.", ha="center", color="#555")
    fig.tight_layout(rect=(0, .04, 1, 1))
    fig.savefig(os.path.join(HERE, "..", "2026-12-31_simulated_screen.png"), dpi=130)
