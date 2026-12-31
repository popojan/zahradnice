"""Search over equivalent spellings of both games for the smallest gzip. opt.py SEED ITERS [flags]"""
import random,gzip,zlib,json,os,sys,math,copy
A='@'
def hbody(L,R,g1,g2):
    # L,R: dict (r,c)->ch, anchor at 0,0
    rows=[r for r,_ in L|R]; r0,r1=min(rows),max(rows)
    ml=-min(c for _,c in L); mb=ml+max(c for _,c in L)+1+g1
    a3=mb+1+g2-min(c for r,c in R)
    out=[]
    for r in range(r0,r1+1):
        d={ml+c:v for (q,c),v in L.items() if q==r}
        if r==0: d[mb]=A
        for (q,c),v in R.items():
            if q==r: d[a3+c]=v
        out.append(''.join(d.get(i,' ') for i in range(max(d)+1)) if d else '')
    return '\n'.join(out)
def vbody(L,R,g1,p1,p2,pb):
    ml=p1-min(c for _,c in L); mr=p2-min(c for _,c in R)
    if mr>ml: return None
    out=[]
    for D,m in((L,ml),(None,0),(R,mr)):
        if D is None: out+=['']*g1+[' '*pb+A]; continue
        rs=[r for r,_ in D]
        for r in range(min(rs),max(rs)+1):
            d={m+c:v for (q,c),v in D.items() if q==r}
            out.append(''.join(d.get(i,' ') for i in range(max(d)+1)) if d else '')
    if out[0]=='': return None
    return '\n'.join(out)
def forms(L,R):
    s=[]
    for g1 in range(3):
        for g2 in range(3): s.append(hbody(L,R,g1,g2))
    for g1 in range(2):
        for p1 in range(3):
            for p2 in range(3):
                for pb in range(2): s.append(vbody(L,R,g1,p1,p2,pb))
    ok=[]
    for b in s:
        if not b or b in ok: continue
        if any(l[:1] in('=','#','^') for l in b.split('\n')): continue
        ok.append(b)
    return ok
AT={(0,0):A}
DIR={'w':(-1,0),'a':(0,-2),'s':(1,0),'d':(0,2)}
FL=[(0,4),(1,2),(0,-4),(1,0),(-1,0),(2,2),(1,-2),(-1,2),(0,6),(0,8),(2,0),(-2,0),(0,-2),(0,2),(1,4),(-1,-2)]
def shift(D,o): return {(r-o[0],c-o[1]):v for (r,c),v in D.items()}
def move_forms(k):
    d=DIR[k]; s=[]
    for f in FL:
        if f==d: continue
        s+=forms({(0,0):A,(0,1):k,d:'&'},{(0,0):A,d:'<H>',(d[0],d[1]+1):k,f:'&'})
    return s
def walk_forms(k,mode):
    d=DIR[k]
    if mode: return forms({(0,0):A,(0,1):k,d:'&'},{(0,0):A,(0,1):k,d:'&'})
    q=(-d[0],-d[1])
    return forms({(0,0):A,q:'<o>',(q[0],q[1]+1):k},{(0,0):A,q:'<X>'})
MF={k:move_forms(k) for k in DIR}; WF={m:{k:walk_forms(k,m) for k in DIR} for m in(0,1)}
one=lambda e,ge=(0,1):['@'+' '*a+'@'+' '*b+'@'+e for a in ge for b in ge]
row='0~'*11; pre=[]
for p in(3,4,5):
    for g in(0,1): 
        L=['@','@']+[(' '*p if i!=5 else '@'+' '*(p-1))+row for i in range(11)]
        if g: L.insert(1,'')
        pre.append('\n'.join(L))
top=forms({(0,0):A,(0,-1):'~',(0,3):'~',(-1,1):'~',(1,1):'~'},{(0,0):A,(0,-1):'<o>',(0,3):'<o>',(-1,1):'<o>',(1,1):'<o>'})
CAP=6; T01=eval(os.environ.get("TT","(2.5,.25)"))
class V: # a choice
    pass
