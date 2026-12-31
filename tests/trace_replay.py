#!/usr/bin/env python3
"""A trace replays to the run it recorded, whichever front end wrote it, and one
in an older format is refused.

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
PROG = ("#! t s={steps}\n#timing T 5\n^\n^.**\n"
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

    # Programs that hand over: a return plants another seed than a first start,
    # `clear` empties the screen, --param reaches the first program only.
    def write(name, text):
        with open(os.path.join(d, name), "w") as f:
            f.write(text)
    write("menu.cfg", "#! menu {score}\n#parameter W 1\n#program A one.cfg\n#program B two.cfg\n#control X clear\n"
                      "^Scc?\n==SaM20\n==AaM30\n==BaM40\n=AM1M20\n=BM2M20\n=XMxM20\n@@@\n"
                      "==MtM20   {W} 1\n@@@,\n==MtM20   {W} 1\n@\n@\n,\n")
    for name in ("one", "two"):
        write(name + ".cfg", "#parameter W 1\n#control R return menu.cfg\n=RMqM20\n@@@\n"
                             "==MtM20   {W} 1\n@@@%s\n==MtM20   {W} 1\n@\n@\n%s\n" % (name[0], name[0]))
    for name, extra in (("returns-and-clears", []), ("param-reaches-the-first-only", ["--param", "W=5"])):
        _, want, _ = run([HEADLESS, os.path.join(d, "menu.cfg"), "--seed", "5", "--screen", "10,20", "--input",
                          "att1ttqat2tqattxat2t", "--trace", trace, "--dump-screen", "-.txt"] + extra)
        rc, got, err = run([CURSES, "--headless", "--replay", trace, "--dump-screen", "-.txt"] + extra)
        check(name, rc == 0 and got == want, err or (want, got))
    _, want, _ = run([HEADLESS, cfg, "--seed", "5", "--screen", "10,20",
                      "--input", "TTTTTg" * 30, "--trace", trace, "--dump-screen", "-.txt"])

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
        f.write(open(trace).read().replace("-trace v4", "-trace v3"))
    rc, _, err = replay(old)
    check("older-trace-refused", rc == 1 and "v3" in err, err)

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
sys.exit(1 if failed else 0)
