#!/usr/bin/env python3
"""The incremental matcher must be the full scan, not merely end where it ends.

Compared per program, seed and thread count, against --scan: the whole trace,
i.e. which rule fired where at every step. Both draw once per step from the
same RNG against the same running sum, so a candidate missing, extra, out of
order or misweighted shifts the draw and the traces part. At N threads a trace
also carries the batch each rule belonged to.

usage: tests/matcher.py [path-to-zahradnice-headless]
"""

import os
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor

HEADLESS = sys.argv[1] if len(sys.argv) > 1 else "./zahradnice-headless"
# Anchors on the odd last column, past the last whole #grid tile: they read the
# wrapped field, though nothing in it lists them as neighbours.
FRINGE = """#timing T 0
#grid 2 1
^
^.**
==.Ta20   0 1
@.@@
==.Tb20   0 2
@a@@
==aT.20   0 1
@b@@
==bT.20   0 1
@.@@
"""
PETRI = "iiiii" + "TTTTeTTTTeoTTTTeTTTTepwfd" * 12
# program, input, screen. Odd screens leave cells past the last #grid tile.
CASES = [
    ("programs/petri.cfg", PETRI, "20,61"),
    ("programs/ants.cfg", "T" * 600, "30,80"),
    ("programs/life-setup.cfg", "TTTTeTdTeTdTeTsTeTaTaTeTwTwTdTeTTf" + "T" * 400, "20,41"),
    ("programs/flowers.cfg", "TBMT" * 100, "24,80"),
    ("programs/zen.cfg", "TBMT" * 100, "24,80"),
    ("programs/tetris/index.cfg", "TTTBaTdTTwTB" * 25, "24,80"),
    ("programs/snake/index.cfg", "TTBTdTBTsTBTaT" * 20, "24,80"),
    ("programs/hex/index.cfg", "TTBTTdTTsTT" * 20, "24,81"),
    ("programs/index.cfg", "TTTTsTTsTTeTTTTTTqTTTT" * 3, "24,80"),
    ("programs/primes/05-fischer.cfg", "T" * 300, "24,80"),
    ("programs/primes/06-umeo.cfg", "T" * 300, "24,80"),
    ("experiments/soc/forest-evo.cfg", ("T" * 60 + "l") * 5, "15,40"),
    ("experiments/convergence/contact.cfg", "T" * 300, "20,40"),
    ("demos/openworld/lawsoup.cfg", "iiTTTTpTTTTq" * 30, "12,48"),
    ("experiments/fabric/keep-free.cfg", "T" * 300, "54,80"),
]


fringe = tempfile.NamedTemporaryFile("w", suffix=".cfg")
fringe.write(FRINGE)
fringe.flush()
CASES.append((fringe.name, "T" * 400, "8,15"))


def run(prog, inp, screen, seed, threads, scan):
    fd, trace = tempfile.mkstemp()
    os.close(fd)
    try:
        cmd = [HEADLESS, prog, "--input", inp, "--screen", screen, "--seed", str(seed),
               "--threads", str(threads), "--dump-screen", "-.txt", "--trace", trace]
        p = subprocess.run(cmd + (["--scan"] if scan else []), capture_output=True, timeout=50)
        with open(trace, "rb") as f:
            return p.returncode, p.stdout, f.read()
    finally:
        os.unlink(trace)


def case(c):
    prog, inp, screen, seed, threads = c
    ref, new = run(prog, inp, screen, seed, threads, True), run(prog, inp, screen, seed, threads, False)
    applied = sum(l.startswith(b"apply\t") for l in ref[2].splitlines())
    return c, ref == new and ref[0] == 0 and applied > 0, applied


jobs = [(p, i, s, seed, n) for p, i, s in CASES for seed in (1, 2) for n in (1, 4)]
failed = 0
with ThreadPoolExecutor(4) as ex:
    for (prog, _, screen, seed, n), ok, applied in ex.map(case, jobs):
        failed += not ok
        print(f"{'PASS' if ok else 'FAIL'} matcher/{prog} @{screen} seed={seed} threads={n}: {applied} rules")
sys.exit(1 if failed else 0)
