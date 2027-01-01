"""meal.py OUT.png: play a few foods and show the frames around the last meal"""
import sys,time,os,json; R=os.path.dirname(os.path.abspath(__file__))+'/../..'; sys.path.insert(0,R+'/judge')
from term import *; from PIL import Image,ImageDraw,ImageFont
import glob
f=ImageFont.truetype(sorted(glob.glob('/usr/share/fonts/**/*Mono*.ttf',recursive=True))[0],16)
d=R+'/zahradnice/snake'; m=json.load(open(d+'/manifest.json')); t=Term(d,'snake'); P=dict(zip('01234567-',['#000','#c22','#2a2','#cc2','#44d','#c3c','#2cc','#ddd','#ddd']))
log=[]; n=0; food=None; e=time.time()+60; cut=None
try:
    time.sleep(.4)
    while time.time()<e:
        g=t.grab(); C=cells(g,m,23,40); pos={}
        for r in range(23):
            for c in range(40):
                w=''.join(x[0] for x in C[r][c])
                for k in('head','food'):
                    if w in m[k]: pos[k]=(r,c)
        if not log or log[-1]!=g: log.append(g)
        if cut and len(log)>=cut: break
        if len(pos)<2: continue
        if food and pos['food']!=food: n+=1; cut=len(log)+3 if n==5 else cut
        food=pos['food']; h=pos['head']
        k='s' if h[0]<food[0] else 'w' if h[0]>food[0] else 'd' if h[1]<food[1] else 'a'
        t.key(k); time.sleep(.03)
finally: t.close()
L=log[-8:]; im=Image.new('RGB',(1620,490*4)); D=ImageDraw.Draw(im)
for i,g in enumerate(L):
    for r,row in enumerate(g):
        for c,x in enumerate(row):
            X=i%2*820+c*10; Y=i//2*490+r*20
            D.rectangle((X,Y,X+9,Y+19),fill='#000' if x[2]=='-' else P[x[2]]); D.text((X,Y),x[0],fill=P[x[1]],font=f)
    D.rectangle((i%2*820,i//2*490,i%2*820+800,i//2*490+480),outline='#555')
im.save(sys.argv[1])
