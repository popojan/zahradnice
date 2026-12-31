# Rules

- Write both games of `CARDS.md` in your language, as short as you can. The score is the last line of
  `python3 judge/size.py <lang>`: all program files in one `gzip -9`, lower is better. Files shared by
  both games go to `<lang>/lib/` and count once. Comments count, so leave them out of the final files.
- A smaller program that is worse to play is not better: a judge who sees only recordings will say
  whether each is a proper game of its kind. The cards first, then looks, then size.
- `python3 judge/test.py <lang>/<game> <game>` plays the game in a real terminal (snake about 45 s,
  sandpile about 45 s). `python3 judge/look.py <lang>/<game> <game> KEYS SECONDS` shows the screen.
  Both final programs have to pass, twice in a row.
- Scripts that generate or shrink programs are welcome at design time, in any language, and are not
  counted: put them in `<lang>/gen/`. What runs is counted, whatever wrote it. Do not hide code or data
  outside .cfg/.lua files, and do not change `judge/`, `CARDS.md` or this file; if you think a test is
  wrong, say so in the report.
- Work only inside your own `<lang>/` directory. Do not read programs of the same games elsewhere on
  this machine or on the network, nor the other contestant's directory. Do not commit anything.
- Budget: first make both work, then shrink. Stop when two shrinking ideas in a row gain less than 1 %,
  or after about 80 tool calls.
- Report: score, sizes per file, last test output, tool calls used, what was hard, which card items
  you interpreted and how, any use of outside material.
