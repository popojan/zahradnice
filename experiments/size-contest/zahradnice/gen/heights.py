import random,sys
N=11
def run(cap,grains,seed,W=1):
    random.seed(seed); d={(r,c):0 for r in range(N) for c in range(N)}; mail=set(); mxh=0; res=[]
    for g in range(grains):
        mail.add((5,5)); st=0;act={(5,5)}
        while 1:
            L=[]
            for p in mail:
                if p not in d or d[p]<cap: L.append((0,p))
            for p in act:
                if d.get(p,0)>=4:
                    r,c=p
                    if all(q not in mail for q in((r+1,c),(r-1,c),(r,c+1),(r,c-1))): L.append((1,p))
            if not L:
                if mail or any(v>3 for v in d.values()): return 'DEADLOCK',g,mxh,max(res)
                break
            k,p=random.choices(L,[W if x[0] else 1 for x in L])[0]; st+=1
            if k==0:
                mail.discard(p)
                if p in d: d[p]+=1; mxh=max(mxh,d[p]); act.add(p)
            else:
                d[p]-=4; r,c=p
                if d[p]<4: act.discard(p)
                mail|={(r+1,c),(r-1,c),(r,c+1),(r,c-1)}
        res.append(st)
    return 'ok',mxh,max(res),max(res[:220]),sum(x>20 for x in res)

print('---')
import multiprocessing as M
def f(a): return run(*a)
with M.get_context('fork').Pool() as p:
    for cap in(5,6):
      for W in (.1,9,99):
        r=p.map(f,[(cap,2500,'x%d'%s,W) for s in range(32)]); print(cap,W,sum(x[0]!='ok' for x in r),max(x[1] for x in r if x[0]=='ok') if any(x[0]=='ok' for x in r) else '')
