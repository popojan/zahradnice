import sys,tty,select,time,os
tty.setcbreak(0);N=11;B=os.environ.get('BUG');g=[[0]*N for _ in range(N)]
def show():
    print('\x1b[H\x1b[?25l'+'\n'.join(''.join('\x1b[4%dm%d \x1b[0m'%(min(v,7),v) for v in r) for r in g),end='',flush=True)
print('\x1b[2J');show()
while 1:
    k=sys.stdin.read(1)
    if k=='q':break
    if k=='g':
        g[5][5]+=1
        while 1:
            if B!='jump': show()
            T=[(r,c) for r in range(N) for c in range(N) if g[r][c]>=4]
            if not T:break
            for r,c in T:
                g[r][c]-=4
                for a,b in((r+1,c),(r-1,c),(r,c+1),(r,c-1)):
                    if B=='wrap': g[a%N][b%N]+=1
                    elif 0<=a<N and 0<=b<N:g[a][b]+=1
            time.sleep(.0 if B=='jump' else .03)
        show()
