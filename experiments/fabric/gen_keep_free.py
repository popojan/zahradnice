#!/usr/bin/env python3
"""gen_keep_free.py -- the keep fabric with NO PHASES and no driver: one timing trigger, the world inside the
program. A watchable demo of learning as rewriting (loom utopia 3.4, phase-free operation; roadmap 3e demo).

What happens, all on trigger T, in whatever order the sampler picks -- the order does not matter, because
every rule waits for its inputs to be decided:
  reset   the head R at input column 1 blanks the literal rows, sets every row's output to P (permit), resets
          the registers and the readout cell, then becomes the dealing head >.
  permit  a row with a zero synapse re-rolls with a small probability (drops its literals, sends its done
          token, picks L fresh literals by competing rules, and sits this sample out); otherwise P -> U0.
  deal    the head > walks the input row; at each column two rules of equal weight write the bit (o/x on
          the input row, t/u into every literal row and its negation) -- the randomness is the rule weight.
  check   a row in U_j with an include marker X over a dealt literal: true -> the literal becomes V and the
          row counts (U_j -> U_j+1, after L -> M matched); false -> the row fails (0). Rows decide as the
          bits arrive: anytime evaluation.
  emit    a matched row with a nonzero synapse sends it as a token into its lane (M -> E); then every
          finished row sends a DONE token (E -> Z, 0 -> z). Tokens ride the lane down; at the readout row
          synapse tokens add into P or N (carry chains), done tokens increment the DONE register.
  decide  when DONE == H every row has spoken and every synapse token is in (it went ahead of its row's
          done token): the readout cell compares P and N digit by digit -> Y or N.
  teach   the label is XOR of input bits 1 and 2, read by the rule from the input row: right -> + (score),
          wrong -> - and a head { (missed) or } (false alarm) on the lane; the head walks the rows, +-1
          on the synapse of every matched row, dies at the readout row; then R is planted for the next sample.
Params: H L M NIN OUT. Screen 2H+4 rows x LANE+3D+2 cols. Run: ./zahradnice experiments/fabric/keep-free.cfg
NOTES=1 writes annotated*.cfg instead: the same fabric in legible glyphs, with captions, keys to step it and three
speeds. The captions are extra writes of the rules above, never rules of their own on T, so it learns step for step
like the plain edition under the same seed (tests/fabric.py).
PIPE=1 writes filter.cfg: the same fabric as a unix filter. The keys 0 and 1 deal the bits, the answer is printed,
and the next key is the label, 0 or 1, or a dot when there is none to give. It knows no XOR, only what it is taught.
(#timing T 2 -- a few hundred events per sample, learning visible in minutes)."""
import os
H = int(os.environ.get("H", 16)); L = int(os.environ.get("L", 2)); M = int(os.environ.get("M", 8)); NIN = int(os.environ.get("NIN", 8))
THETA = 1; MS = int(os.environ.get("MS", 2)); PREROLL = float(os.environ.get("PREROLL", 0.02))
PIPE = os.environ.get("PIPE") == "1"
OUT = os.environ.get("OUT", "filter.cfg" if PIPE else "keep-free.cfg")
B10 = 10; D = max(3, len(str(H * M + THETA)), len(str(H)))
SEP = NIN + 1; SYN = 2 * NIN + 2; LANE = SYN + 1
POSK = list(range(1, NIN + 1)) + list(range(SEP + 1, SEP + 1 + NIN))
NOTES = os.environ.get("NOTES") == "1"
STRIDE = 2
def rowB(h): return 2 + STRIDE * h                       # anchor B at (0, 0); A row = rowB - 1
YR = 2 + STRIDE * H                                      # readout row: readout cell at col 0, registers right of the lane
PREG, NREG, DREG = (25, 33, 43) if NOTES else (LANE + 1, LANE + D + 1, LANE + 2 * D + 1)
COLS = LANE + 3 * D + 2; ROWS = YR + 2
def dig(d): return chr(0x2880 + d)
def tok(w): return chr(0x28A0 + M + w)
DT = chr(0x28E1)                                                        # the done token
def syn(w):
    if w == 0: return "."
    return "ABCDEFGHI"[w - 1] if w > 0 else "abcdefghi"[-w - 1]
