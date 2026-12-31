import sys,tty,select,time,os,random
tty.setcbreak(0);R,C=12,20;B=os.environ.get('BUG');s=[(5,5),(5,4),(5,3)];d=(0,1);f=(8,9);dead=0
D={'w':(-1,0),'s':(1,0),'a':(0,-1),'d':(0,1)};print('\x1b[2J')
while 1:
    print('\x1b[?25l\x1b[H'+'\n'.join(''.join('@' if (r,c)==s[0] else 'o' if (r,c) in s else '*' if (r,c)==f else '.' for c in range(C)) for r in range(R))+('\nover' if dead else ''),end='',flush=True)
    e=time.time()+.14
    while time.time()<e:
        if select.select([0],[],[],max(0,e-time.time()))[0]:
            k=os.read(0,1).decode()
            if k=='q':sys.exit()
            if k in D and D[k]!=(-d[0],-d[1]):d=D[k]
    if dead:continue
    n=((s[0][0]+d[0])%R,(s[0][1]+d[1])%C)
    if n in s[:-1] and B!='immortal':dead=1;continue
    s.insert(0,n)
    if n==f:
        while f in s:f=(random.randrange(R),random.randrange(C))
        if B=='nogrow':s.pop()
    else:s.pop()
