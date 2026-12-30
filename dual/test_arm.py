"""Unicorn exercises the release binary with generated 17/33 S5L fixtures.
Compiles only a small offsetof probe to discover the selected SDK's service layout."""
from pathlib import Path
import os, struct, subprocess, sys, zlib
from elftools.elf.elffile import ELFFile
import numpy as np
from unicorn import Uc, UC_ARCH_ARM, UC_MODE_THUMB, UC_HOOK_CODE
from unicorn.arm_const import (UC_ARM_REG_C1_C0_2, UC_ARM_REG_FPEXC,
    UC_ARM_REG_R0, UC_ARM_REG_LR, UC_ARM_REG_SP, UC_ARM_REG_PC)
sdk=Path(sys.argv[1]).resolve()
if not __debug__:
    raise SystemExit('Run without -O')
os.chdir(Path(sys.argv[2]).resolve())
services='heap_alloc heap_free file_read_all photo_set_active photo_notify_cfg_changed kv_get_str kv_set_str dcache_clean file_open file_read file_seek file_write file_close'.split()
probe='#include <stddef.h>\n#include "s5_plugin_abi.h"\nconst unsigned off[]={sizeof(S5CoreApi),'+','.join(
    'offsetof(S5CoreApi,'+n+')' for n in services)+'};\n'
subprocess.run(['arm-none-eabi-gcc','-mcpu=cortex-a7','-mfpu=neon-vfpv4','-mfloat-abi=softfp','-mthumb','-ffreestanding','-I',str(sdk/'sdk/include'),'-I',str(sdk/'sdk/include/generated'),'-x','c','-c','-','-o','build/probe.o'],input=probe.encode(),check=True)
with open('build/probe.o','rb') as f:
    sec=ELFFile(f).get_section_by_name('.rodata')
    size,*offsets=struct.unpack('<'+'I'*(len(services)+1),sec.data())
B=0x100000
sym={row[2]:B+int(row[0],16) for line in subprocess.check_output(['arm-none-eabi-nm','build/plg_lut17.elf']).decode().splitlines() if len(row:=line.split())==3}
u=Uc(UC_ARCH_ARM,UC_MODE_THUMB)
u.reg_write(UC_ARM_REG_C1_C0_2,0xf00000)
u.reg_write(UC_ARM_REG_FPEXC,0x40000000)
u.mem_map(B,0x600000);u.mem_map(0x08a00000,0x300000)
u.mem_map(0x0b300000,0x100000)
def read(addr,n=4):return int.from_bytes(u.mem_read(addr,n),'little')
def write(addr,v,n=4):u.mem_write(addr,int(v%(1<<(8*n))).to_bytes(n,'little'))
def get(k,n=4):return read(sym[k],n)
def put(k,v,n=4):write(sym[k],v,n)
def string(addr):return bytes(u.mem_read(addr,80)).split(b'\0')[0].decode()
plugin=Path('mods/lut17.s5p').read_bytes()
magic,abi,entry,n,bss,count,crc,flags=struct.unpack_from('<8I',plugin)
assert magic==0x33503553 and abi==3 and not flags and entry<n and entry&1 and n+bss<0x30000
assert len(plugin)==32+n+count*4 and zlib.crc32(plugin[32:])==crc
u.mem_write(B,plugin[32:32+n])
for off, in struct.iter_unpack('<I',plugin[32+n:]):
    assert off+4<=n and off%4==0
    write(B+off,B+read(B+off))
