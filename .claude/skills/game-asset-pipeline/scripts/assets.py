"""Deterministic asset utilities. Requires Pillow and NumPy. Never overwrites inputs."""
import argparse,json
from pathlib import Path
from PIL import Image
import numpy as np

def save(im,p):
 p=Path(p); p.parent.mkdir(parents=True,exist_ok=True)
 if p.exists(): raise FileExistsError(p)
 im.save(p)
def run(a):
 if a.cmd=='validate':
  base=Path(a.manifest).parent; results=[]
  for x in json.loads(Path(a.manifest).read_text())['assets']:
   try:
    with Image.open(base/x['path']) as im:
     im.load(); ok=im.size==(x['width'],x['height']) and (not x.get('alpha') or 'A' in im.getbands()); results.append({'id':x['id'],'pass':ok})
   except Exception as e: results.append({'id':x['id'],'pass':False,'error':str(e)})
  print(json.dumps(results,indent=2)); return 0 if all(x['pass'] for x in results) else 1
 if a.cmd=='atlas':
  ims=[Image.open(p).convert('RGBA') for p in a.inputs]; w=sum(i.width+2*a.pad for i in ims); h=max(i.height+2*a.pad for i in ims); out=Image.new('RGBA',(w,h)); x=0; rects=[]
  for p,im in zip(a.inputs,ims):
   arr=np.pad(np.asarray(im),((a.pad,a.pad),(a.pad,a.pad),(0,0)),mode='edge'); out.paste(Image.fromarray(arr),(x,0)); rects.append({'source':p,'rect':[x+a.pad,a.pad,im.width,im.height]}); x+=im.width+2*a.pad
  meta=Path(a.output+'.json');
  if meta.exists(): raise FileExistsError(meta)
  save(out,a.output); meta.write_text(json.dumps(rects,indent=2)); return 0
 im=Image.open(a.input).convert('RGBA'); arr=np.array(im)
 if a.cmd=='key':
  rgb=np.array(list(bytes.fromhex(a.color.lstrip('#')))); mask=np.max(np.abs(arr[:,:,:3].astype(int)-rgb),axis=2)<=a.tolerance; arr[mask,3]=0; save(Image.fromarray(arr),a.output)
 elif a.cmd=='resize': save(im.resize((a.width,a.height),Image.Resampling.NEAREST),a.output)
 elif a.cmd=='palette':
  pal=np.array([list(bytes.fromhex(c.lstrip('#'))) for c in a.colors],dtype=np.int32); rgb=arr[:,:,:3].astype(np.int32); idx=np.argmin(((rgb[:,:,None,:]-pal[None,None,:,:])**2).sum(axis=3),axis=2); arr[:,:,:3]=pal[idx]; save(Image.fromarray(arr),a.output)
 elif a.cmd=='extract':
  if im.width%a.width or im.height%a.height: raise ValueError('Sheet not divisible by cell dimensions')
  for y in range(0,im.height,a.height):
   for x in range(0,im.width,a.width): save(im.crop((x,y,x+a.width,y+a.height)),Path(a.output)/f'{y//a.height:03}_{x//a.width:03}.png')
 elif a.cmd=='tile':
  f=arr.astype(float); print(json.dumps({'horizontal_edge_mae':float(np.abs(f[:,0]-f[:,-1]).mean()),'vertical_edge_mae':float(np.abs(f[0]-f[-1]).mean())})); out=Image.new('RGBA',(im.width*3,im.height*3));
  for y in range(3):
   for x in range(3): out.paste(im,(x*im.width,y*im.height))
  save(out,a.output)
 elif a.cmd=='animation':
  if im.width%a.width or im.height%a.height: raise ValueError('Invalid cell grid')
  frames=[im.crop((x,y,x+a.width,y+a.height)) for y in range(0,im.height,a.height) for x in range(0,im.width,a.width)]; print(json.dumps([f.getchannel('A').getbbox() for f in frames])); p=Path(a.output); p.parent.mkdir(parents=True,exist_ok=True)
  if p.exists(): raise FileExistsError(p)
  frames[0].save(p,save_all=True,append_images=frames[1:],duration=a.duration,loop=0,disposal=2)
 return 0
if __name__=='__main__':
 p=argparse.ArgumentParser(description=__doc__); s=p.add_subparsers(dest='cmd',required=True)
 for cmd in ['key','resize','palette','extract','tile','animation']:
  q=s.add_parser(cmd); q.add_argument('input'); q.add_argument('output')
  if cmd in ['resize','extract','animation']: q.add_argument('width',type=int); q.add_argument('height',type=int)
  if cmd=='key': q.add_argument('color'); q.add_argument('--tolerance',type=int,default=0)
  if cmd=='palette': q.add_argument('colors',nargs='+')
  if cmd=='animation': q.add_argument('--duration',type=int,default=100)
 q=s.add_parser('validate'); q.add_argument('manifest'); q=s.add_parser('atlas'); q.add_argument('output'); q.add_argument('inputs',nargs='+'); q.add_argument('--pad',type=int,default=2)
 raise SystemExit(run(p.parse_args()))
