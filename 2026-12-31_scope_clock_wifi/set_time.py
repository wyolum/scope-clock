"""Set the scope clock from this Mac's clock, over USB serial.

Usage: python3 set_time.py /dev/cu.usbmodemXXXX
Name the port yourself: other Picos look the same on USB. It listens first, and
sends nothing unless the board on that port says it is the scope clock.
"""
import datetime
import os
import select
import sys
import termios
import time

BANNER = b"SCOPE CLOCK"


def read_for(fd, seconds, until):
    end, data = time.time() + seconds, b""
    while time.time() < end and until not in data:
        if select.select([fd], [], [], 0.1)[0]:
            data += os.read(fd, 4096)
    return data


def main(port):
    fd = os.open(port, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
    try:
        a = termios.tcgetattr(fd)
        a[0] = a[1] = a[3] = 0
        a[2] = termios.CS8 | termios.CREAD | termios.CLOCAL
        a[4] = a[5] = termios.B115200
        termios.tcsetattr(fd, termios.TCSANOW, a)
        heard = read_for(fd, 4, BANNER)
        if BANNER not in heard:
            sys.exit(f"{port} doesn't say it is the scope clock, so nothing was sent. Heard: {heard[:80]!r}")
        # Send right as the next second starts.
        t = datetime.datetime.now()
        nxt = (t + datetime.timedelta(seconds=1)).replace(microsecond=0)
        if (nxt - t).total_seconds() < 0.2:
            nxt += datetime.timedelta(seconds=1)
        while datetime.datetime.now() < nxt:
            time.sleep(0.0005)
        os.write(fd, nxt.strftime("SET %H:%M:%S\n").encode())
        reply = read_for(fd, 3, b"OK, set to")
        if b"OK, set to" not in reply:
            sys.exit(f"The clock didn't confirm. Heard: {reply!r}")
        print("Scope clock set to", nxt.strftime("%H:%M:%S"))
    finally:
        os.close(fd)


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    main(sys.argv[1])
