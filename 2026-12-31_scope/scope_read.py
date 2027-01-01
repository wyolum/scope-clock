"""Read a Rigol DS1000Z/MSO1000Z over USB. Asks questions only, changes no settings.

Usage: python3 scope_read.py OUTPUT_FOLDER
Prints the identity and CH1 readings, and saves a dated PNG of the screen.
Needs only libusb (Homebrew).
"""
import ctypes as C
import datetime
import os
import struct
import subprocess
import sys
import tempfile
import time

RIGOL = 0x1AB1
CHUNK = 4096        # bytes per request; large replies come in pieces
u = C.CDLL("/opt/homebrew/lib/libusb-1.0.dylib")
P, I, V = C.c_void_p, C.c_int, None
for name, res, args in (
        ("init", I, [P]), ("get_device_list", C.c_ssize_t, [P, P]), ("free_device_list", V, [P, I]),
        ("get_device_descriptor", I, [P, P]), ("open", I, [P, P]), ("close", V, [P]),
        ("claim_interface", I, [P, I]), ("release_interface", I, [P, I]),
        ("control_transfer", I, [P, C.c_uint8, C.c_uint8, C.c_uint16, C.c_uint16, P, C.c_uint16, C.c_uint]),
        ("bulk_transfer", I, [P, C.c_uint8, P, I, P, C.c_uint]), ("error_name", C.c_char_p, [I])):
    f = getattr(u, "libusb_" + name)
    f.restype, f.argtypes = res, args


def ok(r, what):
    if r < 0:
        raise OSError(f"{what}: {u.libusb_error_name(r).decode()}")
    return r


def open_rigol(wait_s=20):
    """Open the first Rigol on USB. Other devices are listed but never opened."""
    ctx, end = P(), time.time() + wait_s
    ok(u.libusb_init(C.byref(ctx)), "libusb_init")
    while True:
        lst, h = C.POINTER(P)(), P()
        n = ok(u.libusb_get_device_list(ctx, C.byref(lst)), "list")
        seen = []
        for i in range(n):
            d = (C.c_ubyte * 18)()
            u.libusb_get_device_descriptor(lst[i], d)
            vid, pid = d[8] | d[9] << 8, d[10] | d[11] << 8
            seen.append(f"{vid:04x}:{pid:04x}")
            if vid == RIGOL and not h:
                ok(u.libusb_open(lst[i], C.byref(h)), "open")
        u.libusb_free_device_list(lst, 1)
        if h:
            print("USB:", [s for s in seen if s.startswith("1ab1")])
            return h
        if time.time() > end:
            sys.exit(f"No Rigol (1ab1) on USB after {wait_s} s. Seen: {sorted(seen)}")
        time.sleep(1)


class Scope:
    def __init__(self):
        self.h, self.tag = open_rigol(), 0
        b = (C.c_ubyte * 1024)()
        n = ok(u.libusb_control_transfer(self.h, 0x80, 6, 0x0200, 0, b, 1024, 2000), "config descriptor")
        raw, i, tmc = bytes(b[:n]), 0, False
        self.iface = self.out = self.inp = None
        while i + 1 < n and raw[i]:
            if raw[i + 1] == 4:                       # interface: class FE, subclass 3 = USBTMC
                tmc = raw[i + 5] == 0xFE and raw[i + 6] == 3 and self.iface is None
                if tmc:
                    self.iface = raw[i + 2]
            elif raw[i + 1] == 5 and tmc and raw[i + 3] & 3 == 2:
                if raw[i + 2] & 0x80:
                    self.inp = raw[i + 2]
                else:
                    self.out = raw[i + 2]
            i += raw[i]
        if None in (self.iface, self.out, self.inp):
            sys.exit("The Rigol has no USBTMC interface. On the scope, USB Device must be set to Computer.")
        ok(u.libusb_claim_interface(self.h, self.iface), "claim")

    def _send(self, msgid, size, attr, data=b""):
        self.tag = self.tag % 255 + 1
        m = struct.pack("<BBBBIB3x", msgid, self.tag, 255 - self.tag, 0, size, attr) + data
        m += b"\0" * (-len(m) % 4)
        got = I()
        ok(u.libusb_bulk_transfer(self.h, self.out, C.create_string_buffer(m, len(m)), len(m), C.byref(got), 3000), "send")

    def ask(self, q, timeout_ms=5000):
        if "?" not in q:
            raise ValueError("questions only")
        q = q.encode() + b"\n"
        self._send(1, len(q), 1, q)
        reply = b""
        while True:
            self._send(2, CHUNK, 0)
            part, need = b"", 12
            while len(part) < need:
                b, got = (C.c_ubyte * 65536)(), I()
                ok(u.libusb_bulk_transfer(self.h, self.inp, b, 65536, C.byref(got), timeout_ms), "read")
                part += bytes(b[:got.value])
                if len(part) >= 12:
                    need = 12 + struct.unpack("<I", part[4:8])[0]
            reply += part[12:need]
            if part[8] & 1:
                return reply

    def close(self):
        u.libusb_release_interface(self.h, self.iface)
        u.libusb_close(self.h)


def picture(s, folder):
    # Firmware 00.04.02.SP4 never answers the PNG form of this question, so take
    # the plain bitmap and let macOS's own sips convert it.
    r = s.ask(":DISP:DATA?", 8000)
    if r[:1] != b"#":
        raise OSError(f"unexpected picture reply {r[:20]!r}")
    k = int(r[1:2])
    n = int(r[2:2 + k])
    bmp = r[2 + k:2 + k + n]
    if len(bmp) != n or bmp[:2] != b"BM":
        raise OSError(f"picture incomplete: {len(bmp)} of {n} bytes")
    path = os.path.join(folder, datetime.datetime.now().strftime("%Y-%m-%d_%H%M%S_scope.png"))
    if os.path.exists(path):
        raise OSError(f"{path} already exists")
    with tempfile.TemporaryDirectory() as t:
        tmp = os.path.join(t, "scope.bmp")
        with open(tmp, "wb") as f:
            f.write(bmp)
        subprocess.run(["sips", "-s", "format", "png", tmp, "--out", path], check=True, stdout=subprocess.DEVNULL)
    print("picture:", path)


if __name__ == "__main__":
    s = Scope()
    try:
        print("identity:", s.ask("*IDN?").decode().strip())
        picture(s, sys.argv[1])
        for name, q in (("CH1 probe ratio", ":CHAN1:PROB?"), ("CH1 volts/div", ":CHAN1:SCAL?"), ("CH1 coupling", ":CHAN1:COUP?"),
                        ("seconds/div", ":TIM:SCAL?"), ("trigger", ":TRIG:STAT?"),
                        ("CH1 frequency", ":MEAS:ITEM? FREQ,CHAN1"), ("CH1 Vpp", ":MEAS:ITEM? VPP,CHAN1")):
            v = s.ask(q).decode().strip()
            print(f"{name}: {'no reading (signal does not fit the screen)' if v.startswith('9.9E37') else v}")
        picture(s, sys.argv[1])       # a second one shows whether reading changed anything
    finally:
        s.close()
