"""Try scope_xy.py against a pretend scope. Touches no hardware. Usage: python3 sim/test_scope_xy.py"""
import glob, os, sys, tempfile
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
import scope_xy as x
x.time.sleep = lambda s: None
START = {":CHANnel1:PROBe": "1.000000e+01", ":CHANnel1:SCALe": "5.000000e-01", ":CHANnel1:OFFSet": "-1.360000e+00", ":CHANnel2:PROBe": "1.000000e+00",
         ":CHANnel2:SCALe": "2.000000e+00", ":CHANnel2:OFFSet": "0.000000e+00", ":CHANnel1:DISPlay": "1", ":CHANnel2:DISPlay": "0",
         ":TIMebase:MODE": "MAIN", ":TIMebase:MAIN:SCALe": "2.0000000e-06", ":TIMebase:MAIN:OFFSet": "1.1000000e-05", ":DISPlay:TYPE": "VECT", ":DISPlay:WBRightness": "60",
         ":DISPlay:GRADing:TIME": "MIN", ":TRIGger:SWEep": "AUTO", ":TRIGger:MODE": "EDGE", ":TRIGger:EDGe:SOURce": "CHAN1",
         ":TRIGger:EDGe:LEVel": "7.700000e-01", ":TRIGger:STATus": "TD", ":CHANnel3:DISPlay": "0", ":CHANnel4:DISPlay": "0",
         **{f":CHANnel{n}:{k}": v for n in (1, 2) for k, v in (("VERNier", "0"), ("COUPling", "DC"), ("BWLimit", "OFF"), ("INVert", "0"))}}
class Fake:
    def __init__(s, broken=None): s.v, s.broken, s.log = dict(START), broken, []
    def ask(s, q): return b'0,"No error"\n' if "ERR" in q else (s.v[q[:-1]] + "\n").encode()
    def _send(s, a, n, b, data):
        k, v = data.decode().strip().split(" "); s.log.append(k)
        if k == s.broken and "MODE XY" in data.decode(): return
        if k.endswith("PROBe"):                       # like the scope: volts follow the probe setting
            r = float(v) / float(s.v[k]); c = k[:-5]
            for j in ("SCALe", "OFFSet"): s.v[c + j] = repr(float(s.v[c + j]) * r)
        if k == ":CHANnel1:SCALe": s.v[":TRIGger:EDGe:LEVel"] = repr(float(s.v[":TRIGger:EDGe:LEVel"]) * float(v) / float(s.v[k]))
        s.v[k] = v
ok = lambda f: all(x.same(f.v[k], START[k]) for k in START)
with tempfile.TemporaryDirectory() as t:
    f = Fake(); s = x.Scope(f); x.setup(s, t); assert f.v[":TIMebase:MODE"] == "XY" and not ok(f)
    try: x.setup(s, t); raise AssertionError("saved XY settings as yours")
    except SystemExit as e: print("second setup refused:", str(e).split(".")[0])
    x.restore(s, glob.glob(t + "/*.json")[0]); assert ok(f)
with tempfile.TemporaryDirectory() as t:
    f = Fake(":TIMebase:MODE"); s = x.Scope(f)
    try: x.setup(s, t); raise AssertionError
    except SystemExit: assert ok(f)
    for bad in ("*RST", ":SYSTem:RESet", ":CALibrate:STARt", ":CHANnel3:DISPlay 0", ":RUN", ":LAN:DHCP 1"):
        try: s.set(bad); raise AssertionError(bad)
        except ValueError: pass
print("ALL OK")
