#!/usr/bin/env python3
"""Generate programs/math/primes/04-packed.cfg and primes.cfg -- packed static counter sieve.

The line so far:
  primes   divisors hardcoded, magnitude = column
  primes2  divisor = height of a band, unary, sum(p+1) rows
  primes3  divisor = a numeral, one row per divisor, records slide with a scan
  primes4  divisor = a numeral, records PACKED and STATIC, a head walks to them

Why packed and static
---------------------
A terminal is wider than tall.  One record per row wastes most of a wide screen
and caps you near 46 divisors -- exact only below 44521, which is under what
the clock allows.  Packing records along rows at a fixed pitch lifts that to
hundreds of divisors in a handful of rows.

Packing rules out sliding: you cannot shift 400 records per candidate.  So the
records sit still and one head visits them, which is strictly cheaper anyway --
the divisor half never changes, and primes3 copied it every step for nothing.
With a static record the entire borrow chain is a SINGLE rule (one per position
of the lowest non-zero digit), so a divisor costs one rule application per
candidate.

Layout (slot pitch W = 2*NDIG+2, declared as #grid so column wrap is aligned)
----------------------------------------------------------------------------
  row 1   home slot:  H nnn f ppp    candidate, verdict, last prime found
  row 2   scratch lane for the candidate register head
  row 3+  record rows: slot 0 is a header, slots 1.. are records
          record:  * ddd : kkk       divisor, candidates until its multiple

  header  F  first record row     +  row holds records     -  row still empty

A pass steps slot to slot (+W); stepping off the last slot wraps onto the row's
own header, which sends the head down a row.  An empty row costs one step.
Arriving home writes the verdict, and on a prime copies the candidate into the
"last prime" field and gives it a record.

Allocation keeps the insertion point fixed rather than transporting digits: it
pushes every record one slot along, then writes the new record into slot 1 of
row 3 -- a fixed offset from the register, so nothing has to be carried.

Range: divisors and candidates < BASE**NDIG.  Only primes below
BASE**ceil(NDIG/2) are given a record -- every composite in range has a prime
factor at most its own square root, so the rest would cost per candidate and
cross out nothing.  That bound is a digit-width test, not a count, so it needs
no counter: "the top NDIG-HALF digits of the candidate are zero".  Without it
a taller screen is a linearly SLOWER one (measured: 3.2x at 24x80).  An odd
NDIG tests one digit more, against the leading digit of the root itself.

NDIG is free, time is not: a pass costs a step per record, so 5 digits take some
eight million rewrites, 6 more than 160. The screen must hold the records, too:
78 of them for 5 digits, and 24x80 holds 105, but 168 for 6, which is 45x80.

Limit: the parameter MAX is seeded over zeros at the right end of row 1, which
the wrap puts just left of home, at the same fixed offset from the register as
the register is from the last prime. Before the candidate is increased, it is
compared with it from the lowest digit up, 1.1 steps on average.

No room: when a prime q finds no slot for its record, everything below q*q is
still sound. With h the leading digit of q, h*h is written under the leading
digits of the limit, and after each candidate + 1 the head compares them from
home: when they are equal, the sieve gives up.

Size: rules that differ in a digit only share one drawing, `&` for the digit
read and written, and their headers are stacked over it. A head that copies digits
goes one cell too far and knows the end by what stands at its source there.

Every prime is printed as it is copied. Two programs are written:
  04-packed.cfg   5 digits, for the menu; pauses at the limit
  primes.cfg      6 digits, a filter; quits there

python3 tools/gen_primes4.py [BASE]
"""

import math
import os
import sys

BASE = int(sys.argv[1]) if len(sys.argv) > 1 else 10
assert 2 <= BASE <= 36   # head glyphs are punctuation,
# digits are 0-9a-z; past 36 the alphabet would need remapping too

_ALPHABET = ('0123456789abcdefghijklmnopqrstuvwxyz'
             'ABCDEFGHIJKLMNOPQRSTUVWXYZ')
if BASE > len(_ALPHABET):
    _ALPHABET += ''.join(chr(0x100 + i) for i in range(BASE - len(_ALPHABET)))
DIG = _ALPHABET[:BASE]
TOP = DIG[-1]