def U(j): return chr(0x2900 + j)                                        # j literals confirmed, undecided
RRB = [chr(0x28C0 + n) for n in range(L + 1)]                           # build-time picking: n literals still to pick, ends in U0
RRR = [chr(0x28D0 + n) for n in range(L + 1)]                           # re-roll picking: ends in z (sits the sample out)
START = chr(0x2840); HEADSDONE = chr(0x2842); EM = chr(0x2910)                  # EM: matched row, synapse token sent (E would be synapse +5)
SEED = chr(0x28FF)                                                       # the build anchor: B would be synapse +2, and everything runs on one trigger
def CMP(i): return chr(0x2860 + i)
MARKERS = set("#_>|otuxVR01YNMZzP+-{}X") | {START, HEADSDONE, EM, SEED, DT} | set(RRB) | set(RRR) | {U(j) for j in range(L)} | {CMP(i) for i in range(D)}
assert not ({syn(w) for w in range(-M, M + 1)} & MARKERS), "synapse alphabet collides with a marker (the letter B was the build anchor once)"
assert len(MARKERS) == len("#_>|otuxVR01YNMZzP+-{}X") + 5 + 2 * (L + 1) + L + D, "marker glyphs collide with each other"


# Working names above, legible glyphs on the screen: numbers are digits, not braille.
# No T rule is anchored on a letter, so that the captions stay dead matter.
SKIN = {"t": "▪", "u": "▫", "V": "■", U(0): "◌", "M": "●", EM: "◉", "Z": "◎", "0": "∅", "z": "–", "P": "○",
        START: "¿", HEADSDONE: "…", "+": "✓", "-": "✗", "{": "▲", "}": "▼", "R": "↵", DT: "•"}
for glyphs, name, first in (("◔◑◕", U, 1), ("⟲⟳⟴", RRB.__getitem__, 1), ("↺↻⇄", RRR.__getitem__, 1), ("⋛⋚≶≷", CMP, 1)):
    for n in range(first, {"◔": L, "⋛": D}.get(glyphs[0], L + 1)): SKIN[name(n)] = glyphs[n - 1]
SKIN.update({dig(d): str(d) for d in range(B10)})
for w in range(1, M + 1):
    SKIN.update({syn(w): "¹²³⁴⁵⁶⁷⁸⁹"[w - 1], syn(-w): "₁₂₃₄₅₆₇₈₉"[w - 1], tok(w): "①②③④⑤⑥⑦⑧⑨"[w - 1], tok(-w): "❶❷❸❹❺❻❼❽❾"[w - 1]})
assert len(set(SKIN.values())) == len(SKIN)
def look(ch): return ch if isinstance(ch, Note) else SKIN.get(ch, ch)
def hue(w): return "2" if w > 0 else "1" if w < 0 else "7"             # yes green, no red

def header(lhs, trig, rhs, ctx=" ", ctxrep=" ", score=0, weight=1, fg="7", act="="):
    h = "=" + act + look(lhs) + trig + look(rhs) + (fg if NOTES else "7") + "8" + ctx + ctxrep
    assert len(h) == 9, h
    return "%s %d %s" % (h, score, "%g" % weight)
def body(lhs_cells, rhs_cells):
    lr0 = min([0] + [r for r, _ in lhs_cells]); lr1 = max([0] + [r for r, _ in lhs_cells])
    lc0 = min([0] + [c for _, c in lhs_cells]); lc1 = max([0] + [c for _, c in lhs_cells])
    rr0 = min([0] + [r for r, _ in rhs_cells]); rr1 = max([0] + [r for r, _ in rhs_cells])
    rc0 = min([0] + [c for _, c in rhs_cells]); rc1 = max([0] + [c for _, c in rhs_cells])
    Wd = lc1 - lc0 + 1; R0, R1 = min(lr0, rr0), max(lr1, rr1)
    rows = [[" "] * (Wd + 1 + (rc1 - rc0 + 1)) for _ in range(R1 - R0 + 1)]
    def put(r, c, ch):
        assert rows[r - R0][c] == " ", (r, c, ch); rows[r - R0][c] = ch
    put(0, -lc0, "@")
    for (r, c), ch in lhs_cells.items(): put(r, c - lc0, look(ch))
    put(0, Wd, "@"); base = Wd + 1 - rc0; put(0, base, "@")
    for (r, c), ch in rhs_cells.items(): put(r, base + c, look(ch))
    lines = ["".join(row).rstrip() for row in rows]
    assert lines[0].strip()
    for ln in lines: assert ln[:1] not in ("#", "=", "^"), ln
    return "\n".join(lines)
