from pathlib import Path
import json,subprocess,tempfile
import numpy as np
d=Path(__file__).resolve().parents[1]; exe=d/'build/render'
results=[]
for rate in [44100,48000,96000]:
    frames=np.arange(3*rate);active=(frames>=rate//8)&(frames<rate)
    audio=(.08*np.sin(2*np.pi*220*frames/rate)*active).astype('<f4')
    ref=None
    for block in (128,512):
        with tempfile.NamedTemporaryFile(mode='w') as f:
            for t,cc,v in [(.01,78,127),(.2,109,127),(.49,106,127),(1.7,106,0),(2.0,102,0),(2.2,102,127)]:
                print(round(t*rate),256+cc,v,file=f)
            f.flush()
            args=[str(exe),str(rate),str(block),f.name,'glitchOn','0','freezeOn','1','error','0','sustain','127','wet','100','kill','1','level','0','miso','1']
            proc=subprocess.run(args,input=audio.tobytes(),capture_output=True,check=True)
        y=np.frombuffer(proc.stdout,'<f4').reshape(-1,2)
        duration=proc.stderr.decode().strip().splitlines()[-1].split()
        assert np.isfinite(y).all() and np.sqrt(np.mean(y[rate:rate+rate//2]**2))>1e-4
        assert np.abs(y[round(2.22*rate):]).max()==0 # reenable Manual, silence, no capture
        if ref is not None:assert np.array_equal(ref,y)
        ref=y
        results.append(dict(rate=rate,block=block,p99_callback_fraction=float(duration[1]),late_blocks=int(duration[3])))
print(json.dumps(results,indent=2))
