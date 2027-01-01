"""Set the DS1054Z up for the scope clock, and put your own settings back.

Usage: python3 scope_xy.py setup            save your settings, then switch to XY mode
       python3 scope_xy.py setup ch2=1x     the same, with the CH2 probe's switch at 1X (also ch1=1x)
       python3 scope_xy.py restore [FILE]   put them back (default: the newest saved file)

Needs ../2026-12-31_scope/scope_read.py. Sends only the commands in ALLOWED, all
from Rigol's MSO1000Z/DS1000Z Programming Guide (chapter 2: CHANnel, DISPlay,
TIMebase, TRIGger). No reset, calibration, network or stored setups.
"""
import datetime
import glob
import json
import os
import re
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "2026-12-31_scope"))
import scope_read  # noqa: E402

NUM = r"[-+.\deE]+"
ALLOWED = [re.compile(p) for p in (
    r":CHANnel[12]:(DISPlay|INVert|VERNier) [01]", r":CHANnel[12]:COUPling (AC|DC|GND)", r":CHANnel[12]:BWLimit (20M|OFF)",
    rf":CHANnel[12]:(PROBe|SCALe|OFFSet) {NUM}", r":DISPlay:TYPE (VECT|DOTS)", r":DISPlay:WBRightness (\d\d?|100)",
    r":DISPlay:GRADing:TIME (MIN|INF|0\.1|0\.2|0\.5|1|5|10)", r":TIMebase:MODE (MAIN|XY|ROLL)",
    rf":TIMebase:MAIN:(SCALe|OFFSet) {NUM}", r":TRIGger:SWEep (AUTO|NORM)", rf":TRIGger:EDGe:LEVel {NUM}")]

CH = ("PROBe", "VERNier", "SCALe", "OFFSet", "COUPling", "BWLimit", "INVert", "DISPlay")
# Saved and put back in this order: volts depend on the probe setting, the
# timebase must be back in normal mode first, and changing volts moves the trigger level.
KEYS = ((":TIMebase:MODE",) + tuple(f":CHANnel{n}:{k}" for n in (1, 2) for k in CH)
        + (":TIMebase:MAIN:SCALe", ":TIMebase:MAIN:OFFSet", ":DISPlay:TYPE", ":DISPlay:WBRightness", ":DISPlay:GRADing:TIME",
           ":TRIGger:SWEep"))
LEVEL = ":TRIGger:EDGe:LEVel"            # only exists in edge trigger on an analog channel

SETUP = [c for n in (1, 2) for c in (
    f":CHANnel{n}:PROBe 10", f":CHANnel{n}:VERNier 1", f":CHANnel{n}:SCALe 0.4", f":CHANnel{n}:OFFSet -1.65",
    f":CHANnel{n}:COUPling DC", f":CHANnel{n}:BWLimit 20M", f":CHANnel{n}:INVert 0", f":CHANnel{n}:DISPlay 1")] + [
    ":TIMebase:MAIN:OFFSet 0",
    ":DISPlay:TYPE DOTS",                                         # no lines drawn across the jumps
    ":DISPlay:WBRightness 100",                                   # percent; the face is faint at the usual 60 or so
    ":TRIGger:SWEep AUTO", ":TIMebase:MODE XY",
    ":TIMebase:MAIN:SCALe 0.002"]                                 # after XY, which resets it. 24 ms: one whole 20 ms face


class Scope:
    def __init__(self, raw=None):
        self.raw = raw or scope_read.Scope()

    def ask(self, q):
        return self.raw.ask(q).decode().strip()

    def set(self, command):
        if not any(p.fullmatch(command) for p in ALLOWED):
            raise ValueError(f"not allowed: {command}")
        data = command.encode() + b"\n"
        self.raw._send(1, len(data), 1, data)
        time.sleep(2 if "TIMebase:MODE" in command else 0.15)     # changing mode takes the scope a moment

    def errors(self):
        found = []
        for _ in range(20):
            e = self.ask(":SYSTem:ERRor?")
            if e.startswith("0,"):
                break
            found.append(e)
        return found

    def state(self):
        s = {k: self.ask(k + "?") for k in KEYS}
        if self.ask(":TRIGger:MODE?") == "EDGE" and self.ask(":TRIGger:EDGe:SOURce?").startswith("CHAN"):
            s[LEVEL] = self.ask(LEVEL + "?")
        s["stopped"] = self.ask(":TRIGger:STATus?") == "STOP"
        return s