out = []
def rule(h, lhs, rhs=None):
    out.append(h); out.append(body(lhs, rhs or {}))

# --- the annotations: cells at absolute places, (0, 0) being the # of the input row ---
class Note(str):                                                         # a caption's glyph: never skinned
    pass
def text(r, c, s, at=(0, 0)):
    """The cells of a caption, as offsets from an anchor at `at`. A space writes a space."""
    if not NOTES: return {}
    assert c + len(s) <= 80 and not set(s) & set("@&*$"), s
    return {(r - at[0], c + i - at[1]): Note("~" if ch == " " else ch) for i, ch in enumerate(s)}
PANEL = 42; STAGES = 5; STRIP = 11; STRIPW, STRIPH = 36, 4; KEYS = 27    # columns and rows of the panel
RULE_COL, VOTE_COL = 22, 33                                              # beside each row, what it says
MODE = (KEYS, PANEL); STAGE_FLAG = (KEYS + 2, PANEL + 25); ANSWER_FLAG = (KEYS + 3, PANEL + 25); SPEED = (KEYS, PANEL + 18)
OFF, ON = "╌", "◆"
def at(cell, anchor): return (cell[0] - anchor[0], cell[1] - anchor[1])
def staged(anchor, h, lhs, rhs, stage, flag, note=""):
    """A rule that opens a stage: it moves the marker there, and pauses if the flag asks for it."""
    if not NOTES: rule(header(**h), lhs, rhs); return
    rhs = dict(rhs)
    for i in range(1, 5): rhs.update(text(STAGES + i - 1, PANEL - 2, "▸" if i == stage else " ", anchor))
    rhs.update(text(STAGES + 3, PANEL + 10, note.ljust(28), anchor))
    rule(header(ctx=ON, **h), {**lhs, at(flag, anchor): "!"}, rhs)
    rhs.update(text(MODE[0], MODE[1], "‖ paused ", anchor))
    rhs.update(text(*STAGE_FLAG, OFF, anchor)); rhs.update(text(*ANSWER_FLAG, OFF, anchor))
    rule(header(act="P", **h), {**lhs, at(flag, anchor): Note(ON)}, rhs)
def literal_text(i, neg): return ("¬" if neg else " ") + "b%d" % i
def vote_text(w): return ("yes %d" % w if w > 0 else "no  %d" % -w) if w else " " * 5
def guard(cells): return cells if NOTES else {}                          # always true in the fabric, false in the legend

assert not (PIPE and NOTES)
if PIPE:
    out.append("#! a fabric to be taught: %d bits, then the label   correct={score} steps={steps}  | {help}" % NIN)
    out.append("# Generated by PIPE=1 gen_keep_free.py H=%d L=%d M=%d NIN=%d D=%d -- do not edit." % (H, L, M, NIN, D))
    out.append("# A filter, one answer a record, given before the label is read (--screen %d,%d):" % (ROWS, COLS))
    out.append("#   printf '11010000 0\\n01100101 .\\n' | zahradnice-headless filter.cfg --screen %d,%d" % (ROWS, COLS))
    out.append("#help 0 1 bits, then the right answer or .  q back")
    out.append("#timing T 0.05")
    out.append("#control Y print 1\\n")
    out.append("#control N print 0\\n")
    out.append("#control q return ../index.cfg")
    out.append("^")
    out.append("^%sul" % SEED)
elif not NOTES:
    out.append("#! keep fabric, no phases: XOR of bits 1,2 among %d   correct={score} steps={steps}  | {help}" % NIN)
    out.append("# Generated by gen_keep_free.py H=%d L=%d M=%d NIN=%d D=%d -- do not edit. One trigger, no driver:" % (H, L, M, NIN, D))
    out.append("# the head deals random bits, rows decide as bits arrive, tokens sum in registers, the readout answers,")
    out.append("# a rule reads the label off the input row and teaches, and the next sample is dealt. Everything is rewriting.")
    out.append("#help o x=bits  X=wanted  ▪▫■=true false seen  ¹₁=votes yes no  below: yes no rows  q back")
    out.append("#threads 1")
    out.append("#timing T %d" % MS)
    out.append("#control q return ../index.cfg")
    out.append("^")                                                      # clear: the screen of the menu carries over
    out.append("^%sul" % SEED)