# program = list of (headers list, forms list); mutable state picks
def sand():
    return dict(rules=[[['#control <Q> quit'],0],[['#timing <T> 1'],0],[['^<s>'+(' '*20+'cc' if opt.get('sc',1) else 'cl')],0],
             [['==<s><T><S>04'],pre],
             [['==<S>g','=<Q><S>q'],None],
             [['==<o><T>~0%d%d%d'%((n+1)%4 if n+1!=4 else 4,n,n+1) if 0 else '==<o><T>~0%d%d%d'%([4,1,2,3][(n+1)%4],n,n+1) for n in range(CAP)]+['==<o><T>~<e>0~~'],forms({(0,0):A,(0,-1):'&'},{(0,0):A,(0,-1):'&'})],
             [['==%d<T>%d0%d'%(n,n-4,[4,1,2,3][n-4]) for n in range(4,CAP+1)],top]])
def snake(o):
    hc=bc='<HC>';W=o['wt'];m=o['walk']
    HN='<h>' if o['promo'] else '<H>'
    r=[]
    small=['=<Q><F>q','=<Q>Gq']
    opp=dict(w='s',s='w',a='d',d='a')
    small+=['==<H>%s<k><PC>%s%s'%(k,opp[k] if o['rev'] else '<c>',k) for k in 'wasd']
    r.append([small,[b.replace('@','@!',1) for b in one('&')] if o['rev'] else one('&')])
    for k in 'wasd':
        r.append([['==<H><t><X><PC>~','==<H><t><o><EC><F><f> 1'],[b.replace('<H>',HN) for b in MF[k]]])
        r.append([['==<o><T><X>%s<X><o>'%bc if m else '==<X><T><o>'+bc],WF[m][k]])
    r.append([['==<X><T>~<e>0<1><2><3>0 1e-9'],one('.' if o['dots'] else '~')])
    r.append([['==<H><t>G<DC><4><5><6>0 1e-9'],one('AME OVER')])
    r.append([['==<f><T>$'],3])
    r.append([['==<f><T><F><FC><7><8><9>0 .01'],[('@.' if o['dots'] else '@~')+' '*a+'@'+' '*b+'@~' for a in(0,1) for b in(0,1)]])
    return dict(rules=[[[x],0] for x in ['#control <Q> quit','#timing <T> 0','#timing <t> '+str(o['tick']),'#transient <f>']+['^ .**']*o['dots']+['^<f><fp>','^<sn><sp>']]+r)
COL=dict(HC=['22','33','66','55'],PC=['11','22','33','55','66'],DC=['71','01'],FC=['11','33','55','66','22'],EC=['x'])
FREE=' '*20+'~~~~'+''.join(chr(i) for i in range(33,127) if i!=60)
UP='ABCDEFGHIJKLMNOPQRSTUVWXYZ'; LO='bcefhijklmnoprtuvxyz'; DG='0123456789'
def init(opt):
    st={}
    st['A']={'s':'s','S':'>','o':'o','T':'T','Q':'Q','e':'0'}
    st['B']={'H':opt['H'],'h':'h','o':'o','X':'X','F':'F','f':'f','T':'T','t':'t','Q':'Q','e':'7','HC':'22','PC':'33','EC':'38','DC':'71','FC':'11','k':' ','c':' ',**{str(i):' ' for i in range(1,10)}}
    st['a']=sand(); st['b']=snake(opt); st['opt']=opt
    for p in 'ab':
        for r in st[p]['rules']:
            r.append(0)
    return st
def flys():
    P={'u':0,'l':22,'c':11}; out=[]
    for dr in(1,-1,2,-2):
      for dc in range(-9,10):
        for fp in('ul','ll','cl','uc','lc','cc'):
          for sp in('ul','ll','cl','uc','lc','cc'):
            for n in(2,3,4):
              if sp[1]=='c' and n!=3: continue
              c=19 if sp[1]=='c' else 0
              S={(P[sp[0]],c+i) for i in range(n)}; p=(P[fp[0]],20 if fp[1]=='c' else 0); k=0; seen=1
              while p not in S and k<930: p=((p[0]+dr)%23,(p[1]+dc)%40); k+=1
              if 750<=k<930: out.append((dr,dc,fp,sp,n))
    return out
