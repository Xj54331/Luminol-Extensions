"""Run the relocated ARM plugin in Unicorn with synthetic CDU planes. No camera I/O."""
import struct, zlib
from pathlib import Path
from elftools.elf.elffile import ELFFile
import numpy as np
from unicorn import Uc, UC_ARCH_ARM, UC_MODE_THUMB
from unicorn.arm_const import (
    UC_ARM_REG_LR, UC_ARM_REG_SP, UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_PC,
    UC_ARM_REG_C1_C0_2, UC_ARM_REG_FPEXC,
)

base = 0x100000
u = Uc(UC_ARCH_ARM, UC_MODE_THUMB)
u.reg_write(UC_ARM_REG_C1_C0_2, u.reg_read(UC_ARM_REG_C1_C0_2) | (0xf << 20))
u.reg_write(UC_ARM_REG_FPEXC, 0x40000000)
u.mem_map(base, 0x20000)
u.mem_map(0x08aa0000, 0x10000)
u.mem_write(0x08aa047a, struct.pack('<HBB', 2000, 1, 1))

u.mem_map(0x08b18000,4096)
def pose(p):
    z,x,y=[(1024,0,0),(0,-1024,0),(0,1024,0),(-1024,0,0),(0,0,0)][p]
    u.mem_write(0x08b18d94,struct.pack('<hhh',z,x,y))
pose(0)
custom = '#define HAS_MARK 1' in Path('build/watermark.h').read_text()
data = Path('out/mods/lumifrm.s5p').read_bytes()
magic, abi, entry, n, bss, count, crc, _ = struct.unpack_from('<8I', data)
assert magic == 0x33503553 and abi == 3 and zlib.crc32(data[32:]) == crc
code = bytearray(data[32:32 + n])
for off, in struct.iter_unpack('<I', data[32 + n:]):
    struct.pack_into('<I', code, off, base + struct.unpack_from('<I', code, off)[0])
u.mem_write(base, bytes(code))

with open('build/plg_lumifrm.elf', 'rb') as f:
    syms = {s.name: base + s['st_value'] for s in ELFFile(f).get_section_by_name('.symtab').iter_symbols()}

def call(addr, a=0, b=0):
    for r, v in [(UC_ARM_REG_SP, base + 0x1e000), (UC_ARM_REG_LR, base + 0x1f801),
                 (UC_ARM_REG_R0, a), (UC_ARM_REG_R1, b)]:
        u.reg_write(r, v)
    u.emu_start(addr | 1, base + 0x1f800, timeout=120000000)
    assert u.reg_read(UC_ARM_REG_PC) == base + 0x1f800
    return u.reg_read(UC_ARM_REG_R0)

assert call(base + entry) == syms['desc']

Y, C, P = 0x10000000, 0x12000000, base + 0x10000
S = 6016
size = S * 4000
for addr in (Y, C):
    u.mem_map(addr, (size + 4095) & ~4095)
    u.mem_write(addr, b'\x5d' * size)

def run(mode, action, nv, skip=False):
    call(syms['set'], syms['style'], mode)
    p = bytearray(368)
    struct.pack_into('<11I', p, 0, Y, C, 0, 0, 6000, 4000, 4000, 4000, S, S, S)
    p[46] = nv
    p[47] = p[48] = int(action == 3)
    p[53] = action
    u.mem_write(P, bytes(p))
    call(syms['process'], 0, P)
    exp = bytes(2) if skip else bytes([1, 1 if 5 <= mode <= 7 else 0])
    assert u.mem_read(P + 344, 2) == exp

if not custom:
    run(7, 2, 1, True)
    assert int.from_bytes(u.mem_read(syms['style'],4),'little')==7
run(0, 2, 1, True)
run(1, 3, 1, True)
for addr in (Y, C):
    assert u.mem_read(addr, size) == b'\x5d' * size

for name in ['model', 'date_enabled']:
    call(syms['set'], syms[name], 1)

def axis(a, dim):
    n_out = a.shape[dim] * 9 // 10
    x = np.arange(n_out) * 10
    lo = x // 9
    shape = [1] * 3
    shape[dim] = n_out
    w = (x % 9 + 1).astype(np.int16).reshape(shape)
    return ((10 - w) * a.take(lo, axis=dim) + w * a.take(lo + 1, axis=dim) + 5) // 10

src = np.random.default_rng(90).integers(0, 256, (4000, S), dtype=np.uint8)

# 1) All 4 framed modes: centered TOP=200, FOOT=3800
framed_cases = [
    (1, 1, 4, 255),
    (2, 0, 2, 0),
    (3, 1, 2, 255),
    (4, 0, 4, 10),
    (8, 1, 2, 238), (9, 0, 4, 34),
]
for mode, nv, action, bg_y in framed_cases:
    for addr in (Y, C):
        u.mem_write(addr, src.tobytes())
    run(mode, action, nv)
    for addr in (Y, C):
        step = 2 if addr == C and not nv else 1
        lanes = 2 if addr == C else 1
        a = np.frombuffer(u.mem_read(addr, size), dtype='uint8').reshape(4000, S)
        assert np.array_equal(a[:, 6000:], src[:, 6000:])
        h = 4000 // step
        assert np.array_equal(a[h:], src[h:])
        a = a[:h, :6000]
        bg = 0 if addr == C else bg_y
        assert (a[:198 // step] == bg).all()
        assert (a[:, :298] == bg).all() and (a[:, 5702:] == bg).all()
        orig = src[:h, :6000].view('int8' if addr == C else 'uint8').astype(np.int16).reshape(h, -1, lanes)
        ref = axis(axis(orig, 0), 1).reshape(3600 // step, 5400).astype(np.uint8)
        assert np.array_equal(a[200 // step:3800 // step, 300:5700], ref)
        if addr == C and mode in (1, 2, 3, 8, 9):
            assert (a[3800 // step:] == 0).all()
        elif addr == C and mode == 4:
            cb, cr = struct.unpack('bb', bytes(a[3900 // step, 300:302]))
            assert cb == -30 and cr == 90
    print('ARM FRAMED PASS', mode, nv, action, flush=True)

# 2) In-image lossless modes: 5=Centered custom Signature, 6=Film Date, 7=Pure White custom
for mode, nv, action in [(5, 1, 2), (6, 0, 4)] + ([(7, 1, 2)] if custom else []):
    for addr in (Y, C):
        u.mem_write(addr, src.tobytes())
    run(mode, action, nv)
    ay = np.frombuffer(u.mem_read(Y, size), dtype='uint8').reshape(4000, S)
    ac = np.frombuffer(u.mem_read(C, size), dtype='uint8').reshape(4000, S)
    assert np.array_equal(ay[:, 6000:], src[:, 6000:])
    assert np.array_equal(ac[:, 6000:], src[:, 6000:])
    assert np.array_equal(ay[:3600, :6000], src[:3600, :6000])
    assert np.array_equal(ac[:1800, :6000], src[:1800, :6000])
    assert not np.array_equal(ay[3660:3970, :6000], src[3660:3970, :6000])
    if mode in (5, 7):
        assert np.array_equal(ac, src)
    else:
        assert not np.array_equal(ac[1870:1930, 4800:5850], src[1870:1930, 4800:5850])
    print('ARM IN-IMAGE PASS', mode, nv, action, flush=True)