def register_init():
    r = {}
    for i in range(D): r[(0, PREG + i)] = dig(0); r[(0, NREG + i)] = dig(0); r[(0, DREG + i)] = dig(0)
    r[(0, NREG + D - 1)] = dig(THETA)
    return r
# build: input row with the dealing head, rows picking their first literals, the readout row
rhs = {(0, c): "_" for c in range(1, NIN + 1)}; rhs[(0, SEP)] = "|"; rhs[(0, 1)] = ">"
for h in range(H):
    b = rowB(h); rhs[(b, 0)] = RRB[L]; rhs[(b, SEP)] = "|"; rhs[(b, SYN)] = "."
    for k in POSK: rhs[(b, k)] = "."
WAITING = "_" if PIPE else START                                       # piped, no answer before the whole record is read:
rhs[(YR, 0)] = WAITING                                                 # what is left of it would pass for the next one
for (dr, dc), ch in register_init().items(): rhs[(YR + dr, dc)] = ch
if NOTES: BUILD = rhs                                                  # painted by annotated.cfg, see the end
else: rule(header(SEED, "T", "#"), {}, rhs)
out.append("=q|q|"); out.append("@@@")                               # nothing overwrites a |, not even a fabric wrapped on a short screen

out.append("# reset: the head R (input column 1, next to #) blanks the literal rows, permits every row, resets registers and readout, deals")
reset = {(0, c - 1): "_" for c in range(2, NIN + 1)}                  # offsets from R, which stands at input column 1
for h in range(H):
    for k in POSK: reset[(rowB(h) - 1, k - 1)] = "~"
    reset[(rowB(h), -1)] = "P"
for (dr, dc), ch in register_init().items(): reset[(YR + dr, dc - 1)] = ch
reset[(YR, -1)] = WAITING
staged((0, 1), dict(lhs="R", trig="T", rhs=">", fg="3"), {}, reset, 1, STAGE_FLAG)                              # R only ever stands at input column 1 (the end rule plants it there)

out.append("# permit: P -> U0, or (zero synapse, small weight) re-roll: drop the literals, send the done token, pick afresh, sit out")
rule(header("P", "T", U(0)), {(0, SYN): "."}, {})
rule(header("P", "T", U(0), ctx="."), {(0, SYN): "!"}, {})
drop = {(0, k): "." for k in POSK}; drop[(0, LANE)] = DT
drop.update(text(0, RULE_COL, " " * (VOTE_COL + 5 - RULE_COL)))
rule(header("P", "T", RRR[L], weight=PREROLL), {(0, SYN): ".", (0, LANE): "~"}, drop)

out.append("# deal: the head writes a random bit (two rules of equal weight) into the input row and every literal row, then moves")
for ch, lit, neg in (("o", "u", "t"), ("x", "t", "u")):
    lits = {}
    for h in range(H): lits[(rowB(h) - 1, 0)] = lit; lits[(rowB(h) - 1, SEP)] = neg
    adv = dict(lits); adv[(0, 1)] = ">"
    key = {"o": "0", "x": "1"}[ch] if PIPE else "T"
    rule(header(">", key, ch, ctx="|"), {(0, 1): "!"}, adv)
    if PIPE: lits[(YR, -NIN)] = START
    staged((0, NIN), dict(lhs=">", trig=key, rhs=ch), {(0, 1): "|"}, lits, 2, STAGE_FLAG)

out.append("# check: an include marker over a dealt literal -- true: confirm and count; false: the row fails")
for j in range(L):
    for k in POSK:
        rule(header(U(j), "T", U(j + 1) if j + 1 < L else "M", fg="6"), {(0, k): "X", (-1, k): "t"}, {(-1, k): "V"})
        rule(header(U(j), "T", "0", fg="D"), {(0, k): "X", (-1, k): "u"}, {})

