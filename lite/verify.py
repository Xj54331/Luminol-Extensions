"""Run the delivered S5P3 directly against a local MC801 2.90 03_program.bin.
No SDK writes, no card access. All firmware changes are in Unicorn RAM only."""
from pathlib import Path
from struct import pack,unpack,unpack_from,pack_into
from zlib import crc32
from hashlib import sha256
import argparse
from unicorn import Uc,UC_ARCH_ARM,UC_MODE_THUMB,UC_HOOK_CODE
from unicorn.arm_const import (UC_ARM_REG_SP,UC_ARM_REG_LR,UC_ARM_REG_PC,UC_ARM_REG_R0,
    UC_ARM_REG_R1,UC_ARM_REG_R2,UC_ARM_REG_R3,UC_ARM_REG_C1_C0_2,UC_ARM_REG_FPEXC)

BASE=0x06280000
LOAD=0x07210000
PROF,RC12=0x065af25c,0x065a6742
SLOT=0x07201d80
FMT,QID,PAL,RAW,REC=0x08cc4b76,0x08cc5538,0x08cc59ec,0x08cc59e6,0x0b3939d8
CTX,STUB,STOP=0x20000000,0x20001000,0x20008000
def require(ok, message):
    if not ok: raise AssertionError(message)
def u32(val): return pack('<I',val)

class Device:
    def __init__(self,program,plugin,fail=0):
        self.u=u=Uc(UC_ARCH_ARM,UC_MODE_THUMB)
        self.read=u.mem_read
        self.write=u.mem_write
        for addr,size in [(BASE,0x1800000),(0x08000000,0x1000000),(0xb390000,0x10000),(CTX,0x40000)]:
            u.mem_map(addr,size)
        self.write(BASE,program)
        u.reg_write(UC_ARM_REG_C1_C0_2,0xf00000)
        u.reg_write(UC_ARM_REG_FPEXC,0x40000000)
        mg,abi,entry,sz,bss,n,crc,flags=unpack_from('<8I',plugin)
        require((mg,abi,flags)==(0x33503553,3,0) and crc32(plugin[32:])==crc,'bad S5P3 header/CRC')
        require(sz+32+4*n==len(plugin) and sz+bss<0x50000,'payload size')
        self.payload=bytearray(plugin[32:32+sz])+bytearray(bss)
        rels=unpack_from(f'<{n}I',plugin,32+sz)
        require(len(set(rels))==n and all(r%4==0 and r+4<=sz for r in rels),'relocs')
        for r in rels: pack_into('<I',self.payload,r,LOAD+unpack_from('<I',self.payload,r)[0])
        self.entry=LOAD+entry
        self.write(CTX,pack('<7I',3,0,0,CTX+0x100,STUB+1,0,0))
        self.write(CTX+0x100,b'v_patch.s5p\0')
        self.write(STUB,b'\x70\x47'*64)
        self.hooks={};self.items={};self.clean=[];self.fail=fail
        self.services={0x33535953:CTX+0x200,0x334b4f48:CTX+0x400,0x20334955:CTX+0x600}
        for k,a in self.services.items():
            table=[1,92]+[STUB+3]*21
            if k==0x334b4f48: table[2]=table[3]=STUB+5
            if k==0x20334955: table[11]=STUB+7
            if k==0x33535953: table[2]=STUB+9
            self.write(a,pack('<23I',*table))
        u.hook_add(UC_HOOK_CODE,self.mock,begin=STUB,end=STUB+16)
    def mock(self,u,addr,size,ctx):
        a,b,c,d=[u.reg_read(reg) for reg in (UC_ARM_REG_R0,UC_ARM_REG_R1,UC_ARM_REG_R2,UC_ARM_REG_R3)]
        result=0
        if addr==STUB: result=self.services.get(a,0)
        if addr==STUB+4:
            if a==self.fail: result=0xffffffff
            else:
                self.hooks[a]=b
                self.write(c,u32(len(self.hooks)))
                self.write(d,u32(a|1)) # call actual unmodified factory selector in emulator
        if addr==STUB+6:
            key=unpack('<H',self.read(b+4,2))[0]
            self.items[key]=b
        if addr==STUB+8: self.clean.append((a,b))
        u.reg_write(UC_ARM_REG_R0,result)
    def word(self,addr): return unpack('<I',self.read(addr,4))[0]
    def call(self,addr,a=0,b=0,c=0):
        u=self.u
        for reg,value in [(UC_ARM_REG_R0,a),(UC_ARM_REG_R1,b),(UC_ARM_REG_R2,c),
            (UC_ARM_REG_SP,CTX+0x3f000),(UC_ARM_REG_LR,STOP+1)]:
            u.reg_write(reg,value)
        try: u.emu_start(addr|1,STOP,count=1_000_000)
        except Exception as ex: raise RuntimeError(f'PC={u.reg_read(UC_ARM_REG_PC):#x}, call={addr:#x}') from ex
        require(u.reg_read(UC_ARM_REG_PC)==STOP,'instruction budget')
        return u.reg_read(UC_ARM_REG_R0)
    def boot(self):
        self.hooks.clear();self.items.clear()
        self.write(LOAD,bytes(self.payload))
        desc=self.call(self.entry)
        require(self.word(desc)==0x33443553 and self.word(desc+4)==3,'entry')
        self.deinit=self.word(desc+24)
        require(self.call(self.word(desc+16),CTX)==0,'registration')
        self.call(self.word(desc+20),CTX)
        require(set(self.items)==set(range(1,13)),'existing menu entries plus 11,12')
        require(not self.read(self.items[11]+7,1)[0]&1,'no automatic Lite restore')
        require(self.get()==0,'default OFF')
    def set(self,val,item=11):
        spec=self.items[item]
        self.call(self.word(spec+48),self.word(spec+40),val)
    def get(self):
        spec=self.items[11]
        return self.call(self.word(spec+44),self.word(spec+40))
    def status(self):
        spec=self.items[12];a=CTX+0x3000
        self.call(self.word(spec+56),0,a,80)
        return bytes(self.read(a,80)).split(b'\0')[0].decode()
    def mode(self,i):
        self.write(FMT,b'\x05');self.write(PAL,bytes([i==1]))
        self.write(QID,pack('<H',0xfb+i))
        require(self.call(0x066b492a)==0xfb+i,'factory MP4 QID getter')
    def select(self,m,stock=False):
        return tuple(self.call(f if stock else self.hooks[f],m) for f in [PROF,RC12])

