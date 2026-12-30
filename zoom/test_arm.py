"""Run the compiled, relocated S5P3 with ARM Unicorn. No camera or SD access.
Argument: the build output directory. All firmware calls/services are simulated.
"""
from pathlib import Path
from struct import unpack_from, pack, iter_unpack
import hashlib, sys, zlib
from elftools.elf.elffile import ELFFile
from unicorn import Uc, UC_ARCH_ARM, UC_MODE_THUMB, UC_HOOK_CODE
from unicorn.arm_const import *
if not __debug__:
    raise SystemExit("Run without -O")
root=Path(sys.argv[1]).resolve()
# (address, 2x instruction halfwords, original BL target, 0 for function prologues).
sites=[
    (0x65c14b8,0xf007,0xfc7c,0x65c8db4),(0x653d744,0xf08b,0xfb36,0x65c8db4),
    (0x6530488,0xf098,0xfc94,0x65c8db4),(0x6525b0a,0xf0a3,0xf953,0x65c8db4),
    (0x67425a6,0xf7ff,0xfe84,0x67422b2),(0x6743044,0xf7ff,0xf935,0x67422b2),
    (0x7804cb6,0xf7ff,0xfd9a,0x78047ee),(0x7804ce4,0xf7ff,0xfc7d,0x78045e2),
    (0x653d6e0,0xb570,0x460d,0),(0x65c8db4,0xb570,0x4604,0),(0x67422b2,0xe92d,0x41fc,0),
    (0x7804c96,0xe92d,0x43f8,0),(0x78047ee,0xb570,0x4616,0),(0x78045e2,0xe92d,0x47f0,0)]
pb=0x07707000
for a,x,y,dest in sites:
    if dest:
        s=x>>10&1
        i1=1^(y>>13&1)^s
        i2=1^(y>>11&1)^s
        offset=(i1<<23)|(i2<<22)|((x&1023)<<12)|((y&2047)<<1)
        assert a+4+offset-(s<<24)==dest, hex(a)
print('PASS synthetic instruction pairs, 8 original BL destinations')
base=0x07140000
ctx=base+0x9000
api=base+0x10000
stop=base+0x20000
sp=stop-0x100
arg=0x0a005000
ev=arg+0x200
lens=0x090c5d30
obj=0x08e21ed8
electronic,kind,connected,special=0x08aa9558,0x08e21d20,0x08e21c60,0x08aaa614
movie,video,qid,mov,raw=0x0b3939d8,0x0b397588,0x08cc2038,0x08cc5534,0x08cc59e6
b=(root/'mods/hzoom.s5p').read_bytes()
magic,abi,entry,n,bss,k,crc,flags=unpack_from('<8I',b)
assert magic==0x33503553 and abi==3 and (entry&1) and entry<n and flags==0
assert zlib.crc32(b[32:])==crc and len(b)==32+n+4*k
with (root/'build/plg_hzoom.elf').open('rb') as f:
    elf=ELFFile(f)
    sym={s.name:base+s['st_value'] for s in elf.get_section_by_name('.symtab').iter_symbols() if s.name}
    for name in ('.text','.rodata','.data'):
        sec=elf.get_section_by_name(name)
        if sec:
            off=sec['sh_addr']
            assert sec.data()==b[32+off:32+off+len(sec.data())]
u=Uc(UC_ARCH_ARM,UC_MODE_THUMB)
u.reg_write(UC_ARM_REG_C1_C0_2,0xf00000)
u.reg_write(UC_ARM_REG_FPEXC,0x40000000)
def get(a,size=4): return int.from_bytes(u.mem_read(a,size),'little')
def put(a,v,size=4): u.mem_write(a,int(v).to_bytes(size,'little'))
def state(name,size=4): return get(sym['s_'+name],size)
u.mem_map(base,0x30000)
for page in sorted({x & ~0xfff for x in [pb,lens,lens+0xa82,obj,movie,video,qid,mov,raw,arg,0x08a9d564,electronic,special]+[r[0] for r in sites]}):
    u.mem_map(page,4096)
u.mem_write(base,b[32:32+n])
for off, in iter_unpack('<I',b[32+n:]):
    assert off%4==0 and off+4<=n
    put(base+off,get(base+off)+base)
for a,x,y,_ in sites: u.mem_write(a,pack('<HH',x,y))
put(pb,0x44414f4c)
put(qid,0xa3,2)
def call(fn,*args):
    if isinstance(fn,str): fn=sym[fn]
    u.reg_write(UC_ARM_REG_SP,sp)
    u.reg_write(UC_ARM_REG_LR,stop|1)
    for i,v in enumerate(args):
        if i<4: u.reg_write(UC_ARM_REG_R0+i,v)
        else: put(sp+(i-4)*4,v)
    u.emu_start(fn|1,stop,count=40000)
    assert u.reg_read(UC_ARM_REG_PC)==stop and u.reg_read(UC_ARM_REG_SP)==sp
    return u.reg_read(UC_ARM_REG_R0)
