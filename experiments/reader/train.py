#!/usr/bin/env python3
"""Learn the rows of programs/math/reader.cfg from MNIST drawn as a mouse would.

python3 experiments/reader/train.py MNIST-DIRECTORY [rows [candidates]]

A row is a few cells that are ink and a few that are not, at offsets from a cell of
ink, taken from a random place in a random picture. It gets tickets for each digit,
never less than none, so that a rule may have them for its weight. What is learned
is the share of the votes a digit gets, to the third power: three equal votes in a
row are what the judge counts. Needs numpy, scipy, torch and gcc.
"""

import ctypes
import gzip
import json
import os
import subprocess
import sys
import tempfile
from multiprocessing import Pool

import numpy as np
from scipy import ndimage

HERE = os.path.dirname(os.path.abspath(__file__))
SIDE, REACH, ON, NOT, POWER = 26, 8, 3, 5, 3
LOW, HIGH = 8, 20                       # how high a digit may be, in cells


def load(where, name):
    def read(kind, skip):
        with gzip.open(os.path.join(where, '%s-%s-ubyte.gz' % (name, kind))) as f:
            return np.frombuffer(f.read(), np.uint8, offset=skip)
    return read('images-idx3', 16).reshape(-1, 28, 28), read('labels-idx1', 8)


def thin(b):
    """Zhang and Suen, 1984."""
    b = np.pad(b.astype(np.uint8), 1)
    around = ((-1, 0), (-1, 1), (0, 1), (1, 1), (1, 0), (1, -1), (0, -1), (-1, -1))
    while True:
        changed = False
        for step in (0, 1):
            p = [np.roll(b, (-dy, -dx), (0, 1)) for dy, dx in around]
            n = sum(q.astype(int) for q in p)
            rises = sum(((p[i] == 0) & (p[(i + 1) % 8] == 1)).astype(int) for i in range(8))
            a, c = ((p[0] * p[2] * p[4], p[2] * p[4] * p[6]) if step == 0
                    else (p[0] * p[2] * p[6], p[0] * p[4] * p[6]))
            gone = (b == 1) & (n >= 2) & (n <= 6) & (rises == 1) & (a == 0) & (c == 0)
            changed |= bool(gone.any())
            b[gone] = 0
        if not changed:
            return b[1:-1, 1:-1]


def by_hand(y, x, digit, r):
    """MNIST is American: a seven gets its bar, a one its flag, a nine a curl."""
    top, h = y.min(), np.ptp(y)
    if digit == 7:
        at = top + r.uniform(.42, .62) * h
        mid = x[np.abs(y - at) < 2]
        if len(mid):
            t = np.linspace(-1, 1, 60) * r.uniform(.17, .32) * h
            return np.append(y, at - r.uniform(-.1, .25) * t), np.append(x, mid.mean() + t)
    if digit == 1:
        t, a = np.linspace(0, 1, 60) * r.uniform(.22, .5) * h, r.uniform(.5, 1.2)
        return np.append(y, top + t * np.cos(a)), np.append(x, x[y == top].mean() - t * np.sin(a))
    if digit == 9:
        t, w, up = np.linspace(0, 1, 60), r.uniform(.2, .5) * h, r.uniform(0, .2) * h
        end = x[y >= y.max() - 1].mean()
        return np.append(y, y.max() + .08 * h * np.sin(np.pi * t) - up * t ** 2), np.append(x, end - w * t)
    return y, x


