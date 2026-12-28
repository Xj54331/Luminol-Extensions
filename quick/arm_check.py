from pathlib import Path
import struct,zlib,subprocess
from unicorn import *
from unicorn.arm_const import *
import numpy as np
d=Path(__file__).resolve().parent
for mod in ['lquick']:
    base=0x100000
    elf=d/'build'/f'plg_{mod}.elf'
    sym={a[2]:base+int(a[0],16) for row in subprocess.check_output(['arm-none-eabi-nm',elf]).decode().splitlines() if len(a:=row.split())==3}
    u=Uc(UC_ARCH_ARM,UC_MODE_THUMB)
    u.reg_write(UC_ARM_REG_C1_C0_2,0xf00000)
    u.reg_write(UC_ARM_REG_FPEXC,0x40000000)
    u.mem_map(base,0x60000)
    u.mem_map(0xb300000,0x100000)
    def rd(p):return int.from_bytes(u.mem_read(p,4),'little')
    def wr(p,v):u.mem_write(p,v.to_bytes(4,'little'))
    data=(d/'mods'/f'{mod}.s5p').read_bytes()
    magic,abi,entry,n,bss,count,crc,_=struct.unpack_from('<8I',data)
    assert magic==0x33503553 and abi==3 and len(data)==32+n+4*count and zlib.crc32(data[32:])==crc
    u.mem_write(base,data[32:32+n])
    for off, in struct.iter_unpack('<I',data[32+n:]):
        assert off<n
        wr(base+off,base+rd(base+off))
    ctx=base+0x8000;api=base+0x9000;end=base+0x5f000
    tables={}
    for i,k in enumerate([b'SYS3',b'SCH3',b'HEP3',b'FS3 ',b'KV3 ',b'UI3 ',b'KEY3',b'PHO3']):
        p=base+0xa000+i*256;tables[int.from_bytes(k,'little')]=p
        wr(p,2);wr(p+4,256)
        for j in range(8,256,4):wr(p+j,api+5)
    wr(ctx+16,api+1);wr(tables[0x33535953]+24,api+9)
    wr(tables[0x20334955]+44,api+13)
    items=[]
    def service(u,pc,size,user):
        if pc==api:v=tables[u.reg_read(UC_ARM_REG_R0)]
        elif pc==api+8:v=9000
        elif pc==api+12:items.append(u.reg_read(UC_ARM_REG_R1));v=1
        else:v=0
        u.reg_write(UC_ARM_REG_R0,v)
        u.reg_write(UC_ARM_REG_PC,u.reg_read(UC_ARM_REG_LR))
    u.hook_add(UC_HOOK_CODE,service,begin=api,end=api+14)
    def run(fn,a=0,b=0):
        u.reg_write(UC_ARM_REG_SP,end-4096);u.reg_write(UC_ARM_REG_LR,end|1)
        u.reg_write(UC_ARM_REG_R0,a);u.reg_write(UC_ARM_REG_R1,b)
        u.emu_start(fn|1,end,timeout=30000000)
        assert u.reg_read(UC_ARM_REG_PC)==end and u.reg_read(UC_ARM_REG_SP)==end-4096
        return u.reg_read(UC_ARM_REG_R0)
    desc=run(base+entry);assert rd(desc)==0x33443553
    assert run(rd(desc+16),ctx)!=0
    wr(ctx,3);assert run(rd(desc+16),ctx)==0
    assert len(items)==9
    print("PASS ABI, relocation, 9 settings")
    wr(tables[0x3359454b]+32,api+9)
    wr(tables[0x20334955]+16,api+13)
    ev=base+0x12000
    def key(k,id=0,flags=1):
        wr(ev,id);wr(ev+4,k);wr(ev+8,flags)
        return run(sym['key'],0,ev)
    def val(name):return rd(sym[name])
    def show():
        assert key(18,10,8)==2 and val('opened')
    assert key(18,10)==0 and key(30,18)==0 and key(15,16)==0
    show()
    assert key(29,11)==2 and val('opened')
    for w,h in [(720,480),(480,320),(960,640)]:
        items.clear();u.reg_write(UC_ARM_REG_R2,h);run(sym['draw'],0,w)
        assert len(items)==8,len(items)
    assert key(3)==2 and val('cursor')==1
    assert key(5)==2 and val('cursor')==5
    assert key(17)==2 and val('cursor')==0
    assert key(16)==2 and val('cursor')==5
    assert key(19,2)==0 and not val('opened')
    for k in [20,21,22,8,30]:
        show();assert key(k)==0 and not val('opened')
    show();assert key(15)==2 and not val('opened')
    show();run(sym['tick'],0,24001);assert not val('opened')
    u.mem_write(0xb3939d8,b'\1');assert key(29,11)==0
    u.mem_write(0xb3939d8,b'\0')
    show();assert key(7)==2 and val('extra');assert key(15)==2 and not val('extra')
    assert key(15)==2 and not val('opened')
    wr(sym['cursor'],4)
    for i in [1,2,3,4,0]:
        show();assert key(7)==2 and val('frame')==i and not val('opened')
    run(sym['set'],sym['slots']+16,99)
    assert rd(sym['slots']+16)==5
    run(sym['set'],sym['slots']+16,4)
    bridge=base+0xf000
    tables[0x3342514c]=bridge;wr(bridge+4,api+17)
    edits=[]
    def rows(u,pc,size,user):
        edits.append([u.reg_read(UC_ARM_REG_R0+i) for i in range(3)])
        buf=u.reg_read(UC_ARM_REG_R3)
        for i in range(6):
            wr(buf+148*i+132,i+1)
            wr(buf+148*i+136,1 if edits[-1][2]==1 else 0)
            wr(buf+148*i+144,10)
        u.reg_write(UC_ARM_REG_R0,6)
        u.reg_write(UC_ARM_REG_PC,u.reg_read(UC_ARM_REG_LR))
    u.hook_add(UC_HOOK_CODE,rows,begin=api+16,end=api+18)
    show();assert key(7)==2;run(sym['launch'])
    assert val('opened') and val('page')==5
    assert key(12)==2 and val('side')
    assert key(5)==2 and val('row')==6 and key(5)==2 and val('row')==5
    assert key(7)==2 and val('editing')
    assert key(4)==2;run(sym['launch']);assert edits[-1]==[0x45414c54,6,1]
    items.clear();u.reg_write(UC_ARM_REG_R2,480);run(sym['draw'],0,720)
    assert len(items)==2
    assert key(15)==2;run(sym['launch']);assert edits[-1][2]==2 and not val('editing')
    assert key(7)==2 and key(4)==2;run(sym['launch']);assert key(7)==2 and not val('editing')
    items.clear();u.reg_write(UC_ARM_REG_R2,480);run(sym['draw'],0,720)
    assert len(items)==10
    assert key(15)==2 and val('opened') and not val('page')
    assert key(19)==0 and not val('opened')
    print("PASS floating page, DISP switch, scroll, value change, back, shutter")
    tables[0x3342514c]=0
    show();assert key(7)==2 and val('busy')==5
    run(sym['launch']);assert not val('busy')
    for v,k,id in [(1,25,20),(2,15,16)]:
        run(sym['set'],sym['trigger'],v)
        assert key(k,id)==2 and val('opened')
        assert key(18,10)==2 and not val('opened')
    run(sym['set'],sym['trigger'],3)
    assert key(29,11)==0 and key(15,16)==0
    print("PASS physical key simulation, 3 HUD sizes, wrap, exit, recording, timeout, markers, remap, missing core")