tables={}
names={}
for i,sv in enumerate(('SYS3','SCH3','HOK3','UI3 ','KEY3')):
    t=base+0xa000+i*0x200
    tables[int.from_bytes(sv.encode(),'little')]=t
    put(t,2)
    put(t+4,256)
    for j in range(8,256,4):
        addr=api+0x200+i*0x200+j
        put(t+j,addr+1)
        names[addr]=(sv,j)
put(ctx+16,api|1)
now=1000
active={}
keys={}
items={}
bound=conflict=opened=fail=0
yields=[]
jpeg=[]
exif=[]
key_enabled={}
text=[]
live=True
stock=1024
def service(emu,pc,size,user):
    global bound,timer
    a,c,d,e=[u.reg_read(UC_ARM_REG_R0+i) for i in range(4)]
    out=0
    if pc==api:
        out=tables[a]
    elif pc==api+4: out=stock
    elif pc==api+8: jpeg.append((a,c,d,e,get(u.reg_read(UC_ARM_REG_SP))))
    elif pc==api+12: pass
    elif pc==api+16: exif.append(get(c,2))
    else:
        s,j=names[pc]
        if s=='SYS3':
            if j==24: out=now
            if j==20: yields.append(a)
        if s=='UI3 ':
            if j==44: items[get(c+4,2)]=get(c+7,1)
            if j==80: out=opened
            if j==108: out=a
            if j==16:
                buf=get(u.reg_read(UC_ARM_REG_SP))
                text.append(bytes(u.mem_read(buf,64)).split(b'\0')[0].decode('utf8'))
        if s=='SCH3' and j==8: timer=c
        if s=='HOK3' and j==8:
            idx=next(i for i,t in enumerate(sites) if t[0]==a)
            if fail==idx+1: out=0xfffffffA
            else:
                assert idx not in active
                active[idx]=c
                put(d,idx+1)
                put(e,api+1+(4 if idx<4 else 8 if idx<6 else 12 if idx==6 else 16))
        if s=='HOK3' and j==16: del active[a-1]
        if s=='KEY3':
            if j==8:
                assert get(a+8)==1
                keys[get(a+4)]=get(a+36)
                out=len(keys)
            if j==16: key_enabled[a]=c
            if j==32: out=int(live)
            if j==36:
                assert get(a+20)==1 and get(a+12)==0
                keys['toggle']=get(a+36)
                out=7
            if j==44: bound=c
            if j==48: put(c+8,bound);put(c+6,conflict,1)
    u.reg_write(UC_ARM_REG_R0,out)
    u.reg_write(UC_ARM_REG_PC,u.reg_read(UC_ARM_REG_LR))
u.hook_add(UC_HOOK_CODE,service,begin=api,end=api+0x1000)
def setval(name,v): return call('hz_set_'+name,0,v)
def key(k,sc=1,flags=1):
    u.mem_write(ev,pack('<IIII',bound if k=='toggle' else k,0,flags,sc))
    return call(keys[k],0,ev)