def draw(job):
    """A digit as a line one cell wide, LOW to HIGH cells high, a bit askew."""
    picture, seed, digit, ours = job
    r = np.random.default_rng(seed)
    big = ndimage.zoom(picture.astype(float), 3, order=1) > 110
    y, x = np.nonzero(thin(big))
    if len(y) < 5:
        y, x = np.nonzero(big)
    if r.random() < ours:
        y, x = by_hand(y, x, digit, r)
    s = r.uniform(LOW, HIGH) / max(np.ptp(y) + 1, .6 * (np.ptp(x) + 1), 1)
    sx, shear, tilt = s * r.uniform(.8, 1.25), r.uniform(-.2, .2), r.uniform(-.12, .12)
    y, x = y - y.mean(), x - x.mean()
    y, x = (y + tilt * x) * s, (x + shear * y) * sx
    y, x = (np.floor(v - v.min() + r.random()).astype(int) for v in (y, x))
    y, x = (v + (SIDE - v.max() - 1) // 2 for v in (y, x))
    ok = (y >= 0) & (y < SIDE) & (x >= 0) & (x < SIDE)
    out = np.zeros((SIDE, SIDE), np.uint8)
    out[y[ok], x[ok]] = 1
    return out


COUNT = r'''
#include <stdint.h>
void count(const uint8_t *x, int n, int g, const int8_t *f, int h, int l, uint8_t *out) {
#pragma omp parallel for schedule(dynamic, 64)
    for (int i = 0; i < n; i++) for (int r = 0; r < g; r++) for (int c = 0; c < g; c++) {
        const uint8_t *p = x + (long)i * g * g;
        if (p[r * g + c]) for (int k = 0; k < h; k++) {
            const int8_t *q = f + k * l * 3; int on = 1;
            for (int j = 0; j < l && on; j++, q += 3) {
                int y = r + q[0], z = c + q[1];
                on = (y >= 0 && y < g && z >= 0 && z < g && p[y * g + z]) == q[2];
            }
            out[(long)i * h + k] += on;
        }
    }
}'''


def counter():
    with tempfile.TemporaryDirectory() as tmp:
        lib = os.path.join(tmp, 'count.so')
        subprocess.run(['gcc', '-O3', '-march=native', '-fopenmp', '-shared', '-fPIC', '-xc', '-',
                        '-o', lib], input=COUNT, text=True, check=True)
        c = ctypes.CDLL(lib)

    def count(x, f):
        """At how many cells of each picture each row fits."""
        x, f = np.ascontiguousarray(x, np.uint8), np.ascontiguousarray(f, np.int8)
        out = np.zeros((len(x), len(f)), np.uint8)
        c.count(*(a.ctypes.data_as(ctypes.c_void_p) if isinstance(a, np.ndarray) else a
                  for a in (x, len(x), x.shape[1], f, len(f), f.shape[1], out)))
        return out
    return count


def propose(x, n, rng):
    out, span = [], range(-REACH, REACH + 1)
    while len(out) < n:
        p = x[rng.integers(len(x))]
        ys, xs = np.nonzero(p)
        i = rng.integers(len(ys))
        ink = {(int(u - ys[i]), int(v - xs[i])) for u, v in zip(ys, xs)}
        a = sorted(c for c in ink if c != (0, 0) and max(map(abs, c)) <= REACH)
        b = [(u, v) for u in span for v in span if (u, v) not in ink]
        if len(a) >= ON:
            out.append([(*a[j], 1) for j in rng.choice(len(a), ON, replace=False)]
                       + [(*b[j], 0) for j in rng.choice(len(b), NOT, replace=False)])
    return np.array(out, np.int8)


def learn(c, y, epochs, w=None):
    import torch
    c, y = torch.from_numpy(c.astype(np.float32)), torch.from_numpy(y.astype(np.int64))
    w = torch.full((c.shape[1], 10), -1.) if w is None else torch.from_numpy(np.log(w))
    w.requires_grad_()
    opt = torch.optim.Adam([w], .05)
    for e in range(epochs):
        for g in opt.param_groups:
            g['lr'] = .05 if e < epochs * .6 else .015
        for b in torch.randperm(len(c)).split(500):
            s = c[b] @ torch.exp(w)
            q = ((s + 1e-6) / (s.sum(1, keepdim=True) + 1e-5)) ** POWER
            loss = -(q[torch.arange(len(b)), y[b]] / q.sum(1)).log().mean()
            opt.zero_grad()
            loss.backward()
            opt.step()
    return np.exp(w.detach().numpy())


def main():
    where = sys.argv[1]
    keep = int(sys.argv[2]) if len(sys.argv) > 2 else 1500
    tried = int(sys.argv[3]) if len(sys.argv) > 3 else keep * 7 // 3
    rng, count = np.random.default_rng(4), counter()
    data = {}
    for name, n, times in (('train', 20000 if keep > 500 else 5000, 3), ('t10k', 5000, 1)):
        x, y = load(where, name)
        jobs = [(x[i], i + 10**6 * t + (7 if times > 1 else 9), y[i], .5) for t in range(times) for i in range(n)]
        with Pool(max(1, os.cpu_count() * 3 // 4)) as pool:
            data[name] = np.array(pool.map(draw, jobs, chunksize=200)), np.tile(y[:n], times)
    (x, y), (xt, yt) = data['train'], data['t10k']
    f = propose(x, tried, rng)
    c = count(x, f)
    w = learn(c[:30000], y[:30000], 3)
    best = np.argsort(-(c.mean(0)[:, None] * w).max(1))[:keep]
    f = f[best]
    w = learn(c[:, best], y, 16, w[best])
    q = np.rint(w / w.max() * 99).astype(int)
    right = (count(xt, f).astype(int) @ q).argmax(1) == yt
    print('%d rows, right on %.3f of the test digits;' % (q.any(1).sum(), right.mean()),
          ' '.join('%d: %.2f' % (d, right[yt == d].mean()) for d in range(10)))
    rows = [[r.tolist(), {str(d): int(n) for d, n in enumerate(t) if n}] for r, t in zip(f, q) if t.any()]
    save(rows, xt, yt)


def save(rows, xt, yt):
    with open(os.path.join(HERE, 'rows.json'), 'w') as out:
        out.write('[\n' + ',\n'.join(json.dumps(r, separators=(',', ':')) for r in rows) + '\n]\n')
    with open(os.path.join(HERE, 'digits.txt'), 'w') as out:
        out.write('\n'.join('%d\n%s\n' % (d, '\n'.join(''.join('.#'[v] for v in r) for r in p))
                            for p, d in zip(xt[:120], yt)))


if __name__ == '__main__':
    main()
