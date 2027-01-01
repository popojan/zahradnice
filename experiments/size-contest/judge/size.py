"""size.py LANG: bytes of everything but manifest.json, each file and all together, gzip -9."""
import sys,os,gzip
g=lambda b:len(gzip.compress(b,9,mtime=0)); L=sys.argv[1]; root=os.path.join(os.path.dirname(os.path.abspath(__file__)),'..',L); al=b''
fs=[]
for d in('.','lib','sandpile','snake'):
    p=os.path.join(root,d)
    if os.path.isdir(p): fs+=[os.path.join(p,f) for f in sorted(os.listdir(p)) if os.path.isfile(os.path.join(p,f)) and f.endswith(('.cfg','.lua'))]
for f in fs: b=open(f,'rb').read(); al+=b; print('%6d  gz %5d  %s'%(len(b),g(b),os.path.relpath(f,root)))
print('%6d  gz %5d  ALL, in one gzip: the score'%(len(al),g(al)))
