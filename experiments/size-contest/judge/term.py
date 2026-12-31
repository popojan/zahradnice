"""One program in a private 80x24 tmux; cells as (char, fg, bg, attrs)."""
import subprocess, time, os, re, shlex, uuid
BIN=os.environ.get('ZAHRADNICE') or os.path.join(os.path.dirname(os.path.abspath(__file__)),*['..']*3,'zahradnice')
RUN={'zahradnice':lambda d,g:[BIN,g+'.cfg'],'lua':lambda d,g:['lua',g+'.lua'],'mock':lambda d,g:['python3',g+'.py']}
class Term:
    def __init__(s,d,game,args=()):
        s.d=os.path.abspath(d); lang=os.path.basename(os.path.dirname(s.d))
        s.L='arena-'+uuid.uuid4().hex[:8]
        cmd='exec '+' '.join(map(shlex.quote,RUN[lang](s.d,game)+list(args)))
        env=dict(os.environ,SDL_AUDIODRIVER='dummy',LC_ALL='C.UTF-8'); env.pop('TMUX',None); s.env=env
        subprocess.run(['tmux','-L',s.L,'-f','/dev/null','new-session','-d','-x','80','-y','24','-c',s.d,'sh','-c',cmd,';','set','-g','status','off',';','resize-window','-x','80','-y','24'],env=env,check=True,capture_output=True)
    def tm(s,*a): return subprocess.run(['tmux','-L',s.L,*a],env=s.env,capture_output=True,text=True)
    def key(s,k): s.tm('send-keys','-l',k)
    def alive(s): return s.tm('has-session').returncode==0
    def close(s): s.tm('kill-server')
    def raw(s): return s.tm('capture-pane','-p','-e','-N').stdout
    def grab(s): return parse(s.raw())
def parse(t):
    out=[]; fg=bg='-'; at=frozenset()
    for line in t.split('\n')[:24]:
        row=[]; i=0
        while i<len(line):
            m=re.match(r'\x1b\[([\d;:]*)m',line[i:])
            if m:
                p=[x for x in m[1].replace(':',';').split(';')]; p=[int(x or 0) for x in p]; j=0
                while j<len(p):
                    x=p[j]
                    if x==0: fg=bg='-'; at=frozenset()
                    elif 30<=x<=37: fg=str(x-30)
                    elif 90<=x<=97: fg=str(x-82)
                    elif 40<=x<=47: bg=str(x-40)
                    elif 100<=x<=107: bg=str(x-92)
                    elif x==39: fg='-'
                    elif x==49: bg='-'
                    elif x in(38,48):
                        n=3 if p[j+1]==5 else 5; v='.'.join(map(str,p[j+2:j+n])); j+=n-1
                        if x==38: fg=v
                        else: bg=v
                    elif x in(1,2,4,7): at=at|{x}
                    elif x==22: at=at-{1,2}
                    elif x in(24,27): at=at-{x-20}
                    j+=1
                i+=m.end(); continue
            if line[i]=='\x1b': i+=2 if line[i+1:i+2] in '()' else 1; continue
            if line[i] in '\x0e\x0f': i+=1; continue
            if line[i]=='\t': row+=[(' ',fg,bg,tuple(sorted(at)))]*(8-len(row)%8); i+=1; continue
            row.append((line[i],fg,bg,tuple(sorted(at)))); i+=1
        out.append((row+[(' ','-','-',())]*80)[:80])
    return (out+[[(' ','-','-',())]*80]*24)[:24]
def cells(g,m,R,C):
    o,p,w=m['origin'],m['pitch'],m['width']
    return [[tuple(g[o[0]+r*p[0]][o[1]+c*p[1]:o[1]+c*p[1]+w]) for c in range(C)] for r in range(R)]