out.append("# emit: a matched row sends its synapse as a token (M -> EM), then every finished row sends the done token (EM -> Z, 0 -> z)")
for w in range(-M, M + 1):
    if w: rule(header(syn(w), "T", " ", fg=hue(w)), {(0, -SYN): "M", (0, LANE - SYN): "~"}, {(0, -SYN): EM, (0, LANE - SYN): tok(w)})
rule(header("M", "T", EM, fg="6"), {(0, SYN): "."}, {})
rule(header(EM, "T", "Z", fg="6"), {(0, LANE): "~", **guard({(0, SEP): "|"})}, {(0, LANE): DT})
rule(header("0", "T", "z", fg="D"), {(0, LANE): "~", **guard({(0, SEP): "|"})}, {(0, LANE): DT})

out.append("# conveyor: a token moves one row down while the cell below is free; it stops at the readout row (blank to its left)")
for w in [w for w in range(-M, M + 1) if w] + [None]:
    g, fg = (tok(w), hue(w)) if w else (DT, "D")
    rule(header(g, "T", "~", ctx="~", fg=fg), {(STRIDE, 0): "~", (0, -1): "!", **guard({(0, SEP - LANE): "|"})}, {(STRIDE, 0): "*"})

out.append("# add: a synapse token into P (positive) or N (negative) with carry chains; a done token increments DONE")
def adds(g, m, gb, fg):
    low = gb + D - 1
    for d in range(B10):
        if d + m < B10: rule(header(g, "T", "~", fg=fg), {(0, low): dig(d)}, {(0, low): dig(d + m)}); continue
        for chain in range(1, D):
            lhs = {(0, low): dig(d)}; rhs_ = {(0, low): dig(d + m - B10)}
            for j in range(1, chain): lhs[(0, low - j)] = dig(9); rhs_[(0, low - j)] = dig(0)
            for d1 in range(B10 - 1):
                l2 = dict(lhs); l2[(0, low - chain)] = dig(d1); r2 = dict(rhs_); r2[(0, low - chain)] = dig(d1 + 1)
                rule(header(g, "T", "~", fg=fg), l2, r2)
for w in range(-M, M + 1):
    if w: adds(tok(w), abs(w), (PREG if w > 0 else NREG) - LANE, hue(w))
adds(DT, 1, DREG - LANE, "7")

out.append("# decide: when DONE == H, compare P and N from the most significant digit")
done = {(0, DREG + i): dig(int(c)) for i, c in enumerate(str(H).zfill(D))}
def compare_rules(anchor, i, extra):
    nxt = CMP(i + 1) if i + 1 < D else "N"
    for dp in range(B10):
        for dn in range(B10):
            res = "Y" if dp > dn else ("N" if dp < dn else nxt)
            act = res if PIPE and res in "YN" else "="
            lhs = {(0, PREG + i): dig(dp), (0, NREG + i): dig(dn)}; lhs.update(extra)
            if extra: staged((YR, 0), dict(lhs=anchor, trig="T", rhs=res, fg="3", act=act), lhs, {}, 3, STAGE_FLAG)
            else: rule(header(anchor, "T", res, fg="3", act=act), lhs, {})
compare_rules(START, 0, done)
for i in range(1, D): compare_rules(CMP(i), i, {})

out.append("# teach: the label is XOR of input bits 1 and 2 (o = 0, x = 1); right -> +, wrong -> - and a head on the lane")
lane_top = (rowB(0) - YR, LANE)
if PIPE:
    for said, right, head in (("Y", "1", "}"), ("N", "0", "{")):
        rule(header(said, right, "+", score=1, fg="2"), {}, {})
        rule(header(said, "10"[int(right)], "-", fg="1"), {}, {lane_top: head})
        rule(header(said, ".", "+", fg="2"), {}, {})
for b1 in "" if PIPE else "ox":
    for b2 in "ox":
        y = (b1 == "x") != (b2 == "x"); bits = {(-YR, 1): b1, (-YR, 2): b2}
        for said, right, head in (("Y", y, "}"), ("N", not y, "{")):
            note = ("%s, right" if right else "%s, wrong: " + ("raise" if y else "lower") + " the ◎") % ("yes" if said == "Y" else "no")
            staged((YR, 0), dict(lhs=said, trig="T", rhs="+" if right else "-", score=int(right), fg="2" if right else "1"),
                   bits, {} if right else {lane_top: head}, 4, ANSWER_FLAG, note)
