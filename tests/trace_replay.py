#!/usr/bin/env python3
"""A trace replays to the run it recorded, whichever front end wrote it, and a
trace or program from the days of several rules per step is refused by name.

usage: tests/trace_replay.py [path-to-zahradnice-headless] [path-to-zahradnice]
"""

import os
import subprocess
import sys
import tempfile
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from ptyharness import Child, screenshot

HEADLESS = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else "./zahradnice-headless")
CURSES = os.path.abspath(sys.argv[2] if len(sys.argv) > 2 else "./zahradnice")
PROG = ("#! t s={steps}\n#threads 1\n#timing T 5\n^\n^.**\n"
        "==.Ta20   1 1\n@@@\n==.Tb20   -1 1\n@@@\n==ag.20   3 1\n@@@\n")
failed = 0


def check(name, ok, detail=""):
    global failed
    failed += not ok
    print(f"{'PASS' if ok else 'FAIL'} trace/{name}" + ("" if ok else f": {detail}"))


def run(cmd):
    p = subprocess.run(cmd, capture_output=True, text=True, timeout=30)
    return p.returncode, p.stdout, p.stderr


with tempfile.TemporaryDirectory() as d:
    cfg, trace = os.path.join(d, "p.cfg"), os.path.join(d, "t.trace")
    with open(cfg, "w") as f:
        f.write(PROG)

    def replay(path):
        return run([CURSES, "--headless", "--replay", path, "--dump-screen", "-.txt"])

    _, want, _ = run([HEADLESS, cfg, "--seed", "5", "--screen", "10,20",
                      "--input", "TTTTTg" * 30, "--trace", trace, "--dump-screen", "-.txt"])
    rc, got, err = replay(trace)
    check("headless-recording-replays", rc == 0 and got == want, err)

    lines = open(trace).read().split("\n")
    i = next(i for i, l in enumerate(lines) if l.startswith("apply\t9\t"))
    cols = lines[i].split("\t")
    cols[2] = str(int(cols[2]) + 1)
    lines[i] = "\t".join(cols)
    forged = os.path.join(d, "forged.trace")
    with open(forged, "w") as f:
        f.write("\n".join(lines))
    check("wrong-score-diverges", replay(forged)[0] == 3)

    old = os.path.join(d, "old.trace")
    with open(old, "w") as f:
        f.write(open(trace).read().replace("-trace v4", "-trace v3\n# threads=4"))
    rc, _, err = replay(old)
    check("multi-rule-trace-refused", rc == 1 and "threads=4" in err, err)

    shots = os.path.join(d, "shots")          # screenshot() empties its folder
    os.mkdir(shots)
    child = Child(CURSES, [cfg, "--seed", "5", "--trace", trace], cwd=shots, rows=10, cols=20)
    try:
        for _ in range(5):
            time.sleep(0.1)
            child.press(b"g")
        time.sleep(1.5)                       # 180 cells at 5 ms: settled
        shot = screenshot(child, shots)
    finally:
        child.stop()
    rc, got, err = replay(trace)
    check("live-recording-replays", rc == 0 and shot is not None
          and [l.rstrip() for l in got.split("\n")[1:10]] == shot[1:10], err or shot)

    with open(cfg, "w") as f:
        f.write(PROG.replace("#threads 1", "#threads 4"))
    rc, _, err = run([HEADLESS, cfg, "--input", "T"])
    check("threads-directive-refused", rc == 1 and "nights-1.0" in err, err)
    rc, _, err = run([HEADLESS, cfg, "--threads", "4", "--input", "T"])
    check("threads-option-refused", rc == 1 and "nights-1.0" in err, err)
sys.exit(1 if failed else 0)
