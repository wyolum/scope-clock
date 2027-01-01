"""Look closely at X and Y for a few seconds from XY mode, then go back. Usage: python3 look_close.py
Saves one picture of both channels and CH1 traces, slow (XY view, 24 ms) and fast (24 us)."""
import datetime
import json
import os
import time

import scope_xy as x

s = x.Scope()
ask = s.ask


def trace():
    pre = [float(v) for v in ask(":WAVeform:PREamble?").split(",")]
    r = s.raw.ask(":WAVeform:DATA?")
    k = int(r[1:2])
    return [pre[4], [(b - pre[8] - pre[9]) * pre[7] for b in r[2 + k:2 + k + int(r[2:2 + k])]]]


KEYS = (":TIMebase:MODE", ":TIMebase:MAIN:SCALe", ":TIMebase:MAIN:OFFSet", ":DISPlay:TYPE") + tuple(
    f":CHANnel{n}:{k}" for n in (1, 2) for k in ("SCALe", "OFFSet", "PROBe")) + (x.LEVEL,)
try:
    before = {k: ask(k + "?") for k in KEYS}
    out = {"wave": [ask(f":WAVeform:{k}?") for k in ("SOURce", "MODE", "FORMat")], "slow": [], "fast": []}
    for _ in range(6):
        out["slow"].append(trace())
        time.sleep(.13)
    try:
        s.set(":TIMebase:MODE MAIN")
        s.set(":TIMebase:MAIN:SCALe 0.000002")
        s.set(":DISPlay:TYPE VECT")
        time.sleep(1)
        for i in range(12):
            out["fast"].append(trace())
            time.sleep(.13)
        for i in range(2):
            x.scope_read.picture(s.raw, x.HERE)
            time.sleep(1.1)
    finally:
        for k in KEYS:
            if k in (":TIMebase:MODE", ":TIMebase:MAIN:SCALe", ":DISPlay:TYPE", x.LEVEL):
                s.set(f"{k} {before[k]}")
        time.sleep(1)
        diff = {k: (before[k], ask(k + "?")) for k in KEYS if not x.same(before[k], ask(k + "?"))}
        print("back in XY, settings", "all match" if not diff else f"DIFFER {diff}", "errors", s.errors())
    with open(os.path.join(x.HERE, datetime.datetime.now().strftime("%Y-%m-%d_%H%M%S_close_look.json")), "x") as f:
        json.dump(out, f)
finally:
    s.raw.close()
