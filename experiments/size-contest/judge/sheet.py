"""sheet.py DIR GAME OUT.png SEED: a bot plays, frames go to a contact sheet. Not told to contestants."""
import sys,os,time,json,random; sys.path.insert(0,os.path.dirname(os.path.abspath(__file__)))
from term import *; from PIL import Image,ImageDraw,ImageFont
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
W,H=8,16; fn=ImageFont.truetype('/usr/share/fonts/dejavu-sans-mono-fonts/DejaVuSansMono.ttf',13)
pal=['#000000','#cd3131','#0dbc79','#e5e510','#2472c8','#bc3fbc','#11a8cd','#cccccc','#666666','#f14c4c','#23d18b','#f5f543','#3b8eea','#d670d6','#29b8db','#ffffff']
def col(v,df):
    if v=='-': return df
    if '.' in v: return '#%02x%02x%02x'%tuple(map(int,v.split('.')[-3:]))
    n=int(v)
    if n<16: return pal[n]
    if n>231: return '#'+3*('%02x'%(8+10*(n-232)))
    n-=16; q=[0,95,135,175,215,255]; return '#%02x%02x%02x'%(q[n//36],q[n//6%6],q[n%6])
N=3; rows=-(-len(F)//N); im=Image.new('RGB',(N*(80*W+12),rows*(24*H+30)),'#444'); dr=ImageDraw.Draw(im)
for i,(name,g) in enumerate(F):
    g=mask([r[:] for r in g])
    X=i%N*(80*W+12)+4; Y=i//N*(24*H+30)+4; dr.text((X,Y),name,font=fn,fill='white'); Y+=20
    for r,row in enumerate(g):
        for c,(ch,fg,bg,at) in enumerate(row):
            f,b=col(fg,'#cccccc'),col(bg,'#000000')
            if 1 in at and fg.isdigit() and int(fg)<8: f=pal[int(fg)+8]
            if 7 in at: f,b=b,f
            dr.rectangle((X+c*W,Y+r*H,X+c*W+W-1,Y+r*H+H-1),fill=b)
            if ch!=' ': dr.text((X+c*W,Y+r*H),ch,font=fn,fill=f)
im.save(out); print(out,len(F),'frames')