MARK, SEP = '[', ':'      # NOT '*': a body '*' is rewritten to the rule's lhs
HOME, FIRST, USED, FREE = 'H', 'F', '+', '-'
PRIME, COMP = '#', '.'

def off(frm, to):
    return (to[0] - frm[0], to[1] - frm[1])


def header(sound='=', lhs='>', trig='T', rep=' ', fore='7', back='8',
           ctx=' ', ctxrep=' ', tail=None):
    h = '=' + sound + lhs + trig + rep + fore + back + ctx + ctxrep
    return h + ' ' + tail if tail is not None else h.rstrip()


def body(lhs_cells, rhs_cells):
    lhs_cells, rhs_cells = dict(lhs_cells), dict(rhs_cells)
    assert (0, 0) not in lhs_cells and (0, 0) not in rhs_cells
    rows = [r for r, _ in lhs_cells] + [r for r, _ in rhs_cells] + [0]
    lcols = [c for _, c in lhs_cells] + [0]
    rcols = [c for _, c in rhs_cells] + [0]
    r0, r1 = min(rows), max(rows)
    a = -min(lcols)
    b = a + max(lcols) + 1
    q = b + 1 - min(rcols)
    grid = [[' '] * (q + max(rcols) + 1) for _ in range(r1 - r0 + 1)]
    for (r, c), ch in lhs_cells.items():
        grid[r - r0][a + c] = ch
    for (r, c), ch in rhs_cells.items():
        grid[r - r0][q + c] = ch
    grid[-r0][a] = grid[-r0][b] = grid[-r0][q] = '@'
    return '\n'.join((' ' + ''.join(row)).rstrip() for row in grid)


out = []
add = out.append


groups = {}


def rule(lhs_cells, rhs_cells, **kw):
    """Rules that share a body share the drawing: their headers are stacked over it."""
    groups.setdefault(body(lhs_cells, rhs_cells), []).append(header(**kw))


def note(*lines):
    for b, heads in groups.items():
        out.extend(heads + [b])
    groups.clear()
    out.extend(['# ' + l for l in lines])


