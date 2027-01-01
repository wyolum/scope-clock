"""Ripple at the probe tips when both filters share a ground path with some resistance. Usage: python3 sim/ground_ohms.py
Tips are measured against the Pico's ground; all four capacitors go to a rail that reaches it through rg ohms."""
import numpy as np

T, V, C, RO, R, N = 512 / 150e6, 3.3, 100e-9, 40.0, 220.0, 512


def tips(dx, dy, rg, second=True, first=True):
    t, g = np.arange(N) / N, 1 / R
    S = np.fft.rfft([(t < dx) * V, (t < dy) * V], axis=1)
    out = np.zeros((2, S.shape[1]), complex)
    for h in range(1, S.shape[1]):
        # nodes x1 y1 x2 y2 rail
        w, A = 2j * np.pi * h / T, np.zeros((5, 5), complex)
        def link(a, b, y):
            A[a, a] += y; A[b, b] += y; A[a, b] -= y; A[b, a] -= y
        for a in (0, 1):
            link(a, a + 2, g)
            A[a, a] += 1 / (R + RO)
            A[a + 2, a + 2] += 1e-7
            link(a, 4, w * (C if first else 1e-15))
            link(a + 2, 4, w * (C if second else 1e-15))
        A[4, 4] += 1 / rg
        out[:, h] = np.linalg.solve(A, np.r_[S[:, h] / (R + RO), 0, 0, 0])[2:4]
    return np.fft.irfft(out, N, axis=1)


for name, kw in (("both stages", {}), ("no second capacitors", {"second": False})):
    for rg in (.05, 2, 4, 6, 8):
        x, y = tips(.18, .72, rg, **kw)
        print(f"{name:21} ground {rg:4} ohm: X {1e3 * np.ptp(x):5.0f} mV  Y {1e3 * np.ptp(y):5.0f} mV | X over one period:",
              " ".join("%4.0f" % (1e3 * v) for v in x[8::42]))
