"""Reproduce the Glitch idle floor with the saved performance settings, then isolate the signal change."""
from pathlib import Path
import hashlib
import json
import subprocess
import sys
import tempfile

import numpy as np

lab = Path(__file__).resolve().parents[2]
root = lab.parents[1]
sys.path.insert(0, str(root / 'work/onward-glitch-product/validation'))
from regress import read

rate = 48000
block = 512
old = root / 'work/onward46/standalone/build/render'
new = lab / 'standalone/build/render'
# Snapshot of the panel restored at launch, with the stored balance converted to its physical value.
params = json.loads(Path(__file__).with_name('noise_floor_settings.json').read_text())
# The selected mono source is input 2. Put the test signal on that physical input only.
def render(exe, signal, settings, schedule, fs=rate, bs=block):
    import os
    with tempfile.NamedTemporaryFile('w') as events:
        for t, cc, value in schedule:
            print(round(t*fs), 256+cc, value, file=events)
        events.flush()
        args = [str(exe), str(fs), str(bs), events.name]
        for k, v in settings.items():
            args.extend([k, str(v)])
        stereo = np.column_stack((np.zeros_like(signal), signal)).astype('<f4')
        r = subprocess.run(args, input=stereo.tobytes(), capture_output=True,
                           env=os.environ | {'ONWARD_RENDER_STEREO':'1'}, check=True)
    y = np.frombuffer(r.stdout, dtype='<f4').reshape(-1,2)
    assert len(y) == len(signal) and np.isfinite(y).all()
    return y

def db(x):
    rms = np.sqrt(np.mean(np.asarray(x,dtype=float)**2))
    return round(20*np.log10(rms),2) if rms else None

def line_frequencies(x):
    a = np.abs(np.fft.rfft(x[:rate]*np.hanning(rate)))
    peaks = [i for i in range(1,len(a)-1) if a[i]>a[i-1] and a[i]>a[i+1]]
    return sorted(peaks, key=lambda k:-a[k])[:8]

zeros = np.zeros(6*rate,dtype='<f4')
gate = [(1,103,127),(4,103,0)]
start_off = params | {'glitchOn': 0}
previous = render(old,zeros,start_off,gate)
assert db(previous[:rate]) is None and db(previous[2*rate:3*rate]) is not None
old_stats = {'bypassed_rms_dbfs':db(previous[:rate]),'engaged_rms_dbfs':db(previous[2*rate:3*rate]),
             'strongest_lines_hz':line_frequencies(previous[2*rate:3*rate,1]),
             'last_second_rms_dbfs':db(previous[5*rate:]), 'saved_parameters':params}
print(json.dumps({k:v for k,v in old_stats.items() if k!='saved_parameters'}),flush=True)
if '--before' in sys.argv:
    sys.exit(0)
report = {'before':old_stats, 'input_mode':'MISO 2, left input zero', 'silence':{}, 'DI':{}}
for fs,bs in [(44100,128),(48000,512),(96000,256)]:
    probe = render(new,np.zeros(6*fs,dtype='<f4'),start_off,gate,fs,bs)
    peak = float(np.abs(probe).max())
    report['silence'][f'{fs} Hz block {bs}'] = {'peak':peak,'switch_on_s':1,'switch_off_s':4}
    assert peak == 0, (fs,peak)

di_path = root / 'outputs/Onward-双开64-双声道复核/四起拍原机/phase1-di.wav'
di = read(di_path)[rate*3:rate*11,0]
report['DI_sha256'] = hashlib.sha256(di_path.read_bytes()).hexdigest()
for name, patch in [('saved_dual',{}),('Glitch_only',{'freezeOn':0}),
                    ('Freeze_only',{'glitchOn':0}),('dry_bypass',{'glitchOn':0,'freezeOn':0}),
                    ('ERROR_and_BLEND_zero',{'error':0,'errorBlend':0,'freezeOn':0}),
                    ('Glitch_above_threshold',{'freezeOn':0}),('light_DI',{'freezeOn':0,'threshold':-60}),
                    ('held_tail',{'freezeOn':0,'sustain':127,'error':0})]:
    settings = params | patch
    signal = di*.35 if name=='light_DI' else di
    if name in ('Glitch_above_threshold','held_tail'):
        signal = di*5
    if name == 'held_tail':
        signal[3*rate:] = 0
    a = render(old,signal,settings,[]).astype(float)
    b = render(new,signal,settings,[]).astype(float)
    f = render(old,np.zeros_like(signal),settings,[]).astype(float)
    residual = (a-b)-f
    peak = float(np.abs(residual).max())
    report['DI'][name] = {'max_change':float(np.abs(a-b).max()), 'max_after_subtracting_old_floor':peak,
                          'residual_rms_dbfs':db(residual),'new_peak':float(np.abs(b).max())}
    assert peak < 2e-6, (name,report['DI'][name])
    if name in ('Freeze_only','dry_bypass'):
        assert np.array_equal(a,b), name
    if name == 'held_tail':
        report['DI'][name]['tail_rms_dbfs'] = db(b[4*rate:5*rate])
        assert np.abs(b[4*rate:5*rate]).max()>1e-4,report['DI'][name]
    if name in ('Glitch_above_threshold','light_DI'):
        assert np.abs(b).max()>1e-4,(name,report['DI'][name])
(lab/'audio.json').write_text(json.dumps(report,indent=2)+'\n')
print(json.dumps(report['DI']),flush=True)
