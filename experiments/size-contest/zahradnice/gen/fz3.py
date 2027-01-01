import subprocess,collections,sys,random,re
from concurrent.futures import ThreadPoolExecutor
S='6'*1500; T='0'+S
def f(s):
    n=random.Random(s).randrange(20,2500); seq=[['','w']+['']*18+['a'],['w']+['']*39+['a'],['s']+['']*21+['a'],['a']+['']*37+['w']][s%4];seq=seq*50;
    inp=S; dirk=''
    out=[]
    for i in range(n): out.append(seq[i%len(seq)]+T)
    r=subprocess.run(['../bin/zahradnice-headless','snake.cfg','--screen','24,80','--seed',str(s),'--input','@-'],input=inp+''.join(out),capture_output=True,text=True).stdout
    sc=int(re.search(r'Score: (\d+)',r)[1]); b=r[r.index('\n')+1:]
    return (b.count('5')-1-sc,b.count('6'),b.count('o'),b.count('4'),b.count('0'),'GAME' in b),sc,s,n,r
with ThreadPoolExecutor(8) as e: R=list(e.map(f,range(200)))
c=collections.Counter(x[0] for x in R); print(c, sum(x[1] for x in R))
seen=set()
for k,sc,s,n,o in R:
    if k not in seen and k!=(0,0,1,1,0,False): seen.add(k); print(s,n,sc,k); print('\n'.join(l for l in o.split('\n') if l.strip()))