def verify(program,plugin):
    def fresh(**kw): return Device(program,plugin,**kw)
    d=fresh();d.boot()
    require(len(d.hooks)==6 and PROF in d.hooks and RC12 in d.hooks and 0x065a3d40 not in d.hooks,'six hooks only')
    require(d.status()=='vp.lite.off','status off')
    print('PASS boot, menu, session default, six existing hooks, no additional AVC hook')
    left=d.read(SLOT-64,64);right=d.read(SLOT+576,64)
    for i in range(3):
        d.mode(i);m=0x1009+i
        stock=d.select(m,True)
        require(d.select(m)==stock,'disabled passthrough')
        p,r=stock
        orig=d.read(p,116)+d.read(r,12)
        d.set(1)
        require(d.get()==1 and d.status()=='vp.lite.armed',f'arm {m:x} {d.status()}')
        require(d.call(d.hooks[RC12],m)==SLOT+i*192+128,'rc12 called first')
        require(d.status()=='vp.lite.one','status one')
        alt=d.select(m)
        require(alt==(SLOT+i*192,SLOT+i*192+128) and d.status()=='vp.lite.both','matched pair')
        expected=list(unpack('<32I',orig))
        for j in [6,7,18,29,30]: expected[j]=expected[j]*50//72
        result=list(unpack('<32I',d.read(alt[0],116)+d.read(alt[1],12)))
        require(result==expected and result[6]==50_000_000 and result[18]==41_666_666,'rate windows')
        require(d.read(p,116)+d.read(r,12)==orig,'originals untouched')
        require((alt[0],192) in d.clean,'cache clean')
        d.write(REC,b'\1')
        d.set(0);d.set(0,item=1)
        require(d.get()==1 and d.select(m)==alt,'record lock')
        d.write(REC,b'\0')
        for addr,data in [(FMT,b'\x06'),(FMT,b'\0'),(QID,b'\xf9\0'),(PAL,bytes([i!=1])),(RAW,b'\x01')]:
            prev=d.read(addr,len(data));d.write(addr,data)
            require(d.select(m)==stock and d.status()=='vp.lite.bypass','format/frequency/quality guard')
            d.write(addr,bytes(prev))
        d.write(QID,pack('<H',0x80fb+i))
        require(d.select(m)==alt,'quality high-bit variant')
        for bad in (0x1006,0x100c,0x1052,0x1054,0x1055,0x1056,0x1057,0x1058,0x1059,0x31,0x2000,0x1009+(i+1)%3):
            require(d.select(bad)==d.select(bad,True),f'non-target {bad:#x}')
        d.set(0)
        require(d.get()==0 and d.select(m)==stock,'revert')
        d.mode(i)
        for n in range(12):
            d.set(1)
            first=PROF if n%2==0 else RC12
            second=RC12 if n%2==0 else PROF
            idx=n%2
            require(d.call(d.hooks[first],m)==alt[idx] and d.status()=='vp.lite.one','first callback')
            require(d.call(d.hooks[first],m)==alt[idx] and d.status()=='vp.lite.one','repeat callback')
            require(d.call(d.hooks[second],m)==alt[1-idx] and d.status()=='vp.lite.both','second callback')
            d.write(FMT,b'\x06')
            require(d.select(m)==stock and d.status()=='vp.lite.bypass','MOV bypass')
            d.write(FMT,b'\x05')
            require(d.select(m)==alt and d.status()=='vp.lite.both','back to MP4')
            d.set(0)
            require(not d.get() and d.select(m)==stock,'consecutive OFF')
            d.write(FMT,b'\x06');d.set(1)
            require(not d.get() and d.select(m)==stock,'cannot arm on MOV')
            d.write(FMT,b'\x05')
        require(d.clean.count((alt[0],192))==1,'no rewriting valid persistent pairs')
        print(f'PASS QID {0xfb+i:02X}, profile {m:#x}, RCP {result[6]}/{result[7]}/{result[18]}, rc12 {result[29]}/{result[30]}, recording lock, bypass, restore')
    print('PASS 36 MP4/MOV round trips and ON/OFF cycles, both callback orders, repeated calls')
    require(d.read(SLOT-64,64)==left and d.read(SLOT+576,64)==right,'persistent bounds')
    d.mode(0);d.set(1);d.set(0,item=1)
    require(d.get()==0 and d.select(0x1009)==d.select(0x1009,True),'master OFF')
    d.set(1);require(d.get()==0,'master guard')
    d.set(1,item=1);d.set(1)
    require(d.get()==1,'master re-enable')
    snapshot=d.read(SLOT,576)
    for reason in (0,1):
        d.call(d.deinit,CTX,reason)
        d.write(LOAD,b'\x00'*len(d.payload))
        require(d.read(SLOT,576)==snapshot,'returned pointers survive unload')
        d.boot();d.mode(0);d.set(1)
        require(d.get()==1 and d.read(SLOT,576)==snapshot,'reuse')
    print('PASS master OFF, persistent bounds, unload/reload and poweroff, immutable pointers')
    d.mode(0);d.set(0)
    p,r=d.select(0x1009,True)
    for a in [p+72,p+24,p+28,p+16,r,r+4,r+8,0x070c5268+20,SLOT+24,SLOT+128]:
        val=d.word(a);d.write(a,u32(val^1));d.set(1)
        require(d.get()==0 and d.select(0x1009)==(p,r),f'bad anchor {a:#x}')
        d.write(a,u32(val));d.set(0)
    for a in [p+24,r+4,SLOT+128]:
        d.set(1);require(d.get()==1,'rearm')
        val=d.word(a);d.write(a,u32(val^1))
        require(d.select(0x1009)==(p,r) and d.get()==0 and d.status()=='vp.lite.invalid','runtime pair guard')
        d.write(a,u32(val));d.set(0)
    d.write(REC,b'\1');d.set(1);require(d.get()==0,'no enabling mid-recording')
    print('PASS 10 preflight faults, 3 live pair faults, rejection during recording')
    for a in (PROF,RC12,0x065a3d40):
        d=fresh();d.write(a,b'\0\0');d.boot();d.mode(0);d.set(1)
        require(not d.hooks and d.get()==0,'conflicting hook')
    d=fresh(fail=RC12);d.boot();d.mode(0);d.set(1)
    require(d.get()==0,'partial registration must not arm')
    d=fresh();d.write(SLOT,b'\0'*576);d.boot();d.mode(1);d.set(1)
    require(d.get()==1,'zero-filled cold state')
    d=fresh();d.write(SLOT+80,u32(1));d.boot();d.mode(0);unknown=d.read(SLOT,192);d.set(1)
    require(not d.get() and d.read(SLOT,192)==unknown,'never overwrite nonblank mixed state')
    print('PASS conflicting selectors, partial hook install, zero/erased/occupied cold RAM')
if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('program',type=Path,help='Path to a locally supplied MC801 v2.90 03_program.bin')
    args=parser.parse_args()
    plugin=(Path(__file__).resolve().parent/'mods/v_patch.s5p').read_bytes()
    print('Plugin SHA-256',sha256(plugin).hexdigest())
    verify(args.program.read_bytes(),plugin)
