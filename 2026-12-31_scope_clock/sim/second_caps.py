"""What ripple reaches the probes for different faults in the second pair of capacitors? Usage: python3 sim/second_caps.py
Nodes: x1 y1 (first stage), x2 y2 (probe tips). Probes: CH1 10X = 10M/12p, CH2 1X = 1M/100p."""
import numpy as np

T, V, C, RO, R = 512 / 150e6, 3.3, 100e-9, 40.0, 220.0
N = 512


def run(caps, dx, dy):
    """caps: 4x4 capacitance matrix. Steady ripple over one period from harmonics."""
    G = np.zeros((4, 4))
    for a, b in ((0, 2), (1, 3)):
        G[a, a] += 1 / R; G[b, b] += 1 / R; G[a, b] -= 1 / R; G[b, a] -= 1 / R
    G[0, 0] += 1 / (R + RO); G[1, 1] += 1 / (R + RO); G[2, 2] += 1e-7; G[3, 3] += 1e-6
    t = np.arange(N) / N
    src = np.array([(t < dx) * V, (t < dy) * V])
    S = np.fft.rfft(src, axis=1)
    out = np.zeros((4, S.shape[1]), complex)
    for h in range(1, S.shape[1]):
        out[:, h] = np.linalg.solve(G + 2j * np.pi * h / T * caps, np.array([S[0, h], S[1, h], 0, 0]) / (R + RO))
    return np.fft.irfft(out, N, axis=1)


def caps(first, second_to_ground, joined):
    c = np.diag([C, C, 12e-12, 100e-12])
    if second_to_ground:
        c[2, 2] += C; c[3, 3] += C
    if joined:                                    # 100 nF + 100 nF in series between the two tips
        for a, b, s in ((2, 2, 1), (3, 3, 1), (2, 3, -1), (3, 2, -1)):
            c[a, b] += s * C / 2
    return c


for name, c in (("second pair not there", caps(1, 0, 0)), ("second pair right", caps(1, 1, 0)), ("second pair joined, no ground", caps(1, 0, 1))):
    for dx, dy in ((.5, .5), (.8, .8), (.2, .8), (.5, .9)):
        r = run(c, dx, dy)
        x, y = r[2], r[3]
        print(f"{name:31} duty {dx:.1f} {dy:.1f}  X {1e3 * np.ptp(x):6.1f} mV  Y {1e3 * np.ptp(y):6.1f} mV"
              f"  together {1e3 * np.ptp((x + y) / 2):6.1f}  apart {1e3 * np.ptp(x - y):6.1f}")
