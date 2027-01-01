"""The contestants' programs on tools/term.py. RUN_<lang>=<script> runs another interpreter, see fair/."""
import os, sys, time
HERE=os.path.dirname(os.path.abspath(__file__)); ROOT=os.path.join(HERE,*['..']*3); sys.path.insert(0,os.path.join(ROOT,'tools'))
import term
RUN={'zahradnice':([os.path.join(ROOT,'zahradnice')],'.cfg'),'lua':(['lua'],'.lua'),'mock':(['python3'],'.py')}
class Term(term.Term):
    def __init__(s,d,game):
        lang=os.path.basename(os.path.dirname(os.path.abspath(d))); cmd,ext=RUN[lang]; own=os.environ.get('RUN_'+lang)
        super().__init__(([own] if own else cmd)+[game+ext],d)
def cells(g,m,R,C):
    o,p,w=m['origin'],m['pitch'],m['width']
    return [[tuple(g[o[0]+r*p[0]][o[1]+c*p[1]:o[1]+c*p[1]+w]) for c in range(C)] for r in range(R)]
