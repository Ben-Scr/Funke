"""Audit native pixel assets or known integer-enlarged sources; never infer a grid."""
import argparse,json
from pathlib import Path
import numpy as np
from PIL import Image

def audit(image,w,h,scale=1,palette=None):
    a=np.array(image.convert('RGBA')); a[a[:,:,3]==0]=0
    if a.shape[:2]!=(h*scale,w*scale):
        raise ValueError(f'Expected {w*scale}x{h*scale}, got {image.size}')
    cells=a.reshape(h,scale,w,scale,4).transpose(0,2,1,3,4).reshape(h,w,scale*scale,4)
    out=np.zeros((h,w,4),dtype=np.uint8); disagreement=0
    for y in range(h):
        for x in range(w):
            colors,counts=np.unique(cells[y,x],axis=0,return_counts=True)
            i=counts.argmax();out[y,x]=colors[i];disagreement+=scale*scale-int(counts[i])
    colors=np.unique(out.reshape(-1,4),axis=0)
    allowed=None if palette is None else {tuple(c) for c in palette}
    invalid=[] if allowed is None else [c.tolist() for c in colors if c[3] and tuple(c) not in allowed]
    return out,dict(width=w,height=h,source_scale=scale,cell_disagreement=disagreement/(w*h*scale*scale),partial_alpha_pixels=int(((out[:,:,3]>0)&(out[:,:,3]<255)).sum()),palette_checked=allowed is not None,invalid_colors=invalid,unique_colors=len(colors))

def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('image');p.add_argument('--width',type=int,required=True);p.add_argument('--height',type=int,required=True);p.add_argument('--scale',type=int,default=1);p.add_argument('--palette',help='JSON array of allowed RGBA colors');p.add_argument('--output',help='Optional reconstructed candidate PNG');p.add_argument('--max-disagreement',type=float,default=0);p.add_argument('--allow-partial-alpha',action='store_true');a=p.parse_args()
    if min(a.width,a.height,a.scale)<1 or not 0<=a.max_disagreement<=1:p.error('Invalid dimensions, scale or threshold')
    try: out,r=audit(Image.open(a.image),a.width,a.height,a.scale,json.loads(Path(a.palette).read_text()) if a.palette else None)
    except ValueError as e:p.error(str(e))
    r['pass']=r['cell_disagreement']<=a.max_disagreement and not r['invalid_colors'] and (a.allow_partial_alpha or not r['partial_alpha_pixels'])
    if a.output:
        if Path(a.output).resolve()==Path(a.image).resolve():p.error('Do not overwrite raw source')
        Image.fromarray(out).save(a.output)
    print(json.dumps(r,indent=2));return 0 if r['pass'] else 1
if __name__=='__main__':raise SystemExit(main())
