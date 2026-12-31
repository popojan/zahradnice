"""look.py DIR GAME [KEYS] [SECONDS]: run, press KEYS (0.2 s apart), show the screen and its colours."""
import sys,time; from lang import *
d,g=sys.argv[1:3]; k=sys.argv[3] if len(sys.argv)>3 else ''; t=Term(d,g)
try:
    time.sleep(.6)
    for c in k: t.key(c); time.sleep(.2)
    time.sleep(float(sys.argv[4]) if len(sys.argv)>4 else .2)
    s=t.grab(); print('\n'.join('%2d|'%i+''.join(c[0] for c in r).rstrip() for i,r in enumerate(s)))
    seen={}
    for r,row in enumerate(s):
        for c,x in enumerate(row):
            if x[1:]!=('-','-',()): seen.setdefault('%s|%s|%s'%x[:3]+(' attrs%s'%(x[3],) if x[3] else ''),(r,c))
    print('coloured looks, first place:',seen)
finally: t.close()