def same(a, b):
    try:
        return abs(float(a) - float(b)) <= 1e-6 * max(abs(float(a)), abs(float(b)))
    except (TypeError, ValueError):
        return a == b


def put_back(s, saved):
    """Return a dict of anything that doesn't match afterward."""
    for k in KEYS + (LEVEL,):
        if k in saved:
            v = saved[k]
            if k.endswith("PROBe"):
                v = f"{float(v):g}"                               # the guide lists plain numbers: 1, 10, ...
            s.set(f"{k} {v}")
    time.sleep(1)
    now = {k: s.ask(k + "?") for k in saved if k != "stopped"}
    return {k: (saved[k], now[k]) for k in now if not same(saved[k], now[k])}


def setup(s, folder, at_1x=()):
    commands = [c.replace("PROBe 10", "PROBe 1") if c[8] in at_1x else c for c in SETUP]
    s.errors()                                                    # clear old ones
    saved = s.state()
    if saved[":TIMebase:MODE"] == "XY":
        sys.exit("The scope is already in XY mode, so these aren't your normal settings. Nothing saved or changed.\n"
                 "Run restore first, or press MENU in the HORIZONTAL group and set Time Base to YT.")
    if saved["stopped"] or saved[":TRIGger:SWEep"] == "SING":
        sys.exit("The scope is stopped or in single mode, so starting it would lose what is on its screen. Nothing changed.\n"
                 "Press RUN/STOP, or AUTO in the trigger menu, then try again.")
    path = os.path.join(folder, datetime.datetime.now().strftime("%Y-%m-%d_%H%M%S_my_scope_settings.json"))
    with open(path, "x") as f:
        json.dump(saved, f, indent=2)
    print("Your settings are saved:", path)
    try:
        for c in commands:
            s.set(c)
        time.sleep(0.5)
        errors = s.errors()
        wrong = [c for c in commands if not same(s.ask(c.split()[0] + "?"), c.split()[1])]
        if errors or wrong:
            raise RuntimeError(f"scope errors {errors}, settings that didn't take {wrong}")
    except BaseException as e:
        print("Setup failed, putting your settings back:", e)
        left = put_back(s, saved)
        print("All back." if not left else f"NOT ALL BACK: {left}")
        raise SystemExit(1)
    print("XY mode is on: CH1 across, CH2 up, 400 mV per division. To undo: python3 scope_xy.py restore")
    others = [n for n in (3, 4) if s.ask(f":CHANnel{n}:DISPlay?") == "1"]
    if others:
        print(f"Channel {others} is also on, which isn't needed. I left it alone.")


def restore(s, path):
    with open(path) as f:
        saved = json.load(f)
    print("Restoring from", path)
    s.errors()
    left, errors = put_back(s, saved), s.errors()
    if left or errors:
        sys.exit(f"NOT ALL BACK (saved, now): {left}  scope errors: {errors}")
    print(f"All {len(saved) - 1} settings match the saved ones.")


def main(args):
    if args[:1] == ["setup"] and set(args[1:]) <= {"ch1=1x", "ch2=1x"}:
        work = lambda s: setup(s, HERE, [a[2] for a in args[1:]])                           # noqa: E731
    elif args and args[0] == "restore" and len(args) < 3:
        files = args[1:] or sorted(glob.glob(os.path.join(HERE, "*_my_scope_settings.json")))[-1:]
        if not files:
            sys.exit("No saved settings found.")
        work = lambda s: restore(s, files[0])                     # noqa: E731
    else:
        sys.exit(__doc__)
    s = Scope()
    try:
        work(s)
    finally:
        s.raw.close()


if __name__ == "__main__":
    main(sys.argv[1:])
