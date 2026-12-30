"""Unicorn test of relocated S5P3. Synthetic firmware, no camera or SD access."""
import struct,zlib,subprocess
from pathlib import Path as P
from unicorn import *
from unicorn.arm_const import *
r=P(__file__).resolve().parents[1]
B=0x100000
sym={a[2]:B+int(a[0],16) for line in subprocess.check_output(['arm-none-eabi-nm',str(r/'build/plg_vidlut.elf')]).decode().splitlines() if len(a:=line.split())==3}
u=Uc(UC_ARCH_ARM,UC_MODE_THUMB)
u.reg_write(UC_ARM_REG_C1_C0_2,0xf00000)
u.reg_write(UC_ARM_REG_FPEXC,0x40000000)
u.mem_map(B,0x50000)
for a in [0x06500000,0x06600000,0x08a00000,0x08b00000,0x08c00000,0x09000000,0x0b300000]:u.mem_map(a,0x100000)
def wr(a,v,n=4):u.mem_write(a,(v%(1<<(8*n))).to_bytes(n,'little'))
def rd(a,n=4):return int.from_bytes(u.mem_read(a,n),'little')
data=(r/'out/mods/vidlut.s5p').read_bytes()
magic,abi,entry,n,bss,count,crc,_=struct.unpack_from('<8I',data)
assert magic==0x33503553 and abi==3 and zlib.crc32(data[32:])==crc
u.mem_write(B,data[32:32+n])
for off, in struct.iter_unpack('<I',data[32+n:]):wr(B+off,B+rd(B+off))

S=B+0x30000
H=0x0651e8da
O=0x065251c0
rec=0x0b3939d8
play=0x08aa0ca7
settings=S+0x600
out=S+0x800
api=S+0x400
ui=S+256
ctx=S+600
wr(ctx,3);wr(ctx+16,api+1);wr(S+4,24);wr(ui+4,256)
K=S+0x3000;V=K+256
movie=0x0b397588;ps=0x08cc1864
wr(movie,4,1);saved={};text=[]
for where,k in [(K+8,6),(K+16,7),(K+32,8),(V+8,9),(V+16,10),(V+20,11),(ui+52,12),(ui+56,13),(ui+12,14),(ui+16,15),(ui+80,16),(ui+64,17),(S+8,1),(S+16,2),(ui+32,3),(ui+44,4),(ui+68,5)]:wr(where,api+1+4*k)
regs=[UC_ARM_REG_R0+i for i in range(4)]
hooks={};items=[];toasts=[];calls=[];fail=0
def intercept(u,pc,size,extra):
    a,b,c,d=[u.reg_read(x) for x in regs];v=0
    if pc==api:v={0x334b4f48:S,0x20334955:ui,0x3359454b:K,0x2033564b:V}[a]
    elif pc==api+4:
        assert a==H
        if fail==1:v=-1
        else:hooks[a]=b;wr(c,17);wr(d,(O if not fail else O+4)|1)
    elif pc==api+8:assert a==17;hooks.clear()
    elif pc==api+12:assert b==0x54554c56;v=9
    elif pc==api+16:assert a==9;items.append(b);v=len(items)
    elif pc==api+20:toasts.append(a)
    elif pc==api+32:v=1
    elif pc==api+44:saved[bytes(u.mem_read(b,10)).split(bytes(1))[0]]=c
    elif pc==api+60:text.append(bytes(u.mem_read(u.reg_read(UC_ARM_REG_SP) and rd(u.reg_read(UC_ARM_REG_SP)),64)).split(bytes(1))[0].decode())
    elif api+24<=pc<=api+68:v=0
    elif pc==O:
        assert a==settings and b==out
        calls.append(1);u.mem_write(out,stock)
    else:raise AssertionError(pc)
    u.reg_write(regs[0],v&0xffffffff);u.reg_write(UC_ARM_REG_PC,u.reg_read(UC_ARM_REG_LR))
for a in [api+i*4 for i in range(18)]+[O]:u.hook_add(UC_HOOK_CODE,intercept,begin=a,end=a)
end=B+0x48000
def run(fn,a=0,b=0):
    u.reg_write(UC_ARM_REG_SP,end-0x1000);u.reg_write(UC_ARM_REG_LR,end|1)
    u.reg_write(regs[0],a);u.reg_write(regs[1],b)
    u.emu_start(fn|1,end,count=3000000)
    assert u.reg_read(UC_ARM_REG_PC)==end and u.reg_read(UC_ARM_REG_SP)==end-0x1000
    return u.reg_read(regs[0])
assert run(B+entry)==sym['desc']
assert run(sym['start'],ctx)==0 and len(items)==14 and not hooks
def toggle(v):run(sym['set'],0,v)
def val(k):return rd(sym[k])
toggle(1);assert not hooks and val('fault')==1
wr(O,0x41f0e92d)
delta=O-H-4
wr(H,0xf000|(delta>>12),2);wr(H+2,0xf800|((delta>>1)&2047),2)
for fail in [1,2]:
    toggle(1);assert not hooks and val('fault')==fail+1 and not val('active')
