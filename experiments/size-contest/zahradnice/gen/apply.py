"""apply.py PREFIX: install PREFIX.sand and PREFIX.snake with manifests derived from them"""
import sys,re,json,os
p=sys.argv[1]; root=os.path.dirname(os.path.abspath(__file__))+'/..'
a,b=open(p+'.sand').read(),open(p+'.snake').read()
open(root+'/sandpile/sandpile.cfg','w').write(a); open(root+'/snake/snake.cfg','w').write(b)
tab=max(re.findall(r'\n( *)0~0~',a),key=len); w=re.search(r'\^(.+)(c[cl])\n',a); s=len(w[1])
col=(40-(s-1)//2 if w[2]=='cc' else 0)+len(tab)
json.dump({"origin":[7,col],"pitch":[1,2],"width":2},open(root+'/sandpile/manifest.json','w'))
m=json.load(open(p+'.json')); o,H,X,F=(m[k] for k in 'oHXF'); hs=[H]
json.dump({"origin":[1,0],"pitch":[1,2],"width":2,"rows":23,"cols":40,"wrap":True,"head":[h+d for h in hs for d in'wasd']+['GA'],"body":[x+d for x in (o,X) for d in 'wasd'],"food":[F+' ']},open(root+'/snake/manifest.json','w'))
