N=11;t={(r,c):0 for r in range(N) for c in range(N)};S=M=0
for g in range(3000):
  t[5,5]+=1;k=0
  while max(t.values())>3:
    M=max(M,max(t.values()));k+=1
    t={(r,c):t[r,c]%4+sum(t.get(x,0)//4 for x in((r+1,c),(r-1,c),(r,c+1),(r,c-1))) for r,c in t}
  S=max(S,k)
print("steps",S,"max",M)
