import gzip,re,random,itertools,sys,os
z=lambda s:len(gzip.compress(s.encode(),9,mtime=0))
# $x: a variable; {a|b|c}: alternatives, one is taken
A=r'''os.execute"stty cbreak -echo"print"\27c\27[?25lg: drop a grain  q: quit"⟦$s=(" "):rep(12)..("00000000000 "):rep(11)..(" "):rep(12)¦$r=(" "):rep(12)$s=$r..("00000000000 "):rep(11)..$r ¦$s=(" "):rep(12)$s=$s..("00000000000 "):rep(11)..$s ¦$s=(" "):rep(12)..(" 00000000000"):rep(11)..(" "):rep(12)¦$s="            "..("00000000000 "):rep(11).."           "¦$s="            "..("00000000000 "):rep(11).."            "¦$s="            "$s=$s..("00000000000 "):rep(11)..$s ¦$s=("%144s%12s"):format(("00000000000 "):rep(11),"")⟧repeat ⟦$o=$s $s=¦$o,$s=$s,⟧$s:gsub("()(%d)",function($p,$c)$c=$c%4⟦+$s:byte($p+1)//52+$s:byte($p-1)//52+$s:byte($p+12)//52+$s:byte($p-12)//52¦+$s:byte($p-12)//52+$s:byte($p-1)//52+$s:byte($p+1)//52+$s:byte($p+12)//52⟧⟦+($p==§c and $k=="g"and 1 or 0)¦if $p==§c and $k=="g"then $c=$c+1 end ⟧⟦print("\27["..$p//12+6 ..";"..$p%12*2+28 .."H\27[48;5;"..$c*11+18 .."m  ")¦print(("\27[%d;%dH\27[48;5;%dm  "):format($p//12+6,$p%12*2+28,$c*11+18))⟧return $c end)$t=os.clock()+.⟦05¦04⟧ repeat until os.clock()>$t $k=$o==$s and io.read(1)until $k=="q"os.execute"stty sane"print"\27c"'''
B=r'''os.execute"stty cbreak -echo min 0 time 1"print"\27c\27[?25l"$s={}function $P($p,$c)$s[$p]=$c ⟦print("\27["..$p%21+2 ..";"..$p%32*2+8 .."H\27[48;5;"..$c.."m  ")¦print(("\27[%d;%dH\27[48;5;%dm  "):format($p%21+2,$p%32*2+8,$c))⟧end for $p=0,671 do $P($p,17)end $D={⟦w=-64,s=64,a=63,d=-63¦w=-64,s=64,d=-63,a=63¦d=-63,a=63,s=64,w=-64¦s=64,w=-64,a=63,d=-63¦a=63,d=-63,w=-64,s=64¦a=63,w=-64,d=-63,s=64⟧}⟦$d=-63 $h=§h ¦$h=§h $d=-63 ¦$d=-63 $h=§h ¦$h,$d=§h,-63 ⟧⟦$m="SCORE "$l=-1 ¦$l=-1 $m="SCORE "⟧$T=$h ⟦$s[§f]=1 ¦$P(§f,1)⟧repeat ⟦$t=0 repeat $o=io.read(1)$t=$o and $t+1 or $t+3 $k=$o or $k until $t>3 ¦$t=0 repeat $o=io.read(1)$k=$o or $k $t=$t+($o and 1 or 3)until $t>3 ¦$t=4 repeat $o=io.read(1)$k=$o or $k $t=$t-($o and 1 or 3)until $t<1 ¦$t=0 repeat $t=$t+1 $o=io.read(1)if $o then $k=$o else $t=$t+2 end until $t>3 ¦$t=0 repeat $o=io.read(1)$k=$o or $k $t=$t+1+($o and 0 or 2)until $t>3 ⟧$d=$D[$k]~=-$d and $D[$k]or $d $n=($h+$d)%672 if $s[$n]<1 then $D={}$m="GAME OVER "else $P($h,2)$s[$h]=-$n ⟦$h=$n if $s[$h]<2 then¦$h=$n if $s[$n]<2 then⟧ repeat $p=math.random⟦(671)¦(#$s)⟧until $s[$p]>1 $P($p,1)$l=$l+1 else ⟦$p=-$s[$T]$P($T,17)$T=$p¦$p=$T $T=-$s[$p]$P($p,17)⟧end $P($h,3)end print("\27[;34H\27[m"..$m..$l)until $k=="q"os.execute"stty sane"print"\27c"'''
R=re.compile('⟦(.*?)⟧',re.S)
def build(T,names,ch,sep):
    it=iter(ch); T=R.sub(lambda m:(lambda o:o[next(it)%len(o)])(m[1].split('¦')),T)
    T=re.sub(r'\$(\w)',lambda m:names[m[1]],T)
    h=330+ch[-1]*7
    T=T.replace('§h',str(h)).replace('§f',str(h-63)).replace('§c','79'if '" 000' in T else '78')
    return T
vs=lambda T:sorted(set(re.findall(r'\$(\w)',T)))
va,vb=vs(A),vs(B); na,nb=len(R.findall(A)),len(R.findall(B))
L='abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_'
def score(x): return z(build(A,x[0],x[2],0)+build(B,x[1],x[3],0)); os.system('luac -p sandpile/sandpile.lua snake/snake.lua; lua -e "assert(loadfile[[snake/snake.lua]])assert(loadfile[[sandpile/sandpile.lua]])"')
def run(seed,n):
    r=random.Random(seed); x=[{v:v for v in va},{v:v for v in vb},[r.randrange(4)for _ in range(na)],[r.randrange(4)for _ in range(nb)]+[0]]
    s=score(x); best=(s,x)
    for i in range(n):
        y=[dict(x[0]),dict(x[1]),x[2][:],x[3][:]]
        for _ in range(r.choice((1,1,2))):
            if r.random()<.2: q=r.choice(y[2:]); q[r.randrange(len(q))]=r.randrange(24)
            else:
                q=y[r.randrange(2)]; v=r.choice(list(q)); a=r.choice(L); u=[w for w in q if q[w]==a]
                if u: q[u[0]]=q[v]
                q[v]=a
        t=score(y)
        if t<=s or r.random()<.04 and t<=s+1: x,s=y,t
        if s<best[0]: best=(s,x)
    return best
if __name__=='__main__':
    from multiprocessing import Pool
    os.nice(15)
    with Pool(6) as p: res=p.starmap(run,[(i+50,20000)for i in range(12)])
    res.sort(key=lambda x:x[0]); print([r[0] for r in res]); x=res[0][1]; print(x)
    open('sandpile/sandpile.lua','w').write(build(A,x[0],x[2],0)); open('snake/snake.lua','w').write(build(B,x[1],x[3],0)); os.system('luac -p sandpile/sandpile.lua snake/snake.lua; lua -e "assert(loadfile[[snake/snake.lua]])assert(loadfile[[sandpile/sandpile.lua]])"')
