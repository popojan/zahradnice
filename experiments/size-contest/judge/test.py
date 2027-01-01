"""test.py DIR GAME: plays the game and says PASS or FAIL. DIR is <lang>/<game>."""
import sys,json,time,os,collections; from lang import *
from concurrent.futures import ThreadPoolExecutor
d,game=sys.argv[1:3]; m=json.load(open(os.path.join(d,'manifest.json')))
class Bad(Exception): pass
def need(ok,why):
    if not ok: raise Bad(why)
seen=lambda x:[term.look(y) for y in x]
def quits(t):
    t.key('q'); e=time.time()+2
    while time.time()<e:
        if not t.alive(): return
        time.sleep(.05)
    raise Bad('q does not quit')
def sandpile(first,last):
    N=11; ref=[[0]*N for _ in range(N)]; lost=0
    def drop():
        nonlocal lost
        ref[5][5]+=1; todo=[(5,5)]
        while todo:
            r,c=todo.pop()
            while ref[r][c]>=4:
                ref[r][c]-=4
                for a,b in((r+1,c),(r-1,c),(r,c+1),(r,c-1)):
                    if 0<=a<N and 0<=b<N: ref[a][b]+=1; todo.append((a,b))
                    else: lost+=1
    t=Term(d,game)
    try:
        time.sleep(.8); base=cells(t.grab(),m,N,N); look={0:base[0][0]}; moved=0; big=0
        need(all(x==base[0][0] for r in base for x in r),'the empty table does not look the same everywhere')
        for k in range(1,last+1):
            before=[r[:] for r in ref]; drop(); t.key('g'); t0=time.time(); prev=None; since=t0; frames=set()
            while True:
                s=cells(t.grab(),m,N,N); now=time.time(); s=tuple(map(tuple,s))
                if s!=prev: prev=s; since=now; frames.add(s)
                if now-since>.13: break
                need(now-t0<3,'grain %d: still moving after 3 s'%k)
            n=sum(a!=b for x,y in zip(before,ref) for a,b in zip(x,y))
            if n>12: big+=1; moved+=len(frames)>2
            for r in range(N):
                for c in range(N):
                    v=ref[r][c]
                    if v not in look:
                        need(s[r][c] not in look.values(),'grain %d: %d grains look like another number'%(k,v)); look[v]=s[r][c]
                    need(s[r][c]==look[v],'grain %d, cell %d,%d: should hold %d and look %s, looks %s'%(k,r,c,v,look[v],s[r][c]))
        need(big==0 or moved>big*.7,'avalanches not seen: %d of %d'%(moved,big))
        a=t.grab(); time.sleep(1); need(cells(a,m,N,N)==cells(t.grab(),m,N,N),'the table changes at rest')
        quits(t); return '%d grains, every state right, %d fell off, %d/%d large avalanches seen'%(last,lost,moved,big)
    finally: t.close()