def lens_at(x,lo=24,hi=105,path=1):
    put(lens+0xa80,hi,2);put(lens+0xa82,lo,2)
    pp=arg+0x400
    put(connected,1);put(kind,{1:0,2:1,3:2,4:0}[path])
    put(electronic,int(path!=4));put(special,0,1)
    info=arg+0x900
    put(obj+8,info if path==1 else 0)
    put(obj+0x54,info if path==4 else 0)
    put(info+0x48,lo if path==4 else lo*10,2)
    put(info+0x4a,hi if path==4 else hi*10,2)
    put(lens+0x4bc,(x+5)//10,2)
    put(lens+0x9d0,(x+5)//10,2)
    put(obj+4,pp if path==1 else 0)
    put(lens+0x4e4,pp if path==2 else 0)
    put(lens+0x4ee,x if path==3 else 0,2)
    put(obj+0x50,pp if path==4 else 0)
    put(pp+14,x,2);put(pp+6,x,2);put(pp+16,x//10,2)
def ratio(): return call(active[0],arg)
def desc(w,h,idx=4):
    ptr=arg+0x81
    u.mem_write(ptr,pack('<6H',w,h,w,h,w,h))
    call(active[idx],1,2,1024,4,ptr)
    assert jpeg[-1][4]==ptr
    return unpack_from('<6H',u.mem_read(ptr,12))
def setmode(v): setval('mode',v)
header=call(base+entry)
assert get(header)==0x33443553
register,ready,unload=[get(header+i) for i in (16,20,24)]
assert call(register,ctx)!=0
put(ctx,3)
assert call(register,ctx)==0
setmode(2)
call(ready,ctx)
assert len(items)==7 and not any(items[i]&1 for i in (1,3,9))
assert not active and not state('mode') and not bound and state('crop_style')==state('rec_lock')==1
print('PASS relocated S5P3, ABI, 7 menu items, cold boot off, no default key or active firmware calls')
for a,x,y,dest in sites[:6]+sites[8:11]:
    put(a+2,y^1,2)
    setmode(1)
    assert not active and not state('mode')
    put(a+2,y,2)
for fail in range(1,7):
    setmode(1)
    assert not active and not state('mode')
fail=0
put(pb,0)
setmode(1)
assert len(active)==6
put(pb,0x44414f4c)
fail=8
call(timer,0,now)
assert len(active)==6
fail=0
call(timer,0,now)
assert len(active)==8
print('PASS 9 mismatched fingerprints + 6 attach failures, PB3 delayed retry and rollback')
setval('target_pct',350)
assert state('target_pct')==300
for x,lo,hi,want in [(240,24,105,1024),(645,24,105,2048),(1050,24,105,3072),
                     (300,20,60,1536),(500,50,50,1024),(0,0,0,1024),
                     (1200,24,105,1024),(400,60,20,1024)]:
    lens_at(x,lo,hi)
    for i in range(4): assert call(active[i],arg)==want
for path in (1,4):
    lens_at(400,20,60,path)
    assert ratio()==2048
for path in (2,3):
    lens_at(400,20,60,path)
    assert ratio()==1024
for x in range(240,1051):
    lens_at(x)
    d=x-240
    extra=2048*d//810
    if d<10:extra=0
    elif d<15:extra=extra*(d-5)//10
    assert ratio()==1024+extra
for lr in (0x067991D1,0x067992B3):
    put(arg+24,lr)
    assert call(active[1],arg)==1024
put(arg+24,0)
assert call(active[1],arg)==3072
print('PASS 811 zoom samples, 2 active routes, 2 static routes bypassed, primes, missing lens, outliers, no double crop')
assert desc(6000,4000)==(6000,4000)*3
setval('crop_style',0)
for idx in (4,5):
    for x,w,h in ((240,6000,4000),(645,2976,1984),(1050,1968,1312)):
        lens_at(x)
        assert desc(6000,4000,idx)[:4]==(w,h,w,h)
    for w,h in ((4272,2848),(4992,3328),(6000,3376),(12000,8000)):
        assert desc(w,h,idx)==(w,h)*3
for tag,expected in ((0x920a,105),(0xa405,315)):
    put(arg+40,tag,2);put(arg+50,105,2)
    call(active[6],arg,arg+40,0)
    call(active[7],arg+8,arg+50,3,1,0)
    assert exif[-1]==expected
call(active[7],arg+8,arg+50,3,1,0)
assert exif[-1]==105
print('PASS twin JPEG callbacks, full dimensions by default, native crop only for 6000x4000, EXIF A405 and 920A')
put(video,4,1);put(movie,1,1)
for x,want in ((240,1024),(645,2048),(1050,3072)):
    lens_at(x)
    assert ratio()==want
for q in (0,0x8b,0x8c,0x9d,0xed,0xf4,0x80ed,0x80f8,0xf9,0xffff):
    put(qid,q,2);assert ratio()==1024
put(qid,0xa3,2)
put(mov,0xf4,2);assert ratio()==1024
put(mov,0,2)
put(raw,1,1);assert ratio()==1024
put(raw,0,1);assert ratio()==3072
setmode(2);assert state('mode')==1
put(video,0,1);put(movie,0,1)
put(qid,0xf4,2);assert ratio()==3072
now=0xffffff00
assert key(15)==0 and ratio()==1024
now=1000;assert ratio()==1024
now=3000;assert ratio()==3072
put(qid,0xa3,2)
print('PASS live lens mapping during REC and static lock for settings, >4K/3K/S&Q/unknown/HDMI RAW bypass, red-button guard across wrap')
setmode(2)
setval('target_pct',150)
assert ratio()==1536
setval('hotkey_preset',1)
assert bound==20
assert key('toggle',4)==0 and key(32)==0
opened=1; assert key('toggle')==0
opened=0; conflict=1;assert key('toggle')==0
conflict=0; assert key('toggle')==1 and key(32)==1 and state('target_pct')==155
now+=5000; assert key(32)==0 and not state('dial_armed',1)
assert key('toggle')==1 and key(7)==1 and state('target_pct')==100 and key(7)==0
setval('target_pct',200)
assert key('toggle',flags=8)==1 and state('target_pct')==100
assert key('toggle')==1
put(movie,1,1)
assert key(32)==0 and key('toggle')==0 and key(7)==0 and key(15)==0
setval('target_pct',300)
assert state('target_pct')==100
put(movie,0,1)
setval('rec_lock',0)
put(movie,1,1)
assert key('toggle')==1 and key(32)==1 and state('target_pct')==105
put(movie,0,1)
setval('hotkey_preset',0)
assert key(32)==0 and key('toggle')==0
print('PASS Fn2 restricted to Live View, conflicts/menu/lock pass through, 0.05 step, timeout, SET and long-press reset, optional REC unlock')
setmode(0)
assert not active
setmode(1)
assert len(active)==8
old=len(yields)
call(unload,ctx,1)
assert not active and len(yields)==old
assert call(register,ctx)==0
call(ready,ctx)
assert not state('mode') and not active
setmode(1)
assert len(active)==8
call(unload,ctx,0)
assert not active and len(yields)>old
print('PASS off, restart, no sleep on power-off, all hooks removed at unload')
print('SHA256',hashlib.sha256(b).hexdigest())
