from math import sqrt
L=[0,95,135,175,215,255]
def rgb(n):
    if n>231: return (8+10*(n-232),)*3
    n-=16; return L[n//36],L[n//6%6],L[n%6]
def lab(n):
    r,g,b=[(x/255/12.92 if x/255<=.04045 else ((x/255+.055)/1.055)**2.4) for x in rgb(n)]
    X=(.4124*r+.3576*g+.1805*b)/.9505;Y=.2126*r+.7152*g+.0722*b;Z=(.0193*r+.1192*g+.9505*b)/1.089
    f=lambda t:t**(1/3) if t>.008856 else 7.787*t+16/116
    return 116*f(Y)-16,500*(f(X)-f(Y)),200*(f(Y)-f(Z))
d=lambda a,b:sqrt(sum((x-y)**2 for x,y in zip(lab(a),lab(b))))
o=[]
def e(a,b):
    L1,a1,b1=lab(a);L2,a2,b2=lab(b);C1=sqrt(a1*a1+b1*b1);C2=sqrt(a2*a2+b2*b2);dC=C1-C2
    H=max(0,(a1-a2)**2+(b1-b2)**2-dC*dC);C=sqrt(C1*C2)
    return sqrt((L1-L2)**2+(dC/(1+.045*C))**2+H/(1+.015*C)**2)
o=[]
for a in range(16,255):
  for b in range(1,60):
    v=[a+b*c for c in range(7)]
    if v[-1]>255: continue
    l=[lab(x)[0] for x in v]
    if not(12<l[0]<40 and l[0]<l[1] and l[0]<l[2]<l[3]): continue
    o.append((round(min(e(v[i],v[j]) for i in range(5) for j in range(i)),1),a,b,[('%02x%02x%02x'%rgb(x)) for x in v]))
for x in sorted(o,reverse=1)[:16]:print(x)