FLY=flys()
FF={(r,c):forms({(0,0):A},{(0,0):A,(r,2*c):'<f>'}) for r in(1,-1,2,-2) for c in range(-9,10)}
def drop(st):
    # S sits p columns left of the table in the middle row; the middle mail is at p+11
    b=st['a']['rules']
    d=next(r for r in b if r[1] is pre or r[1]==pre); p=(3,3,4,4,5,5)[d[2]]
    x=next(r for r in b if '==<S>g' in r[0])
    return p,x
def render(st):
    txt=[]; (dr,dc,fp,sp,n),fi=st.get('fly',(FLY[0],0)); ff=FF[dr,dc]
    for p,P in(('a','A'),('b','B')):
        g=st[p]; out=[]
        if p=='a': pp,x=drop(st)
        for r in g['rules']:
            out+=r[0]
            if r[1]==0: continue
            if r[1]==3: out.append(ff[fi%len(ff)]); continue
            out.append('@@@'+' '*(pp+10)+'<o>' if r[1] is None else r[1][r[2]])
        s='\n'.join(out)
        if p=='b': s=s.replace('<fp>',fp).replace('<sp>',sp).replace('<sn>','<o>d'*(n-1)+'<H>d')
        for k,v in st[P].items(): s=s.replace('<'+k+'>',v)
        txt.append(s)
    return txt[0]+'\n'*st.get('nl',1),txt[1]+'\n'*st.get('nl2',0)
def size(st):
    for p in 'ab':
        q=c=e=0
        for r in st[p]['rules']:
            h=r[0][0]
            if h[0]=='=': q=1
            if q and h[0]=='^' or not c and any('=<Q>' in x for x in r[0]): return 9999
            if h[:4]=='#con': c=1
            if h in('^ .**','^'): e=1
            if p=='b' and h[0]=='^' and st['opt']['dots'] and not e: return 9999
    a,b=render(st); return len(gzip.compress((a+b).encode(),9,mtime=0))
def bits(st):
    a,b=render(st); d=(a+b).encode()
    return len(gzip.compress(d,9,mtime=0))
