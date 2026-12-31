import sys,time; sys.path.insert(0,'judge'); from term import *
t=Term('lua/snake','snake'); time.sleep(.5); m=json=__import__('json').load(open('lua/snake/manifest.json'))
p=None;L=[];G=[];e=time.time()+3
while time.time()<e:
    a=time.time(); s=t.grab(); b=time.time(); G.append(b-a)
    h=[(r,c) for r,row in enumerate(cells(s,m,21,32)) for c,x in enumerate(row) if x[0][1]=='-' and x[0][2]=='3']
    if h!=p: L.append((round(b*1000)%100000,h)); p=h
t.close(); print(L); print('grab ms avg %.1f max %.1f'%(1e3*sum(G)/len(G),1e3*max(G)))
