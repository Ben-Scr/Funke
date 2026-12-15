"""Original procedural audio and HUD artwork for the harbor."""
from io import BytesIO
import wave

import numpy as np
from PIL import Image, ImageDraw

from funke_kit import ASSETS, gid, meta, write_bytes
from paints import tokens


def icon(name, size, draw):
    path = ASSETS/'Textures'/(name+'.png')
    guid = meta(path, gid('hud',name))
    canvas = Image.new('RGBA',tuple(n*4 for n in size))
    draw(ImageDraw.Draw(canvas))
    stream = BytesIO()
    canvas.resize(size,Image.Resampling.LANCZOS).save(stream,'PNG')
    write_bytes(path,stream.getvalue())
    return guid


def bell(d,lit):
    c = tokens['gold'] if lit else tokens['text']
    d.ellipse((164,20,236,96),outline=c,width=24)
    d.ellipse((164,290,236,364),fill=c)
    points = [(40,300),(66,257),(80,215),(87,147),(96,115),(111,92),(137,70),(171,56),(200,54)]
    points += [(400-x,y) for x,y in reversed(points[:-1])]
    if lit:
        d.polygon(points,fill=c)
        d.line([(120,156),(130,123),(150,102),(169,94)],fill='#FFECAF',width=15)
    d.line(points+[points[0]],fill=c,width=23,joint='curve')


def textures():
    return {
        'empty':icon('Pending',(100,100),lambda d:bell(d,False)),
        'full':icon('Rung',(100,100),lambda d:bell(d,True)),
        'panel':icon('Pill',(200,100),lambda d:d.rounded_rectangle((1,1,798,398),195,fill='white')),
        'dust':icon('Puff',(48,48),lambda d:d.ellipse((2,2,190,190),fill='white')),
        'star':icon('Spark',(48,48),lambda d:d.polygon([(96,0),(117,70),(191,96),(117,117),
                        (96,191),(74,117),(0,96),(74,70)],fill='white'))
    }


def audio(name, seconds, synth):
    rate=32000
    t=np.arange(int(seconds*rate))/rate
    samples=synth(t)*np.minimum(1,t*280)*np.minimum(1,(seconds-t)*20)
    output=BytesIO()
    with wave.open(output,'wb') as wav:
        wav.setparams((1,2,rate,len(t),'NONE','NONE'))
        wav.writeframes((samples*22500/np.max(np.abs(samples))).astype('<i2').tobytes())
    path=ASSETS/'Audio'/(name+'.wav')
    guid=meta(path,gid('audio',name))
    write_bytes(path,output.getvalue())
    return guid


def chime(t,f):
    return sum(np.sin(2*np.pi*t*f*ratio)*gain*np.exp(-decay*t)
               for ratio,gain,decay in [(1,1,2.4),(2.01,.35,4),(2.71,.23,5),(4.15,.22,10),(5.4,.15,18)])


def sounds():
    notes = {'Dock':523.25,'Bend':659.25,'Landing':784}
    clips = {name:audio(name,1.8,lambda t:chime(t,f)) for name,f in notes.items()}
    clips['Finish']=audio('Finish',2.5,lambda t:sum(chime(t,f) for f in notes.values()))
    clips['Hop']=audio('Hop',.2,lambda t:np.sin(2*np.pi*t*(210+820*t))*np.exp(-15*t))
    clips['Splash']=audio('Splash',.65,lambda t:np.convolve(np.random.default_rng(16).normal(size=len(t)),
                       np.ones(8),'same')*np.exp(-7*t))
    return clips