def mutate(st,rng):
    s=dict(st); w=rng.random(); p=rng.choice('ab') if rng.random()<.35 else 'b'
    P=p.upper()
    def cp():
        g=dict(s[p]); g['rules']=[[list(r[0]),r[1],r[2]] for r in g['rules']]; s[p]=g; return g
    if w<.03: s['fly']=(rng.choice(FLY) if rng.random()<.6 else s['fly'][0],rng.randrange(40))
    elif w<.3:
        g=cp(); R=g['rules']; i=rng.randrange(len(R)); r=R.pop(i); R.insert(rng.randrange(len(R)+1),r)
    elif w<.4:
        g=cp(); r=rng.choice(g['rules'])[0]; i=rng.randrange(len(r)); h=r.pop(i); r.insert(rng.randrange(len(r)+1),h)
    elif w<.75:
        g=cp(); r=rng.choice([r for r in g['rules'] if type(r[1])==list]); r[2]=rng.randrange(len(r[1]))
        if rng.random()<.3: r=rng.choice([r for r in g['rules'] if type(r[1])==list]); r[2]=rng.randrange(len(r[1]))
    elif w<.8:
        g=cp()
        R=g['rules']; i=rng.randrange(len(R)); j=rng.randrange(len(R)); k=i+rng.randrange(1,5); c=R[i:k]; del R[i:k]; R[j:j]=c
    elif w<.83:
        g=cp(); 
        if p=='b':
            for r in g['rules']: r[0]=[('#timing <t> %d'%rng.choice([170,171,172,174,175,176,177,178,180,181,182,184,185,186,188,190,191]) if x.startswith('#timing <t>') else x) for x in r[0]]
    else:
        m=dict(s[P]); k=rng.choice(list(m))
        if k in COL:
            if k=='EC': return st
            m[k]=rng.choice(COL[k]); m['EC']=m['PC'][1]+'8'; s[P]=m
            return st if P=='A' or len({m['HC'][1],m['PC'][1],m['FC'][1]})<3 else s
        if k in 'ck123456789':
            m[k]=rng.choice(' H') if k=='k' else rng.choice(FREE); s[P]=m
            if k=='k' and m[k]=='H': m[k]='<H>'
            return s
        if P=='A': pool={'s':UP+LO+'s','S':'>:+gg','o':'o.x+','T':UP+LO+DG,'Q':UP+LO+DG,'e':'01234567'}[k]
        else:
            pool={'e':'7','H':opt['Hp']}.get(k,UP+LO+DG)
            if k in 'Tt' : pool=UP+LO+DG+'~'if 0 else UP+LO+DG
        v=rng.choice(pool)
        if k!='e':
            if P=='A' and k in 'soS' and v in DG+'GgQq'[:0]: return st
            for j in m:
                if j!=k and j not in 'eck123456789' and j not in COL and m[j]==v:
                    # symbols on the board vs triggers vs controls live apart
                    grp=lambda z:'t' if z in 'Tt' else 'q' if z=='Q' else 'b'
                    if grp(j)==grp(k): m[j]=m[k] if (m[k] in (UP+LO+DG) and j not in('S','H') ) else m[j]
                    if grp(j)==grp(k) and m[j]==v: return st
            if P=='B' and k not in 'TtQ' and (v in 'Gwasd'): return st
        m[k]=v
        if P=='B':
            bd=[m[z] for z in 'HhoXFf']
            if len(set(bd))<6 or set(bd)&set('GAMEOVRwasd') or m['T']==m['t'] : return st
            if {m['T'],m['t']}&set('wasdq'): return st
            if m['Q'] in 'G' and 0: return st
            if m['F'] in DG and 0: return st
        else:
            if m['T'] in 'gq' or m['s']=='g' or len({m['s'],m['S'],m['o']})<3: return st
        s[P]=m
    return s
opt=dict(hc='33',bc='22',wt=0,walk=1,promo=0,pc='02',fc='11',tick=180,n=3,H='H',Hp=UP+LO+DG)
def go(seed,iters,o):
    global opt; opt=dict(opt,**o)
    rng=random.Random(seed); st=init(opt); cur=size(st); best,bs=cur,st; T0,T1=T01
    st['fly']=(rng.choice(FLY),0)
    cur=size(st); best=cur
    for i in range(iters):
        T=T0*(T1/T0)**(i/iters); n=mutate(st,rng)
        if rng.random()<.3: n=mutate(n,rng)
        if n is st: continue
        c=size(n)
        if c<=cur or rng.random()<math.exp((cur-c)/T): st,cur=n,c
        if cur<best: best,bs=cur,st
    return best,render(bs),{'B':bs['B']}
if __name__=='__main__':
    import multiprocessing as M,ast
    seeds,iters=int(sys.argv[1]),int(sys.argv[2]); outp=sys.argv[3]; variants=[ast.literal_eval(x) for x in sys.argv[4:]] or [{}]
    with M.get_context('fork').Pool() as p:
        jobs=[(v,p.apply_async(go,(s,iters,v))) for v in variants for s in range(int(os.environ.get('S0',0)),int(os.environ.get('S0',0))+seeds)]
        res={}
        for v,j in jobs: b=j.get(); res.setdefault(str(v),[]).append(b)
    allb=[]
    for v,l in res.items(): l.sort(key=lambda x:x[0]); print(v,[x[0] for x in l]); allb.append((l[0][0],v,(*l[0][1],l[0][2]['B'])))
    allb.sort(); os.makedirs(outp,exist_ok=True)
    for i,(b,v,t) in enumerate(allb):
        open('%s/%d.sand'%(outp,i),'w').write(t[0]); open('%s/%d.snake'%(outp,i),'w').write(t[1]); json.dump(t[2],open('%s/%d.json'%(outp,i),'w'))
