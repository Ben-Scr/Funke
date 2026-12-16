"""Basic declared material and texture checks; not a shader or runtime validator."""
import argparse,json
from pathlib import Path
from PIL import Image

def audit(path):
    data=json.loads(path.read_text()); issues=[]
    for m in data['materials']:
        name=m['name']; mode=m.get('alpha_mode'); surface=m.get('surface')
        def flag(msg): issues.append(f'{name}: {msg}')
        if mode not in ('OPAQUE','MASK','BLEND'): flag('invalid alpha_mode')
        if surface not in ('opaque','cutout','blended','transmissive'): flag('invalid surface')
        expected={'opaque':'OPAQUE','cutout':'MASK','blended':'BLEND'}.get(surface)
        if expected and mode!=expected: flag('surface/alpha mode mismatch')
        if mode=='MASK' and not 0<=m.get('alpha_cutoff',-1)<=1: flag('missing or invalid cutoff')
        if surface=='opaque' and m.get('depth_write') is not True: flag('opaque depth write not enabled')
        if mode=='BLEND' and m.get('alpha_encoding') not in ('straight','premultiplied'): flag('missing alpha encoding')
        for t in m.get('textures',[]):
            role=t['role']; expected_space='sRGB' if role in ('base_color','emissive') else 'linear'
            if t.get('color_space')!=expected_space: flag(f'{role}: incorrect declared color space')
            try:
                with Image.open(path.parent/t['path']) as im:
                    im.load()
                    if 'size' in t and list(im.size)!=t['size']: flag(f'{role}: size mismatch')
                    if t.get('requires_alpha') and 'A' not in im.getbands() and 'transparency' not in im.info: flag(f'{role}: missing source alpha')
            except (OSError,ValueError) as e: flag(f'{role}: unreadable texture: {e}')
    return issues
if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__); p.add_argument('manifest',type=Path); a=p.parse_args(); issues=audit(a.manifest); print(json.dumps({'issues':issues,'scope':'manifest and image files only'},indent=2)); raise SystemExit(bool(issues))