api=B+0x30000;stub=api+0x1000;catalog=stub+0x1000;end=B+0x60000;heap=B+0x80000
files={};reads=[];allocs={};events=[];kv={};oom=False
fds={};writes=[]
write(api,3);write(api+4,size)
write(sym['s_lv']+4,sym['s_beef_act']);write(sym['s_lv']+8,sym['s_beef_act']);write(0x08a9d480,0x12345678);put('s_api',api);put('s_catalog',catalog);put('s_photo_h',1);put('s_kv',1)
for i,off in enumerate(offsets):write(api+off,stub+i*4+1)
def service(cpu,pc,length,opaque):
    global heap
    a,b,c,d=[cpu.reg_read(UC_ARM_REG_R0+i) for i in range(4)]
    name=services[(pc-stub)//4];rv=0
    if name=='heap_alloc':
        assert b==64
        if not oom:
            rv=heap;allocs[rv]=a;heap+=(a+63)&~63
            assert heap<B+0x600000
    elif name=='heap_free':
        assert a in allocs
        del allocs[a]
    elif name=='file_read_all':
        path=string(a);reads.append(path);raw=files.get(path)
        if raw is None:rv=-1
        else:u.mem_write(b,raw[:c]);write(d,min(c,len(raw)))
    elif name=='file_open':
        path=string(a)
        if b&1:
            assert '\\CACHE\\' in path
            files[path]=b'';writes.append(path)
        else:reads.append(path)
        if path not in files:rv=-1
        else:
            fd=max(fds,default=0)+1;fds[fd]=[path,0];write(c,fd)
    elif name=='file_read':
        path,start=fds[a];part=files[path][start:start+c]
        if part:u.mem_write(b,part)
        rv=len(part);fds[a][1]+=rv
    elif name=='file_write':
        path,start=fds[a];assert path in writes
        files[path]+=bytes(u.mem_read(b,c));fds[a][1]+=c
    elif name=='file_seek':
        path,start=fds[a];fds[a][1]=[0,start,len(files[path])][c]+(b if b<2**31 else b-2**32)
    elif name=='file_close':del fds[a]
    elif name=='photo_set_active':assert a==1;events.append(b)
    elif name=='kv_set_str':kv[string(b)]=string(c)
    elif name=='kv_get_str':
        value=kv.get(string(b))
        if value is None:rv=-1
        else:
            val=value.encode()+b'\0';assert len(val)<=d;u.mem_write(c,val)
    elif name=='dcache_clean':assert a==sym['s_beef_act'] and b==2944
    cpu.reg_write(UC_ARM_REG_R0,rv&0xffffffff)
    cpu.reg_write(UC_ARM_REG_PC,cpu.reg_read(UC_ARM_REG_LR))
u.hook_add(UC_HOOK_CODE,service,begin=stub,end=stub+len(services)*4)
def run(k,a=0,b=0):
    start=sym[k] if isinstance(k,str) else k
    u.reg_write(UC_ARM_REG_SP,end-0x400);u.reg_write(UC_ARM_REG_LR,end|1)
    u.reg_write(UC_ARM_REG_R0,a);u.reg_write(UC_ARM_REG_R0+1,b)
    try:u.emu_start(start|1,end,timeout=15000000)
    except Exception:
        print('ERROR',k,hex(u.reg_read(UC_ARM_REG_PC)-B));raise
    assert u.reg_read(UC_ARM_REG_SP)==end-0x400 and u.reg_read(UC_ARM_REG_PC)==end,k
    return u.reg_read(UC_ARM_REG_R0)
assert run(B+entry)==sym['g_lut17_desc']
def identity(grid):
    return np.minimum(np.indices((grid,grid,grid),dtype=np.int32).reshape(3,-1)[::-1].T*(256//(grid-1)),255)
def blend(raw,pct):
    g=33 if len(raw)==33**3 else 17
    a=(pct*256+50)//100
    return (raw*a+identity(g)*(256-a)+128)//256
def sample(raw,x):
    g=33 if len(raw)==33**3 else 17
    step=256//(g-1);strides=np.array([1,g,g*g])
    index=(x//step)@strides
    weights=(x%step)+(x>=256-step//2)
    order=np.argsort(-weights,axis=1)
    p,q,r=np.take_along_axis(weights,order,axis=1).T[:,:,None]
    m=strides[order[:,0]];k=strides[order[:,2]]
    return (raw[index]*(step-p)+raw[index+m]*(p-q)+raw[index+strides.sum()-k]*(q-r)+raw[index+strides.sum()]*r+step//2)//step
def fixture(index,g,seed):
    a,b,c=identity(g).T
    out=np.stack([(a*(90+seed)+20*b+seed*c)//128,(b*5+c+seed*6)//7,(c*3+a+seed*18)//5],axis=1).clip(0,255)
    name=f'T{index}.S5L'
    body=bytes(2944)+np.column_stack((out,np.zeros(len(out)))).astype('uint8').tobytes()
    header=struct.pack('<4sIII24s24s',b'S5L1',1,4 if g==33 else 2,zlib.crc32(body),name.encode(),bytes(24))
    files['A:\\LUT\\'+name]=header+body
    u.mem_write(catalog+(index-1)*92,struct.pack('<64s4B24s',name.encode(),0,g,0,0,name.encode()))
    return out
a=fixture(1,33,2);b=fixture(2,33,9);c=fixture(3,17,20);d=fixture(4,17,16);fixture(5,33,4)
bad='A:\\LUT\\T5.S5L'
files[bad]=files[bad][:-1]+b'\x55'
put('s_catalog_cnt',5);put('s_mode',0)
def mode(layer,num):run('set_mode',sym['s_mode'+layer],num)
def strength(layer,p):run('set_strength',sym['s_strength'+layer],p)
def toggle(k,on):run('dual_toggle',sym['s_'+k],on)
def result():
    g=get('s_lut_grid',1)
    assert g in (17,33) and get('s_lut_ready',1) and get('s_beef_ready',1) and events[-1]==1
    return np.frombuffer(u.mem_read(get('s_lut_buf')+3008,g**3*4),np.uint8).reshape(-1,4)[:,:3].astype(np.int32)
def expected(first,last):
    g=33 if max(len(first),len(last))==33**3 else 17
    out=sample(last,first if len(first)==g**3 else sample(first,identity(g)))
    return out
def check(target):
    np.testing.assert_array_equal(result(),target)
    # Independently reconstruct the 9^3, 6-bit live-view fallback from YCbCr.
    r,g,b=identity(9).T
    y=(77*r+150*g+29*b+128)>>8
    cb=((-43*r-85*g+128*b+128)>>8)+128
    cr=((128*r-107*g-21*b+128)>>8)+128
    y,cb,cr=sample(target,np.stack([y,cb,cr],axis=1).clip(0,255)).T
    cb-=128;cr-=128
    rgb=np.stack([y+((359*cr+128)>>8),y-((88*cb+183*cr+128)>>8),y+((454*cb+128)>>8)],axis=1)
    r,g,b=(rgb.clip(0,255).T*63+127)//255
    order=np.frombuffer(u.mem_read(sym['BEEF9_SLOT_OFF'],729*2),'<u2')
    assert len(set(order))==729
    words=np.frombuffer(u.mem_read(sym['s_beef_act'],2944),'<u4')
    assert words[0]==0x1beef
    np.testing.assert_array_equal(words[1+order],r|(b<<6)|(g<<12))
def frame(target):
    """Small uncached NV16 slice through the actual photo callback and NEON path."""
    pp=B+0x42000;y=pp+0x2000;uv=y+0x1000;w=128;h=4
    p=bytearray(384)
    struct.pack_into('<11I12B9I',p,0,y,uv,y,uv,w,h,h,h,w,w,w,
        0,65,1,0,0,1,0,0,0,2,0,1,y,uv,h,w,w,1,0,0,1)
    u.mem_write(pp,bytes(p));u.mem_write(y,b'\x60'*(w*h));u.mem_write(uv,bytes(w*h))
    put('s_smp_en',0);put('s_dither',0)
    run('lut17_on_photo_pass',0,pp)
    assert read(pp+344,1)==1 and get('s_last_skip')==0
    color=sample(target,np.array([[96,128,128]]))[0]
    assert bytes(u.mem_read(y,w*h))==bytes([color[0]])*(w*h)
    assert bytes(u.mem_read(uv,w*h))==bytes([color[1]^128,color[2]^128])*(w*h//2)
mode('',1);check(a);strength('',75);check(blend(a,75))
mode('_b',2);strength('_b',50)
ab=expected(blend(a,75),blend(b,50));check(ab)
assert len(reads)==2 and kv=={'active_lut':'A:T1.S5L','active_b':'A:T2.S5L'}
toggle('reverse',1);check(expected(blend(b,50),blend(a,75)))
toggle('skip_a',1);check(blend(b,50))
toggle('skip_b',1);assert not get('s_lut_ready',1) and events[-1]==0
toggle('skip_a',0);check(blend(a,75));toggle('skip_b',0);toggle('reverse',0);check(ab)
strength('',0);check(blend(b,50));strength('',75);check(ab)
mode('',0);check(blend(b,50))
assert get('s_live_b',1)==1 and string(sym['s_active_title'])=='T2.S5L' and get('s_live_pct')==50
frame(blend(b,50));mode('',1);frame(ab)
print('PASS ARM: A explicitly off, B status, B-only and dual NEON NV16 image slices')
assert len(reads)==2
print('PASS ARM: single, dual, 9^3 preview all 729 nodes, A/B order, bypass, 0%, no SD reread')
mode('',3);check(expected(blend(c,75),blend(b,50)));mode('',1);check(ab)
assert len(reads)==3
mode('',3);mode('_b',4);check(expected(blend(c,75),blend(d,50)))
toggle('reverse',1);check(expected(blend(d,50),blend(c,75)))
toggle('reverse',0)
mode('_b',3);check(expected(blend(c,75),blend(c,50)))
assert len(reads)==4
print('PASS ARM: 17/33, 17/17, repeated source, previous selection cache')
old=result().copy();saved=kv.copy()
mode('_b',5);check(old);assert kv==saved and get('s_mode_b')==3
put('s_mode',0);put('s_mode_b',0);run('lut17_restore_active_lut_kv')
assert get('s_mode')==get('s_mode_b')==3
put('s_picker_open',1,1)
assert run('lut17_hud_on_key',0,15)==1 and get('s_pick_b',1)==1
assert run('lut17_hud_on_key',0,15)==1 and get('s_pick_b',1)==0
run('set_enabled',0,0);assert not allocs and events[-1]==0
oom=True;run('set_enabled',0,1);assert get('s_sd_err',1)==4 and not get('s_lut_ready',1)
oom=False;run('apply_current_mode');check(old)
print('PASS ARM: CRC rollback, path KV restore, Q key, release, heap failure and recovery')
put('s_config_ready',1,1)
put('s_picker_open',1,1)
# Simulate temporarily suppressed AVIO to inspect slot ownership without any firmware call.
write(0x08aa45b5,1,1)
run('set_lv_sync',0,1);assert read(0x08a9d480)==sym['s_beef_act']
write(0x0b397588,4,1);run('lut17_timer_cb',0,10)
assert not get('s_picker_open',1) and not run('lut17_is_live_shooting') and read(0x08a9d480)==0x12345678
write(0x0b397588,0,1);run('lut17_timer_cb',0,60)
assert run('lut17_is_live_shooting') and read(0x08a9d480)==sym['s_beef_act']
oldkv=kv.copy()
run('on_rescan_luts')
assert not get('s_catalog_cnt') and not get('s_lut_ready',1) and events[-1]==0 and kv==oldkv
manifest='A:\\LUT\\S5L.TXT'
files[manifest]=b'T1.S5L\nT2.S5L\n'
run('on_rescan_luts')
assert not get('s_lut_ready',1) and get('s_missing',1)==3
files[manifest]=b'T1.S5L\nT2.S5L\nT3.S5L\nT4.S5L\n'
run('on_rescan_luts');check(old)
assert not get('s_missing',1) and kv==oldkv
print('PASS ARM: photo/movie mode guard, empty card, missing source, refresh recovery')
mode('_b',0);mode('',0);strength('',100);strength('_b',100)
for i,(suffix,unit,fmt) in enumerate([('CUB','1.0',2),('VLT','4095',1)],start=3):
    name='INPUT.'+suffix
    u.mem_write(catalog+(i-1)*92,struct.pack('<64s4B24s',name.encode(),0,17,fmt,0,name.encode()))
    fixtures='LUT_3D_SIZE 2\n'+''.join(' '.join(unit if v&(1<<bit) else '0' for bit in [0,1,2])+'\n' for v in range(8))
    files['A:\\LUT\\'+name]=fixtures.encode()
mode('',3);x=result().copy()
assert get('s_mode')==3 and get('s_last_rebaked',1)
mode('_b',4)
assert get('s_mode_b')==4 and len(writes)==2 and not fds
both=result().copy()
np.testing.assert_array_equal(both,expected(x,x))
run('set_enabled',0,0);run('set_enabled',0,1)
assert not get('s_last_rebaked',1) and len(writes)==2 and not fds
np.testing.assert_array_equal(result(),both)
print('PASS ARM: synthetic CUB and VLT, stream parse, cache write and reuse in simulated filesystem')
snap=u.context_save()
mem=bytes(u.mem_read(B,0x600000))
prior=allocs.copy();allocs[catalog]=256*92
run('lut17_deinit_v3',0,0)
assert not allocs and get('s_unloading') and not get('s_reconfig_active') and read(0x08a9d480)==0x12345678
print('PASS ARM: normal unload with heap release')
u.context_restore(snap);u.mem_write(B,mem);allocs=prior;write(0x08a9d480,sym['s_beef_act'])
before=(len(allocs),len(reads),len(events))
run('lut17_deinit_v3',0,1)
assert before==(len(allocs),len(reads),len(events)) and not get('s_lut_ready',1)
assert get('s_unloading') and not get('s_reconfig_active') and read(0x08a9d480)==0x12345678
print('PASS ARM: fast power-off, no SD/heap operations')
