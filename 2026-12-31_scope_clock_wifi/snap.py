"""Save a picture of the scope's screen here, changing nothing. Usage: python3 snap.py [HOW_MANY]"""
import os
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "2026-12-31_scope"))
import scope_read  # noqa: E402

s = scope_read.Scope()
try:
    for i in range(int(sys.argv[1]) if len(sys.argv) > 1 else 1):
        if i:
            time.sleep(1.1)
        print(time.strftime("%H:%M:%S"), end=" ")
        scope_read.picture(s, HERE)
finally:
    s.close()
