"""Compare the envelope and right-reset history with the recovered audio MCU code."""
import hashlib
import json
from pathlib import Path
import struct
import subprocess
import sys

import unicorn as uc
from unicorn import arm_const as arm

image = Path(sys.argv[1]).read_bytes()
records = subprocess.check_output([sys.argv[2]])
cpu = uc.Uc(uc.UC_ARCH_ARM, uc.UC_MODE_THUMB)
cpu.ctl_set_cpu_model(arm.UC_CPU_ARM_MAX)
cpu.mem_map(0x08000000, len(image))
cpu.mem_write(0x08000000, image)
cpu.mem_protect(0x08000000, len(image), uc.UC_PROT_EXEC | uc.UC_PROT_READ)
cpu.mem_map(0x24000000, 0x80000)
cpu.mem_map(0x20000000, 0x10000)
cpu.reg_write(arm.UC_ARM_REG_FPEXC, 1 << 30)

def bits(value):
    return struct.unpack('<I', struct.pack('<f', value))[0]

def set_float(reg, value):
    cpu.reg_write(reg, bits(value))

def run(start, end):
    cpu.emu_start(start | 1, end, count=110)
    assert cpu.reg_read(arm.UC_ARM_REG_PC) == end

cpu.mem_write(0x24029ee0, struct.pack('<ff', 1, 1))
cpu.mem_write(0x2402a010, struct.pack('<ff', 1, 1))
cpu.reg_write(arm.UC_ARM_REG_D10, int.from_bytes(image[0x4580:0x4588], 'little'))
set_float(arm.UC_ARM_REG_S16, 1)
worst = [0., 0.]
mismatches = [0, 0]
for n, (left, right, spread, dl, dr, depth, gl, gr) in enumerate(struct.iter_unpack('<8f', records)):
    # Registers entering 0x08004960. The ring advances before the read.
    for r, v in ((arm.UC_ARM_REG_R0, bits(right)), (arm.UC_ARM_REG_R1, (n+1)&511),
                 (arm.UC_ARM_REG_R2, n&511), (arm.UC_ARM_REG_R3, 501 if spread else 1),
                 (arm.UC_ARM_REG_R5, 0x20000000)):
        cpu.reg_write(r, v)
    run(0x08004960, 0x0800499c)
    delayed = cpu.reg_read(arm.UC_ARM_REG_S7) == bits(1)
    floor = .5*(2-depth)*(1-depth)
    cpu.mem_write(0x24029f28, struct.pack('<II', int(dl), int(dr)))
    set_float(arm.UC_ARM_REG_S11, floor)
    set_float(arm.UC_ARM_REG_S9, left)
    run(0x080049b0 if left else 0x08004ed4, 0x08004a94)
    out_l = cpu.reg_read(arm.UC_ARM_REG_S15)
    cpu.reg_write(arm.UC_ARM_REG_S14, int.from_bytes(cpu.mem_read(0x24029ee4, 4), 'little'))
    set_float(arm.UC_ARM_REG_S11, floor)
    set_float(arm.UC_ARM_REG_S10, 1-floor)
    set_float(arm.UC_ARM_REG_S7, float(delayed))
    run(0x08004afa if delayed else 0x08004ea2, 0x08004b34)
    for ear, (actual, expected) in enumerate(((gl, out_l), (gr, cpu.reg_read(arm.UC_ARM_REG_S11)))):
        error = abs(actual - struct.unpack('<f', struct.pack('<I', expected))[0])
        worst[ear] = max(worst[ear], error)
        mismatches[ear] += int(error != 0)
print(json.dumps(dict(frames=n+1, max_abs=worst, mismatching_frames=mismatches,
                      flash_sha256=hashlib.sha256(image).hexdigest()), indent=2))
assert max(worst) <= 1.2e-7