fail=0;wr(rec,1,1);toggle(1);assert not hooks and toasts
wr(rec,0,1)
for flag in (0x08bdc310,0x08bdc314):
    wr(flag,1);toggle(1);assert val('fault')==4 and not val('active');wr(flag,0)
toggle(1);assert val('active') and len(hooks)==1
print('PASS activation, wrong firmware, registration failure, conflict rollback, recording lock')
def frame(applied,style=0,effect=22,table=0):
    global stock
    stock=struct.pack('<III',123,234,5)+struct.pack('<I',table)+bytes([0xa5])*2916
    wr(settings+8,style,1);wr(settings+40,effect,1)
    wr(out-4,123);wr(out+2932,234)
    before=len(calls);run(hooks[H],settings,out)
    assert len(calls)==before+1 and rd(out-4)==123 and rd(out+2932)==234
    got=bytes(u.mem_read(out,2932))
    if not applied:assert got==stock;return
    assert got[:16]==struct.pack('<IIII',123,234,7,7)
    nodes=struct.unpack_from('<729I',got,16)
    return nodes
for style in [12,17,23]:frame(False,style)
frame(False,effect=0);frame(False,table=3)
wr(play,2,1);frame(False);wr(play,0,1)
assert val('used')==0
frame(True);wr(rec,1,1);toggle(0);frame(True,table=2)
assert val('seen')==8 and val('used')==2 and val('during')==1
wr(rec,0,1);toggle(0);frame(False);assert val('seen')==8
toggle(1);assert val('used')==0;frame(True)

print('PASS stock preservation, playback/filter/HLG/V-Log, 729 nodes, bounds, recording counters, disable/re-enable')
import numpy as np,sys
sys.path.insert(0,str(r))
from bake import grid
bank=np.load(r/'bank.npy')
def choose(k,v):run(sym['choice_set'],sym[k],v)
unique=set()
for choice,t in enumerate(bank):
    choose('preset',choice)
    for strength in range(4):
        choose('strength',strength)
        assert val('preset')==choice and val('strength')==strength
        expected=(grid*(3-strength)+t*(strength+1))/4
        y,u1,v=np.minimum(63,np.floor(expected/[4*131/128,4,4]+0.5)).astype(int).T
        got=frame(True)
        assert np.array_equal(got,(y<<12)|(u1<<6)|v),(choice,strength)
        unique.add(got)
assert len(unique)==80
wr(rec,1,1);choose('preset',0);choose('strength',0);assert frame(True)==got
wr(rec,0,1);choose('preset',20);choose('strength',5);assert frame(True)==got
busy=sym['buffers']+(1-val('current'))*2920
wr(busy,1);choose('preset',0);assert frame(True)==got;wr(busy,0)

print('PASS 20 x 4 = 80 distinct ARM tables; 58,320 nodes; monitor and REC guards, busy rollback')
log=np.load(r/'vlog.npy')
assert np.array_equal(log[:21],np.load(r/'base.npy'))
for j in range(24):
    choose('logpreset',j)
    for k in range(5):
        choose('logstrength',k)
        t=(log[0]*(4-k)+log[j+1]*k)/4
        y,cb,cr=np.minimum(63,np.floor(t/[4*131/128,4,4]+0.5)).astype(int).T
        assert np.array_equal(frame(True,10),(y<<12)|(cb<<6)|cr)
        assert frame(True,11)==frame(True,10)
assert frame(True)==got
print('PASS 120 V-Log combinations, both style codes, independent normal bank')
ev=S+0x2100
def key(code,ident=0,mask=0):
    if code==30 and ident==0:ident=18
    wr(ev,ident);wr(ev+4,code);wr(ev+8,1);wr(ev+24,mask)
    return run(sym['key'],0,ev)
toggle(0);wr(movie,0,1);wr(ps,10,1)
assert key(30)==0 and val('opened')==0
wr(movie,4,1);assert key(30)==2 and val('opened')==1 and val('active')
assert key(17)==2 and val('logpreset')==0
assert key(3)==2 and val('logstrength')==3
u.reg_write(regs[2],480);run(sym['draw'],0,720)
assert 'V-LOG' in text and '75%' in text
key(6);frame(False,10);key(6);frame(True,10)
key(18);assert not val('active') and val('logpreset')==23 and val('logstrength')==4
key(30);key(17);key(12);key(17);key(5);key(3);key(7)
assert saved[b'_ui.8']==0 and saved[b'_ui.9']==3 and saved[b'stars']==1
assert val('preset')==19 and val('strength')==3
frame(True,10)
u.reg_write(regs[2],480);run(sym['draw'],0,720)
assert 'LOG > LUT' in text
assert key(17)==0
key(30);assert key(19)==0 and not val('opened')
key(30);assert key(22)==0 and not val('opened')
wr(rec,1,1);assert key(30)==0
wr(rec,0,1);wr(movie,0,1);frame(False,10)
wr(movie,4,1);key(30);key(6);key(7);assert not val('active')
# Scroll back from 01 through the four V-Log-only looks.
key(30)
for idx,label in [(i,f"{i+1} Log") for i in range(23,19,-1)]:
    key(16)
    assert val('logpreset')==idx
    text.clear();u.reg_write(regs[2],480);run(sym['draw'],0,720)
    assert label in text