D={'w':(-1,0),'s':(1,0),'a':(0,-1),'d':(0,1)}
def snake(i,foods):
    R,C,w=m['rows'],m['cols'],m['wrap']; need(R>=10 and C>=12,'field too small')
    def kind(x):
        ch=''.join(y[0] for y in x); f='%s|%s|%s'%(ch,x[0][1],x[0][2])
        for k in('head','body','food'):
            if ch in m[k] or f in m[k]: return k
    def see():
        P=collections.defaultdict(list)
        for r,row in enumerate(cells(t.grab(),m,R,C)):
            for c,x in enumerate(row):
                k=kind(x)
                if k: P[k].append((r,c))
        return P
    def stable():
        for _ in range(40):
            p=see()
            if len(p['head'])==1: return p
            time.sleep(.01)
        raise Bad('one head expected, seen %s'%p['head'])
    def step(h,k):
        r,c=h[0]+D[k][0],h[1]+D[k][1]
        if w: return r%R,c%C
        return (r,c) if 0<=r<R and 0<=c<C else None
    def nextpos(h,limit=1.5):
        e=time.time()+limit
        while time.time()<e:
            p=stable()
            if p['head'][0]!=h: time.sleep(.025); return stable()
            time.sleep(.004)
    t=Term(d,game)
    try:
        time.sleep(.5); G0=cells(t.grab(),m,R,C); p=stable(); start=len(p['body'])+1; need(2<=start<=5,'starts %d long'%start); need(len(p['food'])==1,'food at start: %s'%p['food'])
        h=p['head'][0]; hist=[]; eaten=0; food=p['food'][0]; spots=[food]; cur=None; t0=time.time(); turned=set(); odd=0
        while eaten<foods:
            need(time.time()-t0<50,'only %d eaten in 50 s'%eaten)
            body=set(p['body']); q=collections.deque([h]); via={h:None}; goal=None
            while q:
                x=q.popleft()
                if x==food: goal=x;break
                for k in D:
                    y=step(x,k)
                    if y and y not in body and y not in via: via[y]=(x,k); q.append(y)
            k=None; x=goal
            while x and via[x]: x,k=via[x]
            if k is None: k=next((k for k in D if step(h,k) and step(h,k) not in body),'w')
            if k!=cur: t.key(k); 
            n=nextpos(h); need(n,'the snake stopped at %s after %d foods, length %d'%(h,eaten,len(body)+1))
            nh=n['head'][0]; dirs=[z for z in D if step(h,z)==nh]
            if dirs: turned.add(dirs[0]); cur=dirs[0]; hist.append(time.time())
            else: odd+=1; cur=None
            if nh==food or (n['food'] and n['food'][0]!=food):
                eaten+=1; e=time.time()+1
                while len(n['food'])!=1 or n['food'][0]==food:
                    need(time.time()<e,'no new food after %d'%eaten); time.sleep(.01); n=stable()
                food=n['food'][0]; need(food not in n['body'],'food on the snake'); spots.append(food); nh=n['head'][0]
            p=n; h=nh
        need(odd<=len(hist)*.1,'%d moves of more than one cell, of %d'%(odd,len(hist)))
        need(len(turned)>=3 or foods<4,'steered only %s'%turned)
        need(len(set(spots))>foods*.6,'food is not random: %s'%spots)
        gaps=sorted(b-a for a,b in zip(hist,hist[1:])); g=gaps[len(gaps)//2]; need(.085<=g<=.29,'%.1f steps a second'%(1/g))
        extra=0; log=[]
        for _ in range(3):
            n=nextpos(h); need(n,'stopped by itself'); h=n['head'][0]; log.append((h,n['food'],len(n['body'])+1))
            if n['food'] and n['food'][0]!=food: extra+=1; food=n['food'][0]
        if extra: print('     run %d: %d more eaten in the last steps'%(i,extra))
        L=len(n['body'])+1; need(L==start+foods+extra,'length %d after %d+%d foods from %d; spots %s, end %s'%(L,foods,extra,start,spots,log))
        G1=cells(t.grab(),m,R,C); left=[(r,c) for r in range(R) for c in range(C) if not kind(G0[r][c]) and not kind(G1[r][c]) and seen(G0[r][c])!=seen(G1[r][c])]
        need(not left,'%d empty cells do not look as at the start, e.g. %s: %s -> %s'%(len(left),left[:1],*((G0[left[0][0]][left[0][1]],G1[left[0][0]][left[0][1]]) if left else (0,0))))
        # curl up: turn the same way until it bites itself
        ring={'w':'d','d':'s','s':'a','a':'w'}; k=cur or 'd'; e=time.time()+15
        while True:
            need(time.time()<e,'it does not die of biting itself'); k=ring[k]; t.key(k); n=nextpos(h,1)
            if not n: break
            h=n['head'][0]
        a=t.grab(); time.sleep(1); need(cells(a,m,R,C)==cells(t.grab(),m,R,C) or see()['head'] in([],[h]),'goes on after the end')
        quits(t); return 'run %d: %d eaten, length right, %.1f steps/s, bites itself and stops'%(i,foods,1/g)
    finally: t.close()
jobs=[lambda:sandpile(1,220)] if game=='sandpile' else [lambda i=i:snake(i,8) for i in range(3)]
bad=0
with ThreadPoolExecutor(4) as ex:
    for f in [ex.submit(j) for j in jobs]:
        try: print('PASS',f.result())
        except Bad as e: print('FAIL',e); bad=1
sys.exit(bad)
