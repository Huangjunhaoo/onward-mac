"""Exercise each sample lock through the production MIDI/audio path with two pitches."""
from pathlib import Path
import json
import sys
import numpy as np

root=Path(sys.argv[1]).resolve()
sys.path.insert(0,str(root/'work/onward-glitch-product/validation'))
from regress import run
binary=Path(__file__).resolve().parents[1]/'build/render'
rate=48000
signal=np.zeros(8*rate,dtype=np.float32)
def pluck(start,hz):
    t=np.arange(int(.55*rate))/rate
    w=np.minimum(1,t/.005)*np.exp(-6*t)*np.minimum(1,(len(t)/rate-t)/.01)
    signal[round(start*rate):round(start*rate)+len(t)]=(.42*w*np.sin(2*np.pi*hz*t)).astype('f4')
pluck(.10,196)
for start in (1.6,2.8,4.0,5.3,6.5):
    pluck(start,523.25)
common=dict(wet=100,kill=1,glitchOn=1,freezeOn=1,timeNote=4,tempo=1,bpm=120,
            miso=1,error=0,octave=64,texture=64,animate=1,filter=64,spread=0,
            sustain=32,fadeType=2,duck=0,sidechain=0,shapeRouting=1)
def events(c,release=False):
    e=[(round(.78*rate),256+c,127)]
    if release:e.append((round(4.9*rate),256+c,0))
    return e
def analyse(audio,start,end):
    x=audio[int(start*rate):int(end*rate),0].astype(float)
    spectrum=np.abs(np.fft.rfft(x*np.hanning(len(x))))
    freq=np.fft.rfftfreq(len(x),1/rate)
    def band(hz):return float(np.linalg.norm(spectrum[np.abs(freq-hz)<30]))
    return dict(rms=float(np.sqrt(np.mean(x*x))),old=band(196),new=band(523.25))
results={}
for name,cc,other,bal in [('Glitch',105,106,0),('Freeze',106,105,100)]:
    opts=common|{'balance':bal}
    base=run(binary,signal,opts,[])
    held=run(binary,signal,opts,events(cc))
    both=run(binary,signal,opts,events(cc)+events(other))
    other_held=run(binary,signal,opts,events(other))
    released=run(binary,signal,opts,events(cc,True))
    a=analyse(held,4,4.85);b=analyse(base,4,4.85);r=analyse(released,6.5,7.4)
    results[name]=dict(held=a,automatic=b,released=r,
                       other_hold_difference=float(np.max(np.abs(other_held-base))),
                       both_vs_own_hold_difference=float(np.max(np.abs(both-held))))
print(json.dumps(results,indent=2),flush=True)
for name,result in results.items():
    a,b,r=(result[k] for k in ('held','automatic','released'))
    assert a['rms']>1e-4 and a['old']>3*a['new'],(name,'old pitch survives short sustain',a)
    for item in (b,r):
        assert item['rms']>1e-4 and item['new']>3*item['old'],(name,'new pitch follows picking',item)
    for k in ('other_hold_difference','both_vs_own_hold_difference'):
        assert result[k]<1e-6,(name,k,result[k])
