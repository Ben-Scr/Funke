"""Validate UI component files and render stretch-mode nine-slice previews."""
import argparse,json,sys
from pathlib import Path
from PIL import Image
REQUIRED={'slider':{'track','fill','thumb'},'progress':{'track','fill'},'button':{'background'},'checkbox':{'box','check'},'scrollbar':{'track','thumb'}}
def validate(path):
    errors=[]
    for w in json.loads(path.read_text())['widgets']:
        assets=w['assets']; missing=REQUIRED.get(w['type'],set())-assets.keys()
        if missing: errors.append(f"{w['id']}: missing {sorted(missing)}")
        for role,a in assets.items():
            try:
                with Image.open(path.parent/a['file']) as im:
                    if list(im.size)!=a['size']: raise ValueError('size mismatch')
                    if 'A' not in im.getbands(): raise ValueError('missing alpha channel')
                    l,t,r,b=a['slice']; x,y=im.size
                    if min(l,t,r,b)<0 or l+r>=x or t+b>=y: raise ValueError('invalid slice')
            except (OSError,ValueError,KeyError) as e: errors.append(f"{w['id']}/{role}: {e}")
    return errors
def preview(im,size,insets):
    l,t,r,b=insets; w,h=im.size; W,H=size
    if min(insets)<0 or l+r>=min(w,W) or t+b>=min(h,H): raise ValueError('invalid slice or destination too small')
    out=Image.new('RGBA',size); xs=[0,l,w-r,w]; ys=[0,t,h-b,h]; dx=[0,l,W-r,W]; dy=[0,t,H-b,H]
    for j in range(3):
        for i in range(3):
            sw,sh=xs[i+1]-xs[i],ys[j+1]-ys[j]; dw,dh=dx[i+1]-dx[i],dy[j+1]-dy[j]
            if min(sw,sh,dw,dh)>0:
                out.paste(im.crop((xs[i],ys[j],xs[i+1],ys[j+1])).resize((dw,dh),Image.Resampling.NEAREST),(dx[i],dy[j]))
    return out
if __name__=='__main__':
    p=argparse.ArgumentParser(); sub=p.add_subparsers(dest='cmd',required=True)
    v=sub.add_parser('validate'); v.add_argument('manifest',type=Path)
    v=sub.add_parser('preview'); v.add_argument('source'); v.add_argument('output'); v.add_argument('--size',nargs=2,type=int,required=True); v.add_argument('--slice',nargs=4,type=int,required=True)
    a=p.parse_args()
    if a.cmd=='validate':
        errors=validate(a.manifest); print('\n'.join(errors) if errors else 'PASS: structural checks'); sys.exit(bool(errors))
    preview(Image.open(a.source).convert('RGBA'),tuple(a.size),a.slice).save(a.output)
