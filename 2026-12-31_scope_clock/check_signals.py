"""Look at X and Y against time before XY mode, then put the settings back. Usage: python3 check_signals.py"""
import datetime
import json
import os
import sys
import time

import scope_xy as x

s = x.Scope()
try:
    s.errors()
    saved = s.state()
    if saved["stopped"] or saved[":TIMebase:MODE"] != "MAIN":
        sys.exit("The scope is stopped or not in normal time mode. Nothing changed.")
    with open(os.path.join(x.HERE, datetime.datetime.now().strftime("%Y-%m-%d_%H%M%S_settings_before_signal_check.json")), "x") as f:
        json.dump(saved, f, indent=2)
    try:
        for c in x.SETUP:
            if c.split()[0] in (":TIMebase:MODE", ":DISPlay:TYPE", ":DISPlay:GRADing:TIME"):
                continue
            s.set(c)
        if x.LEVEL in saved:
            s.set(x.LEVEL + " 1.65")
        time.sleep(1.5)
        x.scope_read.picture(s.raw, x.HERE)
        for ch, ax in ((1, "X"), (2, "Y")):
            r = {i: float(s.ask(f":MEASure:ITEM? {i},CHANnel{ch}")) for i in ("VMAX", "VMIN", "VAVG")}
            good = abs(r["VMAX"] - 3.05) < .2 and abs(r["VMIN"] - .25) < .2
            print(f"CH{ch} ({ax})", {k: round(v, 3) if v < 1e30 else None for k, v in r.items()}, "as simulated (0.25 to 3.05 V)" if good else "NOT AS SIMULATED")
        print("errors", s.errors())
    finally:
        left = x.put_back(s, saved)
        print("settings back" if not left else f"NOT ALL BACK {left}")
finally:
    s.raw.close()