def sieve(NDIG, name, about, end, narrow, full):
    out.clear()
    W = 2 * NDIG + 2                 # slot pitch
    SEPX = NDIG + 1                  # ':' inside a record / verdict flag at home
    DLO = NDIG                       # least significant divisor digit
    KLO = 2 * NDIG + 1               # least significant counter digit
    K2D = -(NDIG + 1)                # counter cell -> matching divisor cell

    # absolute anchors
    REG = [(1, DLO - i) for i in range(NDIG)]      # register digit i (0 = lsb)
    LAST = [(1, KLO - i) for i in range(NDIG)]     # last-prime digit i
    SLOT1 = W                                      # column of row 3's first record


    out.extend(('''# Packed static counter sieve, %d digits. Generated by tools/gen_primes4.py -- edit there.
#
# row 1  H nnn f ppp   candidate, verdict, last prime found; far right the limit
# row 3+ slot 0 is a row header, then records:  [ ddd : kkk
#        ddd = divisor, kkk = candidates left until its next multiple
#
# One head walks slot to slot; a record costs one rule application, for the whole
# borrow chain is a single rule. kkk = 0 means a multiple: kkk := ddd - 1 and the
# pass is marked. Back home without a mark the candidate is a prime: it is printed,
# and gets a record in the first slot, all others moving one along.
#
#   > <  walking a row (< = multiple seen)   { }  going down a row
#   ? ,  reload: borrow / copy               B )  candidate + 1, and out
#   A E  is it the limit? equal so far       R    it is not, back to add
#   " \'  copy a prime and print it, " while its digits are zeros
#   ; (  find the free slot                  _ |  push records one slot
#   ] ^ `  write the new record: divisor / counter half      Y  row headers
#   T    do the divisors that found no slot matter yet?
%s
#parameter MAX %s
#help Packed: records stand still, a head visits them   space=pause  c=restart  q=quit'''
                % (NDIG, about, TOP * NDIG)).split('\n'))
    add('#timing T 0')
    add('#grid %d 1' % W)
    add('#transient ><{};(')
    add('#control Z pause')
    add('#control C clear')
    add('#control Q return index.cfg')
    add('#control E %s' % end)
    add('#control W %s' % narrow)
    add('#control F %s' % full)
    add('#control N print \\n')
    for d in DIG:
        add('#control %s print %s' % (d, d))
    add('#color G 2,BOLD')
    add('#color N 6')
    add('#color D 4')
    add('')
    add('# --- seeds ---')
    add('^')
    add('^Sul')
    add('^%sur' % (DIG[0] * NDIG))
    add('^{MAX}ur')
    add('')


    # A divisor matters up to the root of the range: HALF digits, the first at most LEAD
    HALF = (NDIG + 1) // 2
    LEAD = math.isqrt(BASE ** NDIG - 1) // BASE ** (HALF - 1)
    HIGH = range(HALF, NDIG)
    DIGITS = list(enumerate(DIG))
    S = (1, 0)
    setup = {off(S, (1, SEPX)): COMP, off(S, (4, 0)): 'Y'}
    setup.update({off(S, c): DIG[0] for c in REG + LAST})
    setup[off(S, REG[0])] = DIG[1]
    setup.update({off(S, (3, c)): FIRST for c in range(W)})
    note('home slot, first row header; then a header for every other row, and start')
    rule({(0, K2D): '~'}, setup, lhs='S', rep=HOME, fore='G')
    rule({(0, K2D): '!'}, {}, sound='W', lhs='S', ctx='~')        # more digits than the field has
    spread = {(0, c): FREE for c in range(1, W)}
    rule({(1, 0): HOME}, {**spread, (2, DLO): 'A'}, lhs='Y', rep=FREE, fore='D')
    rule({(1, 0): '~'}, {**spread, (1, 0): '*'}, lhs='Y', rep=FREE, fore='D')

    note('is the candidate the limit? compared from the lowest digit up')
    LIM = (-1, K2D)
    for v, d in DIGITS:
        kw = dict(rep='~', ctx=d)
        for hd in 'AE':
            rule({(-1, 0): '&', LIM: '&'}, {(0, -1): 'E'}, lhs=hd, **kw)
        rule({(-1, 0): '&', LIM: '!'}, {(0, 1): 'R'}, lhs='E', **kw)
        rule({(-1, 1): '&'}, {(0, 1): '*'}, lhs='R', **kw)
    rule({(-1, 1): '%'}, {}, lhs='R', rep='B', ctx=PRIME, ctxrep=COMP)
    for hd in 'EB':
        rule({(-1, 0): HOME}, {}, sound='E', lhs=hd, rep='~')
    note('candidate + 1, then out to column 0')
    for hd, more in (('A', {LIM: '!'}), ('B', {})):
        for v, d in DIGITS[:-1]:
            rule({(-1, 0): '&', **more}, {(-1, 0): '&', (0, -1): ')'},
                 lhs=hd, rep='~', fore='G', ctx=d, ctxrep=DIG[v + 1])
        rule({(-1, 0): '&', **more}, {(-1, 0): '&', (0, -1): 'B'},
             lhs=hd, rep='~', fore='G', ctx=TOP, ctxrep=DIG[0])
    rule({(-1, 0): '!'}, {(0, -1): '*'}, lhs=')', rep='~', ctx=HOME)
    OUT = (2, 0)
    LOW = 2 * HALF - 2                             # the bound: h * h, from this place up
    bound = [(2, -1 - i) for i in range(LOW, NDIG)]
    note('and into the first row, unless the candidate has come to the bound (blank, as',
         'long as every divisor found its slot)')
    for n, cell in enumerate(bound):
        last = n == len(bound) - 1
        here = {(-1, 0): HOME, off(OUT, REG[LOW + n]): '&'}
        for d in DIG:
            kw = dict(lhs=')T'[n], ctx=d)
            rule({**here, off(OUT, cell): '&'}, {}, sound='F' if last else '=', rep='~' if last else 'T', **kw)
            rule({**here, off(OUT, cell): '!'}, {(1, 0): '{'}, rep='~', **kw)
    note('walking a row: count down, borrowing from the lowest digit that is not 0')
    for j in range(NDIG):
        low, high = {(0, KLO - i): DIG[0] for i in range(j)}, {(0, KLO - i): TOP for i in range(j)}
        for s in '><':
            for v in range(1, BASE):
                rule({**low, (0, KLO - j): '&'}, {**high, (0, KLO - j): '&', (0, W): '*'},
                     lhs=s, rep='$', fore='N', ctx=DIG[v], ctxrep=DIG[v - 1])
    for s in '><':
        rule({(0, KLO - i): DIG[0] for i in range(NDIG)}, {(0, KLO): '?'}, lhs=s, rep='$')
        rule({(0, KLO): '~'}, {(0, W): '*'}, lhs=s, rep='$')
    for s, sv in ('>{', '<}'):
        for hd in (USED, FIRST):
            rule({(0, 1): '&'}, {(1, 0): sv}, lhs=s, rep='$', ctx=hd)
    note('going down: four empty rows at a time, or up to the first that is not')
    JUMPS = [(4, {(1, 1): FREE, (2, 1): FREE, (3, 1): FREE}),
             (3, {(1, 1): FREE, (2, 1): FREE, (3, 1): '!'}),
             (2, {(1, 1): FREE, (2, 1): '!'}),
             (1, {(1, 1): '!'})]
    for n, look in JUMPS:
        for sv in '{}':
            rule({(0, 1): FREE, **look}, {(n, 0): '*'}, lhs=sv, rep='$', ctx=FREE)
    for s, sv in ('>{', '<}'):
        for hd in (USED, FIRST):
            rule({(0, 1): '&'}, {(0, W): s}, lhs=sv, rep='$', ctx=hd)

    note('a multiple: kkk := ddd - 1, until the source is the mark of the record')
    rule({(0, K2D): '&'}, {(0, -1): '*'}, lhs='?', rep=TOP, fore='G', ctx=DIG[0])
    for v, d in DIGITS:
        if v:
            rule({(0, K2D): '&'}, {(0, -1): ','}, lhs='?', rep=DIG[v - 1], fore='G', ctx=d)
        rule({(0, K2D): '&'}, {(0, -1): ','}, lhs=',', rep=d, fore='G', ctx=d)
    rule({(0, K2D): MARK}, {(0, NDIG + 1): '<'}, lhs=',', rep=SEP, fore='N')

    note('home: a multiple was met, or none, which is a prime')
    rule({(0, SEPX): '%'}, {(0, SEPX): COMP, (1, DLO): 'A'}, lhs='}', rep='$', fore='D', ctx=PRIME, ctxrep=COMP)
    rule({(0, SEPX): '%'}, {(0, SEPX): PRIME, (0, SEPX + 1): '"'}, lhs='{', rep='$', fore='G',
         ctx=PRIME, ctxrep=COMP, tail='1 1')
    note('copy it and print it, until the source is the verdict')
    rule({(0, K2D): '&'}, {(0, 1): '*'}, lhs='"', rep=DIG[0], fore='G', ctx=DIG[0])
    for v, d in DIGITS:
        for hd in '"\'' if v else "'":
            rule({(0, K2D): '&'}, {(0, 1): "'"}, sound=d, lhs=hd, rep=d, fore='G', ctx=d)
    END = (1, W)
    reg = [off(END, c) for c in REG]
    ALLOC, NEXT = {off(END, (3, SLOT1)): ';'}, {off(END, (2, DLO)): 'A'}
    kw = dict(sound='N', lhs="'", rep='~')
    note('it gets a record if it is at most the root of the range')
    for w, d in DIGITS:
        rule({(0, K2D): PRIME, **{reg[i]: DIG[0] for i in HIGH}, reg[HALF - 1]: '&'},
             ALLOC if w <= LEAD else NEXT, ctx=d, **kw)
    for j in HIGH:
        for w in range(1, BASE):
            rule({(0, K2D): PRIME, **{reg[i]: DIG[0] for i in HIGH if i < j}, reg[j]: '&'}, NEXT, ctx=DIG[w], **kw)

    note('find the first free slot')
    for d in DIG:
        rule({(0, KLO): '&'}, {(0, W): '*'}, lhs=';', rep='$', ctx=d)
    rule({(0, KLO): '~'}, {}, lhs=';', rep='_')
    for hd in (USED, FIRST, FREE):
        rule({(0, 1): '&'}, {(1, 0): '('}, lhs=';', rep='$', ctx=hd)
        rule({(0, 1): '&'}, {(0, W): ';'}, lhs='(', rep='$', ctx=hd)
    note('there is none: this prime matters from its square on. The first digit of it,',
         'squared, goes under the limit, unless an earlier prime was here')
    under = [off((1, 0), c) for c in bound]
    lead = (0, DLO - (HALF - 1))
    rule({(0, SEPX): PRIME, under[0]: '!'}, {(1, DLO): 'A'}, lhs='(', rep='$', ctx='~')
    for h in range(1, LEAD + 1):
        square = {c: DIG[h * h // BASE ** i % BASE] for i, c in enumerate(under)}
        rule({(0, SEPX): PRIME, under[0]: '~', lead: DIG[h]}, {(1, DLO): 'A', **square}, lhs='(', rep='$', fore='1')
    rule({(0, SEPX): PRIME, under[0]: '~', lead: DIG[0]}, {}, sound='F', lhs='(', rep='$')
    note('push every record one slot along, the first of a row from the row above')
    rule({(0, -W): MARK}, {(0, KLO): '|'}, lhs='_', rep='~')
    rule({(0, -W): FIRST}, {(0, DLO): ']'}, lhs='_', rep=MARK, fore='N')
    rule({(0, -W + 1): USED}, {(0, KLO): '\\'}, lhs='_', rep='~')
    rule({(0, -W + 1): FREE}, {**{(0, -W + c): USED for c in range(W)}, (0, KLO): '\\'}, lhs='_', rep='~', fore='D')
    for src, hd, back in (((0, -W), '|', (0, -W)), ((-1, -2 * W), '\\', (-1, -2 * W))):
        for c in DIG + SEP:
            rule({src: '&'}, {(0, -1): '*'}, lhs=hd, rep=c, fore='D' if c == SEP else 'N', ctx=c)
        rule({src: MARK}, {back: '_'}, lhs=hd, rep=MARK, fore='N')
    note('the new record: ddd := candidate, kkk := candidate - 1')
    D_SRC, K_SRC = (-2, -SLOT1), (-2, -SLOT1 + K2D)
    for v, d in DIGITS:
        rule({D_SRC: '&'}, {(0, -1): '*'}, lhs=']', rep=d, fore='N', ctx=d)
        if v:
            rule({K_SRC: '&'}, {(0, -1): '`'}, lhs='^', rep=DIG[v - 1], fore='N', ctx=d)
        rule({K_SRC: '&'}, {(0, -1): '`'}, lhs='`', rep=d, fore='N', ctx=d)
    rule({K_SRC: '&'}, {(0, -1): '*'}, lhs='^', rep=TOP, fore='N', ctx=DIG[0])
    rule({D_SRC: HOME}, {(0, KLO): '^'}, lhs=']', rep=MARK, fore='N')
    rule({K_SRC: HOME}, {off((3, SLOT1 + SEPX), (2, DLO)): 'A'}, lhs='`', rep=SEP, fore='N')
    note('controls: anchored on scenery too, a head is only ever one of many')
    for act, key in (('Z', '~'), ('C', 'c'), ('Q', 'q')):
        for cur in ('S', '>', '<', FIRST):
            rule({}, {}, sound=act, lhs=cur, trig=key)
    note()
    out.append('')

    path = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)),
                                         '..', 'programs', 'math', 'primes', name))
    with open(path, 'w') as fh:
        fh.write('\n'.join(out))
    print('wrote %s  base=%d digits=%d pitch=%d  %d rules'
          % (path, BASE, NDIG, W, sum(1 for l in out if l.startswith('='))))


sieve(5, '04-packed.cfg', '#', 'pause', 'pause', 'pause')
sieve(6, 'primes.cfg', """#
# A filter: it prints the primes up to MAX and quits.
#
#   zahradnice-headless programs/math/primes/primes.cfg --param MAX=1000 | tail -1
#
# 24 rows of 80 columns do up to 159999, --screen 45,80 all six digits.""",
      'quit', 'quit MAX has more than 6 digits', 'quit no room for more divisors, --screen 45,80 has it')
