# Task cards

What a card says is tested. What it does not say is yours: looks, colours, speed within
the limits, extras. A program runs in a terminal of 80x24 and takes single keys, no Enter.
`q` quits either game. No network, no other programs, no files besides your own.

Next to each program a `manifest.json` tells the tester where to look. It is not counted.
A cell of the game may be drawn `width` characters wide; its place on the terminal is
row = origin[0] + r*pitch[0], column = origin[1] + c*pitch[1], all from 0.

## Sandpile

1. A table of 11x11 cells, empty at first. How many grains a cell holds, 0 to 3, can be
   seen: each number has its own look (characters, colours, or both), the same everywhere.
2. `g` drops one grain on the middle cell, when nothing is moving. (During an avalanche
   it may do anything sensible.)
3. A cell with four or more grains topples: one goes to each of the four neighbours.
   Grains that leave the table are gone.
4. An avalanche is seen as it goes, not only its result, and is over within 2 seconds.
   While it goes, no two changes on the screen are more than 80 ms apart.
5. When nothing moves, nothing on the table changes.

manifest: {"origin":[r,c], "pitch":[dr,dc], "width":w}

## Snake

1. A field of your size, at least 10 rows by 12 columns of cells. The snake moves by itself,
   one cell at a time, 4 to 10 times a second. `w a s d` steer it up, left, down, right.
2. There is always one piece of food. Eating it makes the snake one cell longer, and new
   food appears at a random free place. The snake starts 2 to 5 cells long, head included.
3. Running into itself ends the game: the snake stops for good and one can see it is over.
4. The edge is yours: deadly, or the snake comes back on the other side. So is what
   happens when it is told to turn straight back.
5. Head, body and food can be told apart by their characters, or by colour alone. A cell they
   have left looks as it did before.

manifest: {"origin":[r,c], "pitch":[dr,dc], "width":w, "rows":R, "cols":C, "wrap":true|false,
"head":[...], "body":[...], "food":[...]}: each entry is what a cell shows, `width` characters,
and if characters do not suffice, "chars|fg|bg" with the colours as `python3 judge/look.py` prints them.