out.append("# feedback: the head steps the synapse of every finished matched row (Z), passes the rest, dies at the readout row")
for g, d in (("{", 1), ("}", -1)):
    for w in range(-M, M + 1):
        new = max(-M, min(M, w + d))
        rule(header(g, "T", "~", fg=hue(new)), {(0, -LANE): "Z", (0, -1): syn(w)},
             {(0, -1): syn(new), (STRIDE, 0): g, **text(0, VOTE_COL, vote_text(new), (0, LANE))})
    for st in ["z"] + RRR[1:] + RRB[1:]: rule(header(g, "T", "~"), {(0, -LANE): st}, {(STRIDE, 0): g})
    rule(header(g, "T", "~"), {(0, -LANE): "-"}, {(0, -LANE): HEADSDONE})
out.append("# end of the sample: plant R at input column 1 for the next one")
for g in ("+", HEADSDONE):
    if not NOTES: rule(header(g, "T", "~"), {}, {(-YR, 1): "R"}); continue
    places = [(STRIP + i // STRIPW, PANEL + i % STRIPW) for i in range(STRIPW * STRIPH)]
    for here, there in zip(places, places[1:] + places[:1]):             # the answer goes where the cursor stands
        rule(header(g, "T", "~", fg="2" if g == "+" else "1"), {at(here, (YR, 0)): Note("▏")},
             {(-YR, 1): "R", **text(*here, "█" if g == "+" else "░", (YR, 0)), **text(*there, "▏", (YR, 0))})

out.append("# picking literals: a row in a picking state takes a free column, positive or negative, one per event")
for RR, final in ((RRB, U(0)), (RRR, "z")):
    for n in range(L, 0, -1):
        nxt = RR[n - 1] if n > 1 else final
        for i in range(1, NIN + 1):
            free = {(0, i): ".", (0, SEP + i): "."}
            for neg in (0, 1):
                said = text(0, RULE_COL + (L - n) * 6 - (3 if n < L else 0), (" ∧ " if n < L else "") + literal_text(i, neg))
                rule(header(RR[n], "T", nxt), free, {(0, SEP * neg + i): "X", **said})

def save(name, lines):
    open(name, "w", encoding="utf-8").write("\n".join(lines) + "\n")
    print("%s: %d rules" % (name, sum(1 for l in lines if l.startswith("="))))

if not NOTES:
    save(OUT, out); print("screen %d lines x %d columns" % (ROWS, COLS)); raise SystemExit

# --- the annotated edition: annotated.cfg paints, annotated-{slow,normal,fast}.cfg differ in the clock alone ---
assert (H, L, M, NIN, D) == (16, 2, 8, 8, 3), "the panel is laid out for this fabric"
MADE = "# Generated by NOTES=1 gen_keep_free.py -- do not edit."
TITLE = "#! right={score} rewrites={steps}  | {help}"
SPEEDS = (("1", "slow", 40), ("2", "normal", 2), ("3", "fast", 0.05))
rules, out[:] = out[:], []
rule("=q|q|", {}, {})
out.append("# keys: the glyph that says running or paused is the anchor, so it cannot disagree with the engine")
def key(anchor, k, rhs, act="=", more=()):
    cells = {}
    for (r, c), s in more: cells.update(text(r, c, s, MODE))
    rule("=%s%s%s%s38   0 1" % (act, anchor, k, rhs), {}, cells)
word = (MODE[0], MODE[1] + 2)
key("▶", "~", "‖", "P", [(word, "paused "), (STAGE_FLAG, OFF), (ANSWER_FLAG, OFF)])
key("‖", "~", "▶", "P", [(word, "running")])
for keys, stage in (("Mm", ON), ("Bb", OFF)):
    for k in keys:
        flags = [(word, "running"), (STAGE_FLAG, stage), (ANSWER_FLAG, ON)]
        key("▶", k, "▶", "=", flags); key("‖", k, "▶", "P", flags)
for k, name, _ in SPEEDS:
    for g in "▶‖":
        rule("=%s%s%s%s38%s  0 1" % (k, g, k, g, k), {at(SPEED, MODE): "!"}, text(SPEED[0], SPEED[1], k + " " + name.ljust(6), MODE))
rule("=x▶x▶38   0 1", {}, {})
save("annotated-rules.cfg", [MADE + " The fabric's rules, see keep-free.cfg, with captions among their writes."]
     + ["#color D 7,DIM", "#control P pause", "#control q return ../index.cfg", "#program x annotated.cfg"]
     + ["#program %s annotated-%s.cfg" % (k, name) for k, name, _ in SPEEDS] + out + rules)
HELP = "#help SPACE pause  q back"
for k, name, ms in SPEEDS:
    save("annotated-%s.cfg" % name, [TITLE, MADE, HELP, "#timing T %g" % ms, "#include annotated-rules.cfg"])

def panel(r, s): return text(r, PANEL, s)
def merge(*parts): return {k: v for p in parts for k, v in p.items()}
cursor = text(STRIP, PANEL, "▏")
paint = [                                                                # one rule a colour
    ("7", merge(panel(1, "Is b1 different from b2? Six more bits"), panel(2, "are noise. The rows below guess at"),
                panel(3, "rules; only wrong answers teach them."),
                panel(STAGES, "1 deal    random bits, o or x"), panel(STAGES + 1, "2 count   rows that hold send votes"),
                panel(STAGES + 2, "3 decide  more yes than no?"), panel(STAGES + 3, "4 teach"),
                panel(STRIP - 1, "answers    right     wrong"),
                panel(16, "X  the row asks for this bit"), panel(17, "      true now   false   true, seen"),
                panel(18, "left half: b is x; right, ¬b: b is o"),
                panel(19, "      waiting, one X seen"), panel(20, "      holds, vote sent, done"),
                panel(21, "      fails, done"), panel(22, "      votes on their way down the lane"),
                panel(23, "      the head that changes the votes"), panel(24, "      no vote yet: the row may be"),
                panel(25, "      dropped and drawn anew"),
                panel(KEYS, "           speed  1 slow"), panel(KEYS + 1, "SPACE pause, go on   T one rewrite"),
                panel(KEYS + 2, "M     on to the stage"), panel(KEYS + 3, "B     on to the answer"),
                panel(KEYS + 4, "1 2 3 speed   x start again   q back"),
                text(0, 11, "the bits b1 to b8"), text(YR, 2, "the answer"),
                text(YR, 21, "yes"), text(YR, 30, "no"), text(YR, 38, "rows"))),
    ("H", merge(panel(0, "LEARNING BY REWRITING"), cursor)),
    ("2", merge(text(STRIP - 1, PANEL + 9, "█"), text(22, PANEL, "①"), text(23, PANEL, "▲"))),
    ("1", merge(text(STRIP - 1, PANEL + 19, "░"), text(22, PANEL + 2, "❶"), text(23, PANEL + 2, "▼"))),
    ("6", merge(text(17, PANEL + 4, "▪"), text(17, PANEL + 15, "▫"), text(17, PANEL + 23, "■"), text(19, PANEL, "◌ ◔"), text(20, PANEL, "● ◉ ◎"))),
    ("D", merge(text(21, PANEL, "∅ –"), text(24, PANEL, "↺ ↻"))),
    ("3", merge(text(MODE[0], MODE[1], "▶ running"), text(STAGES, PANEL - 2, "▸"), text(*STAGE_FLAG, OFF), text(*ANSWER_FLAG, OFF))),
]
out[:] = [TITLE, MADE + " Paints the panel and the untaught fabric, then", "# hands them to annotated-slow.cfg.", HELP,
          "#color D 7,DIM", "#color H 7,BOLD", "#timing T 0", "#program 1 annotated-slow.cfg", "^", "^%sul" % SEED]
for i, (fg, cells) in enumerate(paint):
    rule("==%sT%s%s8   0 1" % (chr(0xE000 + i) if i else SEED, chr(0xE001 + i), fg), {}, cells)
rule("=1%sT#78   0 1" % chr(0xE000 + len(paint)), {}, BUILD)
save("annotated.cfg", out)