key(12);key(7)
assert saved[b'stars']==(1<<20)+1
wr(ps,0,1);key(30);key(17);assert val('preset')==0
key(5);assert val('preset')==0
key(7);wr(ps,10,1);key(30);key(5);assert val('logpreset')==0
key(5);assert val('logpreset')==20
key(7);toggle(0)
print('PASS names, wrap, favorites isolation, unchanged v0.3 tables')
choose('trigger',1);assert key(30)==0 and key(18)==2
key(15);assert not val('opened') and not val('active')
choose('autostart',1);run(sym['ready']);assert val('active')
run(sym['stop']);frame(False)
print('PASS photo pass-through, AF-mode, HUD, dial, strength, cancel, compare, star, confirm, half-press, REC')

# Independent, canonical Y/U/V array. Compare every 18-bit word at the ISP boundary.
from itertools import product
def exact(is_log,one,k,two,m,reverse=False):
    if reverse and not is_log:one,k,two,m=two,m,one,k
    src=log[0].astype(np.int64) if is_log else grid
    base=log[one+1].astype(np.int64) if is_log else bank[one].astype(np.int64)
    v=(4-k)*src+k*base
    if m:
        vol=np.empty((9,9,9,3),np.int64)
        vol[tuple((grid//32).T)]=bank[two]
        if not is_log and not k:v=grid*(4-m)+bank[two].astype(np.int64)*m
        else:
            pos=v/128.
            left=np.minimum(np.floor(pos).astype(int),7)
            delta=pos-left
            y=np.zeros((729,3))
            for d in product([0,1],repeat=3):
                y+=vol[tuple((left+d).T)]*np.prod(np.where(d,delta,1-delta),1)[:,None]
            v=((4-m)*v+m*np.floor(y*4+.5).astype(int)+2)//4
    yy,uu,vv=np.clip(np.floor(v/[16*131/128,16,16]+.5),0,63).astype(int).T
    return (yy<<12)|(uu<<6)|vv
choose('trigger',0);toggle(1);wr(ps,0,1)
choose('preset',1);choose('logpreset',23);choose('second',3)
checks=0
for k in range(5):
    choose('strength',k-1 if k else 4);choose('logstrength',k)
    for m in range(5):
        choose('amount2',m)
        for rev in [0,1]:
            choose('reverse',rev)
            if k or m:assert np.array_equal(frame(True),exact(False,1,k,3,m,rev)), (k,m,rev)
            else:frame(False)
            assert np.array_equal(frame(True,10),exact(True,23,k,3,m)), (k,m,rev)
            checks+=2
for j in range(20):
    choose('second',j)
    assert np.array_equal(frame(True),exact(False,1,4,j,4,True))
    assert np.array_equal(frame(True,11),exact(True,23,4,j,4))
    checks+=2
choose('reverse',0);choose('amount2',2)
before=frame(True);bl=frame(True,10)
wr(rec,2,1);choose('amount2',3);choose('second',2);choose('reverse',1)
assert frame(True)==before and val('amount2')==2 and val('second')==19 and val('reverse')==0
wr(rec,0,1)
busy_log=sym['buffers']+(3-rd(sym['current']+4))*2920
wr(busy_log,1);choose('second',4);assert val('second')==19 and frame(True)==before and frame(True,10)==bl
wr(busy_log,0)
key(30);key(27);assert val('layer_b')==1
key(17);key(4);assert val('second')==0 and val('amount2')==3
key(27);key(16);key(15);assert frame(True)==before and frame(True,10)==bl
key(30);key(27);key(17);key(4);key(7)
assert saved[b'_ui.12']==0 and saved[b'_ui.13']==3 and saved[b'_ui.6']==1
choose('second',20);choose('amount2',5);choose('reverse',2)
assert val('second')==0 and val('amount2')==3 and val('reverse')==0
print('PASS',checks,'dual-bank frame checks including A-only/B-only, STD bypass, restored Log, layer order, 20 overlays')
print('PASS WB layer switch, busy rollback both banks, invalid values, REC 2, Q cancel, SET persistence')
assert key(30,57)==0 and key(30,21,0x800)==0 and not val('opened')
assert key(30,21)==2 and val('opened')
assert key(4,0,0x800)==0 and not val('opened')
key(30);key(27);key(17);key(3)
assert val('second')==1 and val('amount2')==2
busy_log=sym['buffers']+(3-rd(sym['current']+4))*2920
wr(busy_log,1);key(15)
assert val('opened') and val('second')==1 and val('amount2')==2
wr(busy_log,0);key(15)
assert not val('opened') and val('second')==0 and val('amount2')==3
print('PASS physical AF/MF passthrough, simultaneous REC key, retryable atomic cancellation')
