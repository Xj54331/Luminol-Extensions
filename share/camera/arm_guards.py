# SPDX-License-Identifier: GPL-3.0-only
"""Offline regressions for the packaged ARM code. No real network needed."""
from types import SimpleNamespace
from arm_flow import ROOT, Camera, PHONE, AP, SHM, advertisement

raw=(ROOT/'mods/lumishr.s5p').read_bytes()
class Guard(Camera):
    opened=True
    def dispatch(self,name,off,a,b,c,d):
        if name=='UI3 ' and off==80:return int(self.opened)
        return super().dispatch(name,off,a,b,c,d)

    def tick(self,dt=1):
        self.now+=dt
        for i,(cb,ctx,_) in list(self.udp.items()): self.call(cb,ctx,i,4,0,0,0,0)

    def answer(self,port=53123,settle=True):
        self.tick()
        assert self.pending[0][0]=='echo' and self.pending[1][0]=='dns'
        self.pending.clear()
        self.deliver(0,PHONE,5353,advertisement(port))
        if settle and 10 in self.items and self.udp and not self.heap_size:self.tick(251)

    def idle(self,result):
        assert self.display(2)=='lshr.'+result,(result,self.display(2))
        assert not self.udp and not self.streams and not self.heap_size and not self.tcp_bytes

def fresh():
    f=Guard(raw,SimpleNamespace(port=53123))
    assert not f.pending and not f.jobs and f.display(4)=='.2'
    if 11 in f.items:
        assert f.display(11)=='5 s'
        f.call(f.offset(11,48),f.offset(11,40),0)
        assert f.display(11)=='0.25 s'
    f.action(8);f.idle('first')
    f.action(1);f.answer();f.idle('found')
    assert not f.control_sends
    return f

a=fresh()
a.call(a.offset(4,48),a.offset(4,40),1)
a.action(8);a.idle('choose')
a.call(a.offset(4,48),a.offset(4,40),2)
a.action(8);a.idle('first')
a=fresh();a.now+=50100;a.action(8);a.idle('expired')
a=fresh();a.action(8);a.answer(53124);a.idle('changed')
a=fresh();a.action(8);a.tick();a.deliver(0,0x0336a8c0,5353,advertisement(53123))
assert not a.control_sends
a.tick(9000);a.idle('none')
print('PASS no invitation on boot, auto, changed suffix/endpoint, wrong sender, expired selection')
for k in ('seq','empty','link'):
    a=fresh()
    if k=='seq':a.wr(SHM+100,0)
    if k=='empty':a.u.mem_write(SHM+104,bytes(32))
    if k=='link':a.wr(SHM+20,0)
    a.action(8);a.answer();a.idle('entropy')
    assert not a.control_sends
print('PASS unavailable random service aborts before session')
for how,end in [('menu','stop'),('press','stop'),('timeout','deadline'),('malformed','ctrl')]:
    a=fresh();a.action(8);a.answer()
    assert a.heap_size and not a.control_sends
    a.tick()
    assert a.control_sends==1 and a.display(9)=='lshr.sync'
    if how=='menu':a.opened=False
    if how=='press':a.action(8)
    if how=='malformed':a.deliver(0,PHONE,53123,b'\x00'*28)
    else:a.tick(9100 if how=='timeout' else 1)
    a.idle(end)
print('PASS close, repeat SET, timeout, bad frame: no sample bytes and no open handles')


# A valid announcement followed immediately by a withdrawal must not cause
# a connection to the former endpoint. Exercise each record separately.
if 10 in fresh().items:
    import struct
    instance=b'\x0812345678'
    service=b'\x0a_lyra-mdns\x04_udp\x05local\0'
    def goodbye(rr):
        name=(b'' if rr==12 else instance)+service
        value=instance+service if rr==12 else (bytes(7) if rr==33 else b'')
        return (struct.pack('!6H',0,0x8400,0,1,0,0)+name
                +struct.pack('!HHIH',rr,1,0,len(value))+value)
    for rr in [12,16,33]:
        a=fresh();a.action(8);a.answer(settle=False)
        assert not a.heap_size and not a.control_sends
        a.tick(249); assert not a.control_sends and not a.heap_size
        a.deliver(0,PHONE,5353,goodbye(rr));a.idle('off')
        assert not a.control_sends and a.display(10)=='--'
    for change in ['port','cancel','menu']:
        a=fresh();a.action(8);a.answer(settle=False)
        if change=='port':
            a.deliver(0,PHONE,5353,advertisement(53124));a.idle('changed')
        else:
            if change=='menu':a.opened=False
            else:a.action(8)
            a.tick(251);a.idle('stop')
        assert not a.control_sends
    a=fresh();a.action(8);a.answer(settle=False)
    a.tick(249)
    a.deliver(0,PHONE,5353,advertisement(53123))
    a.deliver(0,0x0336a8c0,5353,goodbye(16))
    assert not a.heap_size
    a.tick(1);assert a.heap_size and not a.control_sends
    a.tick(1);assert a.control_sends==1
    a.action(8);a.tick();a.idle('stop')
    print('PASS selected endpoint withdrawals (PTR, TXT, SRV), change, cancel, close and duplicate deadline')
