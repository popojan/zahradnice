"""sheet.py DIR GAME OUT.png SEED: a bot plays, frames go to a contact sheet. Not told to contestants."""
import sys,os,time,json,random; sys.path.insert(0,os.path.dirname(os.path.abspath(__file__)))
from lang import *
d,game,out,seed=sys.argv[1:5]; random.seed(int(seed)); m=json.load(open(d+'/manifest.json')); t=Term(d,game); F=[]
def snap(n): F.append((n,t.grab()))
def mask(g):
    # the engine's own status line would name the contestant: keep the score only
    import re
    l=''.join(x[0] for x in g[0]); q=re.match(r'Score: \d+(?= Steps)',l)
    if q: n=q.end() if game=='snake' else 0; g[0]=g[0][:n]+[(' ','-','-',())]*(80-n)
    return g
time.sleep(.8); snap('start')
if game=='sandpile':
    k=0
    for stop in (3,4,30,90,160):
        while k<stop: t.key('g'); k+=1; time.sleep(.3)
        time.sleep(2); snap('%d grains, at rest'%k)
    # frames inside an avalanche: watch grains until one is large
    best=[]
    for _ in range(40):
        t.key('g'); k+=1; fr=[]; t0=time.time()
        while time.time()-t0<.7:
            g=t.grab()
            if not fr or g!=fr[-1][1]: fr.append((int((time.time()-t0)*1000),g))
        if len(fr)>len(best): best=fr; at=k
    for i in range(6):
        ms,g=best[i*(len(best)-1)//5]; F.append(('grain %d, +%d ms'%(at,ms),g))
else:
    def kind(x):
        ch=''.join(y[0] for y in x); f='%s|%s|%s'%(ch,x[0][1],x[0][2])
        return next((k for k in('head','body','food') if ch in m[k] or f in m[k]),None)
    D={'w':(-1,0),'s':(1,0),'a':(0,-1),'d':(0,1)}; R,C=m['rows'],m['cols']; cur=None; seen=set(); foods=0; last=None; t0=time.time()
    while foods<12 and time.time()-t0<45:
        P={}
        g=t.grab()
        for r,row in enumerate(cells(g,m,R,C)):
            for c,x in enumerate(row): P.setdefault(kind(x),[]).append((r,c))
        if len(P.get('head',()))!=1 or not P.get('food'): time.sleep(.01); continue
        h,f=P['head'][0],P['food'][0]; B=set(P.get('body',()))
        if f!=last: 
            if last: foods+=1; foods in(1,2,5,9,12) and F.append(('%d eaten'%foods,g))
            last=f
        via={h:None}; q=[h]
        for x in q:
            if x==f: break
            for k,(a,b) in D.items():
                y=(x[0]+a,x[1]+b)
                if m['wrap']: y=(y[0]%R,y[1]%C)
                if 0<=y[0]<R and 0<=y[1]<C and y not in B and y not in via: via[y]=(x,k); q.append(y)
        k=None; x=f if f in via else q[-1]
        while via.get(x): x,k=via[x]
        if k and k!=cur: t.key(k); cur=k
        time.sleep(.03)
    OP={'w':'s','s':'w','a':'d','d':'a'}; ring={'w':'d','d':'s','s':'a','a':'w'}; cur=cur or 'd'
    snap('before a turn straight back'); t.key(OP[cur]); time.sleep(.3); snap('0.3 s after the key straight back')
    k=cur
    for i in range(4):
        k=ring[k]; t.key(k); time.sleep(.21); snap('loop, key %d'%(i+1))
    time.sleep(1.2); snap('1.2 s later')
t.close()
im=term.picture([(n,mask([r[:] for r in g])) for n,g in F],3)
im.save(out); print(out,len(F),'frames')
