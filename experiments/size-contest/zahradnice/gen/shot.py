"""shot.py OUT.png DIR GAME KEYS SECONDS"""
import sys,time,os; sys.path.insert(0,os.path.dirname(os.path.abspath(__file__))+'/../../judge')
from term import *; from PIL import Image,ImageDraw,ImageFont
import glob
f=ImageFont.truetype(sorted(glob.glob('/usr/share/fonts/**/*Mono*.ttf',recursive=True))[0],16)
o,d,g,k,s=sys.argv[1:6]; t=Term(d,g)
P=dict(zip('01234567-',['#000','#c22','#2a2','#cc2','#44d','#c3c','#2cc','#ddd','#ddd']))
N=int(sys.argv[6]) if len(sys.argv)>6 else 1; Gs=[]
try:
    time.sleep(.5)
    for c in k: t.key(c); time.sleep(.15)
    time.sleep(float(s))
    for _ in range(N): Gs.append(t.grab()); time.sleep(.1)
finally: t.close()
im=Image.new('RGB',(800,480*N)); D=ImageDraw.Draw(im)
for q,G in enumerate(Gs):
  for r,row in enumerate(G):
    for c,x in enumerate(row):
        bg='#000' if x[2]=='-' else P.get(x[2],'#888'); y=r*20+480*q
        D.rectangle((c*10,y,c*10+9,y+19),fill=bg); D.text((c*10,y),x[0],fill=P.get(x[1],'#888'),font=f)
im.save(o)
