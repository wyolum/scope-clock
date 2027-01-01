"""Write zones.h from this Mac's time zone files. Usage: python3 sim/build_zones.py
Each zone file ends with its present rule as one line of text (POSIX TZ). Zones whose
changes that line can't describe, now or in the next few years, are left out: the setup
page then asks instead of guessing."""
import datetime as dt
import os
import re
import struct
import zoneinfo

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = "/usr/share/zoneinfo"
RULE = r"(<[-+\w]+>|[A-Za-z]+)-?\d+(:\d+)?((<[-+\w]+>|[A-Za-z]+)(-?\d+(:\d+)?)?,M\d+\.\d\.\d(/-?\d+(:\d+)?)?,M\d+\.\d\.\d(/-?\d+(:\d+)?)?)?"
FIRST = ["America/New_York", "America/Chicago", "America/Denver", "America/Phoenix", "America/Los_Angeles", "America/Anchorage", "Pacific/Honolulu"]


def read(name):
    d = open(os.path.join(ROOT, name), "rb").read()
    assert d[:4] == b"TZif" and d[4:5] >= b"2", name
    c = struct.unpack(">6l", d[20:44])
    p = 44 + c[3] * 5 + c[4] * 6 + c[5] + c[2] * 8 + c[1] + c[0]
    c = struct.unpack(">6l", d[p + 20:p + 44])
    times = struct.unpack(f">{c[3]}q", d[p + 44:p + 44 + 8 * c[3]])
    return d.rsplit(b"\n", 2)[1].decode(), (times[-1] if times else 0)


zoneinfo.reset_tzpath([ROOT])


def regular(name):
    """The calendar repeats every 28 years, so 2027 to 2036 must look like 2055 to 2064, which only the rule covers."""
    z, utc = zoneinfo.ZoneInfo(name), dt.timezone.utc
    for h in range(0, 3653 * 24, 6):
        a, b = (dt.datetime(y, 1, 1, tzinfo=utc) + dt.timedelta(hours=h) for y in (2027, 2055))
        if a.astimezone(z).utcoffset() != b.astimezone(z).utcoffset():
            return False
    return True


tab = "zone.tab" if os.path.exists(f"{ROOT}/zone.tab") else None
listed = {l.split("\t")[2].strip() for l in open(f"{ROOT}/{tab}") if not l.startswith("#")}
rules, rows, out = [], [], []
for n in sorted(zoneinfo.available_timezones()):
    if n in ("Factory", "localtime", "posixrules") or not os.path.exists(f"{ROOT}/{n}"):
        continue
    rule, last = read(n)
    if last > 2147483647 + 366 * 86400 or not re.fullmatch(RULE, rule) or len(n) > 39 or not regular(n):
        out.append(n)
        continue
    if rule not in rules:
        rules.append(rule)
    rows.append((n, rules.index(rule), n in listed))
known = {r[0] for r in rows}
assert set(FIRST) <= known and len(rules) < 256
with open(os.path.join(HERE, "..", "zones.h"), "w") as f:
    f.write("// Written by sim/build_zones.py from the Mac's time zone files. Don't edit.\n"
            f"// Left out because one rule can't describe them: {', '.join(out)}\n#pragma once\n#include <stdint.h>\n\n")
    f.write("const char *const ZONE_RULES[] = {\n" + "".join(f'    "{r}",\n' for r in rules) + "};\n\n")
    f.write("// in_list: shown in the page's list. The others are older names, still understood.\n"
            "struct ZoneName { const char *name; uint8_t rule; bool in_list; };\nconst ZoneName ZONES[] = {\n")
    f.write("".join(f'    {{"{n}", {r}, {"true" if l else "false"}}},\n' for n, r, l in rows) + "};\n"
            "const int N_ZONES = sizeof ZONES / sizeof ZONES[0];\n\nconst char *const ZONES_FIRST[] = {" + ", ".join(f'"{n}"' for n in FIRST) + "};\n")
print(len(rows), "zones,", len(rules), "rules,", sum(r[2] for r in rows), "in the list; left out:", out)
