"""Use the saved phase1 DI, pedal return and clock. No hardware I/O."""
from pathlib import Path
import hashlib
import json
import sys

import numpy as np

root = Path(sys.argv[1]).resolve()
old, new, destination = map(Path, sys.argv[2:5])
sys.path.insert(0, str(root/'work/onward-glitch-product/validation'))
from regress import read, run

folder = root/'outputs/Onward-双开64-双声道复核/四起拍原机'
rec = json.loads((folder/'phase1.json').read_text())
settings = json.loads((folder/'测量设置.json').read_text())
cc = {row['cc']:row['value'] for row in settings}
assert cc[102] and cc[103] and cc[25] == 64 and rec['complete']
fs = rec['sample_rate']
dry = read(folder/rec['di'])[:fs*21, 0]
offset = round(rec['first_output_timestamp']['sample_time']-rec['first_input_timestamp']['sample_time'])
pedal = read(folder/rec['audio'])[offset:offset+len(dry), :2]
assert len(pedal) == len(dry) and rec['clipped_samples']==0
lines = (folder/rec['clock']).read_text().splitlines()
unit = float(lines[0].split()[1])
pulses = [(round((int(row.split()[0])-rec['first_output_timestamp']['host_time'])*unit*fs)+fs,248,0)
          for row in lines[1:] if ' 248 ' in row]
dry = np.pad(dry, (fs,0))
pulses = [p for p in pulses if 0<=p[0]<len(dry)]
cfg = json.loads((root/'outputs/Onward-P54-Standalone-0.1.88/baseline-parameters.json').read_text())
cfg.pop('freezeSize')
cfg.update(balance=50, freezeDb=-6, sidechain=0, duck=0)
def play(exe, changes, sample_count=None, events=(), block=512):
    x = dry[:sample_count]
    ev = [p for p in pulses+list(events) if p[0]<len(x)]
    return run(exe,x,cfg|changes,ev,block)
def peak(x):
    return float(np.max(np.abs(x)))
def rms_db(x):
    return (10*np.log10(np.mean(x.astype('d')**2,axis=0)+1e-24)).tolist()

baseline=play(old,{})
candidate=play(new,{})
assert np.array_equal(baseline,candidate)
stats = {}
for name, start, end in [('first chord',4.49,5.16),('second chord',7.70,8.65),('held tail',9.,14.)]:
    s=slice(round(start*fs),round(end*fs))
    stats[name]={'pedal_dbfs':rms_db(pedal[s]),'candidate_dbfs':rms_db(candidate[fs:][s])}

# Use the same real DI and clock for controlled software-only comparisons.
# Concentrate on the second chord and tail; both engines are audible here.
n=fs*13
effect={'sidechain':1,'duckDepth':110,'fadeType':2,'sustain':127,'error':0,'animate':2,'filter':85,'level':-12}
tests={}
for label, change in [('Glitch solo, sidechain on',{'freezeOn':0}),
                      ('Freeze solo, sidechain off',{'glitchOn':0,'sidechain':0}),
                      ('dual, duck only',{'sidechain':0,'duck':1}),
                      ('dual, sidechain depth zero',{'duckDepth':0}),
                      ('dual, ramp with duck',{'rampOctave':1,'rampSpeed':91,'bounce':1,'duck':1,'sidechain':0}),
                      ('dry only',{'wet':0,'kill':0,'duck':1})]:
    params=effect|change
    a,b=play(old,params,n),play(new,params,n)
    tests[label]=peak(a-b)
    assert np.array_equal(a,b),(label,tests[label])

on=play(new,effect,n)
before=play(old,effect,n)
off=play(new,effect|{'sidechain':0},n)
f_on=play(new,effect|{'glitchOn':0},n)
f_off=play(new,effect|{'glitchOn':0,'sidechain':0},n)
residual=peak((on-off)-(f_on-f_off))
assert residual < 2e-6
assert peak(on-before)>1e-5 and peak(on-off)>1e-5 and peak(on)<1
edits=[(6*fs+93,74+256,0),(6*fs+8001,74+256,1),(9*fs+39,72+256,0),
       (9*fs+1493,72+256,1),(10*fs+39,102+256,0),(10*fs+9900,102+256,1)]
toggled=play(new,effect,n,edits)
assert np.array_equal(toggled,play(new,effect,n,edits,127))
destination.write_text(json.dumps(dict(
    rate=fs, seconds=len(dry)/fs-1, padded_seconds=1,
    di=str(folder/rec['di']), di_sha256=hashlib.sha256((folder/rec['di']).read_bytes()).hexdigest(),
    pedal=str(folder/rec['audio']), recorded_cc=cc, clock_origin='logged F8, no absolute song position',
    archive_rms=stats, archive_v38_to_v39_peak=peak(candidate-baseline),
    bit_identical_regressions=tests, isolated_freeze_delta_residual=residual,
    sidechain_on_candidate_minus_v38_dbfs=rms_db(on-before), sidechain_on_minus_off_dbfs=rms_db(on-off),
    sidechain_switches_block_127_vs_512_peak=0, sidechain_run_peak=peak(on)),
    ensure_ascii=False, indent=2)+'\n')
