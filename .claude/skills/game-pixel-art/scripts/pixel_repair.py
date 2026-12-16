"""Integer-grid search, coverage-aware reconstruction and topology diagnostics."""
import argparse, json
from collections import deque
from pathlib import Path
import numpy as np
from PIL import Image


def rgba(im):
    a=np.array(im.convert('RGBA')); a[a[:,:,3]==0]=0; return a


def detect(a,w,h,scales=None,max_offset=64):
    H,W=a.shape[:2]; maximum=min(W//w,H//h)
    if maximum<1: raise ValueError('Source smaller than target')
    scales=list(scales or range(max(1,maximum-2),maximum+1)); candidates=[]
    # Interior adjacent-pixel changes should be rare; boundary changes provide evidence.
    dx=np.any(a[:,1:]!=a[:,:-1],axis=2).astype(np.int32)
    dy=np.any(a[1:]!=a[:-1],axis=2).astype(np.int32)
    for s in scales:
        if s<1 or w*s>W or h*s>H: continue
        for y in range(min(H-h*s,max_offset)+1):
            for x in range(min(W-w*s,max_offset)+1):
                vx=dx[y:y+h*s,x:x+w*s-1].sum(axis=0); vy=dy[y:y+h*s-1,x:x+w*s].sum(axis=1)
                total=int(vx.sum()+vy.sum()); boundary=int(vx[s-1::s].sum()+vy[s-1::s].sum()) if s>1 else total
                outside=int(np.count_nonzero(a[:,:,3]))-int(np.count_nonzero(a[y:y+h*s,x:x+w*s,3]))
                # Penalize clipped content and tiny grids; score is heuristic, not confidence probability.
                score=(boundary/total if total else 0)-outside/max(1,np.count_nonzero(a[:,:,3]))-0.02*(maximum-s)
                candidates.append(dict(scale=s,x=x,y=y,score=float(score),edge_changes=total,excluded_opaque=outside))
    if not candidates: raise ValueError('No candidate grid')
    candidates.sort(key=lambda c:c['score'],reverse=True)
    return dict(best=candidates[0],alternatives=candidates[1:5],ambiguous=(not candidates[0]['edge_changes'] or candidates[0]['scale']==1 or (len(candidates)>1 and candidates[0]['score']-candidates[1]['score']<0.02)),search_max_offset=max_offset)


def reconstruct(a,w,h,s,x=0,y=0,coverage=.5):
    if min(w,h,s)<1 or min(x,y)<0 or not 0<coverage<=1: raise ValueError('Invalid grid or coverage')
    crop=a[y:y+h*s,x:x+w*s];
    if crop.shape[:2]!=(h*s,w*s): raise ValueError('Crop outside source')
    out=np.zeros((h,w,4),np.uint8); uncertain=[]; disagreement=0
    for j in range(h):
        for i in range(w):
            cell=crop[j*s:(j+1)*s,i*s:(i+1)*s].reshape(-1,4); visible=cell[cell[:,3]>0]; fraction=len(visible)/len(cell)
            if 0<fraction<1: uncertain.append(dict(x=i,y=j,coverage=fraction,retained=fraction>=coverage))
            if fraction>=coverage:
                colors,counts=np.unique(visible,axis=0,return_counts=True); out[j,i]=colors[counts.argmax()]
                if (counts==counts.max()).sum()>1: uncertain.append(dict(x=i,y=j,color_tie=True))
            disagreement+=int(np.any(cell!=out[j,i],axis=1).sum())
    return out,dict(disagreement=disagreement/(w*h*s*s),review_cells=uncertain)


def components(mask):
    h,w=mask.shape; seen=np.zeros_like(mask,bool); groups=[]
    for y,x in zip(*np.where(mask)):
        if seen[y,x]: continue
        q=deque([(int(x),int(y))]); seen[y,x]=True; pts=[]
        while q:
            i,j=q.popleft(); pts.append([i,j])
            for u,v in ((i-1,j),(i+1,j),(i,j-1),(i,j+1)):
                if 0<=u<w and 0<=v<h and mask[v,u] and not seen[v,u]: seen[v,u]=True;q.append((u,v))
        groups.append(pts)
    return groups


def topology(a,reference=None):
    opaque=a[:,:,3]>0; h,w=opaque.shape
    holes=[g for g in components(~opaque) if not any(x in (0,w-1) or y in (0,h-1) for x,y in g)]
    solid=sorted(components(opaque),key=len,reverse=True); gaps=[]
    for y,x in zip(*np.where(~opaque)):
        if (0<x<w-1 and opaque[y,x-1] and opaque[y,x+1]) or (0<y<h-1 and opaque[y-1,x] and opaque[y+1,x]): gaps.append([int(x),int(y)])
    r=dict(holes=holes,opaque_components=solid,possible_outline_gaps=gaps,transparent_pixels=int((~opaque).sum()),partial_alpha_pixels=int(((a[:,:,3]>0)&(a[:,:,3]<255)).sum()))
    if reference is not None:
        if reference.shape!=a.shape: raise ValueError('Reference dimensions differ')
        ref=reference[:,:,3]>0
        r['missing_reference_pixels']=[[int(x),int(y)] for y,x in zip(*np.where(ref&~opaque))];r['extra_reference_pixels']=[[int(x),int(y)] for y,x in zip(*np.where(~ref&opaque))]
    return r


def main():
    p=argparse.ArgumentParser(description=__doc__); sub=p.add_subparsers(dest='cmd',required=True)
    for name in ('detect','reconstruct','audit','patch'):
        q=sub.add_parser(name);q.add_argument('image')
        if name in ('detect','reconstruct'):
            q.add_argument('--width',type=int,required=True);q.add_argument('--height',type=int,required=True)
        if name=='detect': q.add_argument('--max-offset',type=int,default=64);q.add_argument('--scales',type=int,nargs='+')
        if name=='reconstruct':
            q.add_argument('--scale',type=int,required=True);q.add_argument('--x',type=int,default=0);q.add_argument('--y',type=int,default=0);q.add_argument('--coverage',type=float,default=.5);q.add_argument('--output',required=True)
        if name=='audit': q.add_argument('--reference');q.add_argument('--opaque',action='store_true')
        if name=='patch': q.add_argument('--edits',required=True);q.add_argument('--output',required=True)
    v=p.parse_args();a=rgba(Image.open(v.image));r={};out=None
    if v.cmd=='detect':
        if min(v.width,v.height)<1 or v.max_offset<0:p.error('Invalid search bounds')
        r=detect(a,v.width,v.height,v.scales,v.max_offset)
    elif v.cmd=='reconstruct': out,r=reconstruct(a,v.width,v.height,v.scale,v.x,v.y,v.coverage)
    elif v.cmd=='audit':
        r=topology(a,rgba(Image.open(v.reference)) if v.reference else None);r['opaque_policy_pass']=not(v.opaque and (r['transparent_pixels'] or r['partial_alpha_pixels']))
    else:
        out=a.copy();edits=json.loads(Path(v.edits).read_text());h,w=a.shape[:2]
        for e in edits:
            x,y,c=e['x'],e['y'],e['rgba'];
            if not (0<=x<w and 0<=y<h and len(c)==4 and all(isinstance(z,int) and 0<=z<=255 for z in c) and e.get('reason')):p.error('Invalid edit or missing reason')
            out[y,x]=c if c[3] else [0,0,0,0]
        r={'edits':len(edits),'topology':topology(out)}
    if out is not None:
        if Path(v.output).resolve()==Path(v.image).resolve():p.error('Never overwrite source')
        Image.fromarray(out).save(v.output)
    print(json.dumps(r,indent=2));return 1 if r.get('opaque_policy_pass') is False else 0
if __name__=='__main__':raise SystemExit(main())
