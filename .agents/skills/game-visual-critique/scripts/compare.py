import argparse,json
from PIL import Image
import numpy as np

def compare(a,b,output,threshold=0):
 a=np.asarray(Image.open(a).convert('RGBA'),dtype=np.int16);b=np.asarray(Image.open(b).convert('RGBA'),dtype=np.int16)
 if a.shape!=b.shape:raise ValueError('image dimensions differ')
 d=np.abs(a-b); changed=np.max(d,axis=2)>threshold
 Image.fromarray((changed*255).astype('uint8')).save(output)
 return {'changed_pixels':int(changed.sum()),'changed_fraction':float(changed.mean()),'mean_absolute_channel_error':float(d.mean())}
if __name__=='__main__':
 p=argparse.ArgumentParser();p.add_argument('baseline');p.add_argument('candidate');p.add_argument('output');p.add_argument('--threshold',type=int,default=0);a=p.parse_args();print(json.dumps(compare(a.baseline,a.candidate,a.output,a.threshold)))
