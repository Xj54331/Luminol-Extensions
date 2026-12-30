"""Build an ARM-only test fixture and exchange synthetic messages with the Python peer.
Run with Python containing pyelftools, capstone, unicorn and cryptography.
"""
import ctypes as ct
import os
from pathlib import Path
import struct
import sys

import build_crypto as bc
from unicorn import Uc, UC_ARCH_ARM, UC_MODE_THUMB
from unicorn.arm_const import (UC_ARM_REG_C1_C0_2, UC_ARM_REG_FPEXC, UC_ARM_REG_SP,
                               UC_ARM_REG_PC, UC_ARM_REG_LR, UC_ARM_REG_R0)
from test_crypto import interop


class Arm:
    base, stack, end = 0x100000, 0x130000, 0x13f000

    def __init__(self, sdk):
        sdk = Path(sdk).resolve()
        sys.path.insert(0, str(sdk / 'tools'))
        os.chdir(sdk)
        import build_devkit as dk
        tmp = bc.ROOT / 'build' / 'crypto'
        tmp.mkdir(exist_ok=True, parents=True)
        exports = 'init fresh pair agree seal unseal sample clear_keys finish'.split()
        blob,bss,self.syms,frame,elf = dk.compile_and_link(
            None, [bc.ROOT / 'test_crypto.c', *bc.sources()], None,
            sdk/'sdk/include/generated/s5_plugin.ld', tmp, 'armsec',
            extra_cflags=['-DLS_ARM_CRYPTO_TEST','-mword-relocations',*bc.flags()],
            extra_ld=['-Wl,--emit-relocs']+['-Wl,-u,'+n for n in exports])
        offsets = dk.extract_plugin_relocs(elf, len(blob), 'armsec')
        assert len(blob)+bss < 65536
        mem = bytearray(blob)
        for off in offsets:
            word, = struct.unpack_from('<I', mem, off)
            struct.pack_into('<I',mem,off,self.base+word)
        self.arm = u = Uc(UC_ARCH_ARM,UC_MODE_THUMB)
        u.reg_write(UC_ARM_REG_C1_C0_2,0xf00000)
        u.reg_write(UC_ARM_REG_FPEXC,0x40000000)
        u.mem_map(self.base, 0x40000)
        u.mem_write(self.base, bytes(mem))
        self.stack_sentinel = bytes([0xa5]) * 16384
        u.mem_write(self.stack-len(self.stack_sentinel),self.stack_sentinel)
        print('PASS ARM gates: payload',len(blob),'bss',bss,'max frame',frame,'relocs',len(offsets))

    def __getattr__(self, name):
        target = self.base+self.syms[name]
        def invoke(*args):
            u = self.arm
            out = []
            u.reg_write(UC_ARM_REG_SP, self.stack)
            u.reg_write(UC_ARM_REG_LR, self.end | 1)
            for i, arg in enumerate(args):
                if isinstance(arg, int):
                    v = arg
                elif arg is None:
                    v = 0
                else:
                    v = self.base + 65536 + i*16384
                    assert len(arg)<16384
                    if isinstance(arg, ct.Array):
                        out.append((v,arg))
                    u.mem_write(v, bytes(arg))
                u.reg_write(UC_ARM_REG_R0+i,v)
            u.emu_start(target | 1,self.end, timeout=10000000, count=50000000)
            assert u.reg_read(UC_ARM_REG_PC)==self.end
            assert u.reg_read(UC_ARM_REG_SP)==self.stack
            for v,arg in out:
                ct.memmove(arg,bytes(u.mem_read(v,len(arg))),len(arg))
            return u.reg_read(UC_ARM_REG_R0)
        return invoke

    def usage(self):
        n=len(self.stack_sentinel)
        captured=self.arm.mem_read(self.stack-n,n)
        return n-next(i for i in range(n) if captured[i]!=self.stack_sentinel[i])


if __name__=='__main__':
    if not __debug__: raise RuntimeError('Enable assertions')
    arm=Arm(sys.argv[1])
    interop(arm)
    print('ARM fixture observed stack watermark in bytes:',arm.usage())
