"""Exercise each real processor input independently using an archived guitar DI."""
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import numpy as np

root=Path(sys.argv[1]).resolve()
sys.path.insert(0,str(root/'work/onward-glitch-product/validation'))
from regress import read
exe=Path(__file__).resolve().parents[1]/'build/render'
di=root/'outputs/Onward-双开64-双声道复核/四起拍原机/phase1-di.wav'
rate=48000
guitar=read(di)[4*rate:10*rate,0].copy()
silence=np.zeros_like(guitar)
left=np.column_stack((guitar,silence));right=left[:,::-1].copy()
dual=np.column_stack((guitar,np.roll(guitar,rate//3)*.74))
config=dict(wet=100,kill=1,level=-6,sustain=127,fadeType=2,error=0,octave=64,texture=64,
            animate=1,filter=64,balance=50,freezeDb=-6,spread=1,manual=0)
def render(signal,opts,block=256):
    with tempfile.NamedTemporaryFile() as schedule:
        args=[str(exe),str(rate),str(block),schedule.name]
        for k,v in (config|opts).items():args.extend((k,str(v)))
        p=subprocess.run(args,input=signal.astype('<f4').tobytes(),capture_output=True,check=True,
                         env=os.environ|{'ONWARD_RENDER_STEREO':'1'})
    y=np.frombuffer(p.stdout,'<f4').reshape(-1,2)
    assert len(y)==len(guitar) and np.isfinite(y).all()
    return y
def peak(x):
    return np.abs(x).max(axis=0)
results={}
for name,switches in [('Glitch',{'glitchOn':1,'freezeOn':0}),
                      ('Freeze',{'glitchOn':0,'freezeOn':1}),
                      ('Both',{'glitchOn':1,'freezeOn':1})]:
    quiet=render(np.zeros_like(left),switches)
    l=render(left,switches);r=render(right,switches)
    both=render(dual,switches)
    mono2=render(right,switches|{'miso':1})
    mono0=render(np.zeros_like(left),switches|{'miso':1})
    lv,rv=peak(l-quiet),peak(r-quiet)
    assert lv[0]>.0001 and rv[1]>.0001,(name,lv,rv)
    assert np.array_equal(mono2,mono0),name
    assert np.array_equal(both,render(dual,switches|{'miso':0},127))
    # Exercise captures with no dry input during this tail.
    stop=np.flatnonzero(abs(guitar)>1e-6)[-1]+1
    assert stop+rate//8<len(guitar)
    tails=peak((r-quiet)[stop:])
    assert tails[1]>.0001,(name,tails)
    miso1=switches|{'miso':1,'misoRight':0}
    miso2=switches|{'miso':1,'misoRight':1}
    reference=render(left,miso1)
    right_mono=render(right,miso2)
    assert np.array_equal(reference,right_mono),(name,'input 2 mirrors input 1',peak(reference-right_mono))
    assert np.array_equal(render(left,miso2),mono0),(name,'unused input isolation')
    independent=dual.copy()
    independent[:,1]=guitar
    independent[:,0]=.6*np.roll(guitar,rate//5)
    assert np.array_equal(render(independent,miso2),right_mono),(name,'input 1 leaks into 2')
    assert np.array_equal(render(independent,miso2,127),right_mono),name
    right_tail=peak((right_mono-mono0)[stop:])
    assert min(right_tail)>1e-5,(name,right_tail)
    # Dynamics and dry signal must also take their source from the selected jack.
    for opts in ({'duck':1,'sidechain':1,'duckDepth':104,'error':55,'errorBlend':64},
                 {'wet':0,'kill':0}):
        a=render(left,miso1|opts);b=render(independent,miso2|opts)
        assert np.array_equal(a,b),(name,opts,peak(a-b))
    results[name]=dict(left_only_wet_peak=lv.tolist(),right_only_wet_peak=rv.tolist(),
                       right_only_after_input_stops=tails.tolist(),miso_input2_equals_silence=True,
                       default_matches_stereo_127_vs_256=True,
                       miso2_after_input_stops=right_tail.tolist(),
                       miso2_matches_miso1_on_opposite_jack=True,
                       miso2_rejects_competing_input1=True,miso2_dry_and_dynamics_match=True)
print(json.dumps({'di_sha256':hashlib.sha256(di.read_bytes()).hexdigest(),'rate':rate,'wet':100,'kill_dry':True,
                  'engines':results},indent=2))
