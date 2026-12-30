# SPDX-License-Identifier: GPL-3.0-only
"""Deterministic invitation timing on packaged S5 ARM code. No real sockets."""
import argparse
import hashlib
from pathlib import Path
import struct
from types import SimpleNamespace

from arm_flow import Camera, ROOT, PHONE, advertisement

PORT = 53123
SLOW, FAST = 1, 0
LABEL = {SLOW:'5 s', FAST:'0.25 s'}
WITHDRAW = (struct.pack('!6H',0,0x8400,0,1,0,0)
            + b'\x0812345678\x0a_lyra-mdns\x04_udp\x05local\0'
            + struct.pack('!HHIH',16,1,0,0))


class Clock(Camera):
    def tick(self, dt):
        self.now = (self.now + dt) & 0xffffffff
        for uid,(cb,ctx,_) in tuple(self.udp.items()):
            self.call(cb,ctx,uid,4,0,0,0,0)
        assert not self.streams and not self.tcp_bytes and self.local_socket is None

    def option(self, value):
        self.call(self.offset(11,48),self.offset(11,40),value)

    def expect(self, value):
        assert self.call(self.offset(11,44),self.offset(11,40)) == value
        assert self.display(11) == LABEL[value]

    def quiet(self, queries):
        assert len(self.udp) == 1 and self.queries == queries
        assert not self.pending and not self.control_sends and not self.heap_size

    def query(self, total):
        assert [k for k,_,_ in self.pending] == ['echo','dns']
        self.pending.clear()
        self.quiet(total)

    def receive(self, data):
        self.deliver(next(iter(self.udp)),PHONE,5353,data)

    def idle(self, result):
        assert self.display(2) == 'lshr.' + result, (result,self.display(2))
        assert not self.udp and not self.streams and not self.heap_size
        assert not self.pending and not self.tcp_bytes


def start(raw, mode, wrap=False):
    cam = Clock(raw,SimpleNamespace(port=PORT))
    assert 11 in cam.items
    if wrap:
        cam.now = 0xfffff000
    cam.expect(SLOW)
    cam.option(2)
    cam.expect(SLOW)
    if mode == FAST:
        cam.option(FAST)
        cam.expect(FAST)
    cam.action(1)
    cam.tick(0)
    cam.query(1)
    cam.receive(advertisement(PORT))
    cam.idle('found')
    cam.action(8)
    cam.quiet(1)
    cam.option(1-mode)
    cam.expect(mode)
    return cam


def preflight(cam, mode):
    if mode == SLOW:
        assert cam.display(9) == 'lshr.hold'
        cam.tick(1)
        cam.quiet(1)
        # An unsolicited, matching advertisement is not a recheck.
        cam.receive(advertisement(PORT))
        cam.tick(4748)
        assert cam.display(9) == 'lshr.hold'
        cam.quiet(1)
        cam.tick(1)
    else:
        cam.tick(0)
    cam.query(2)
    assert cam.display(9) == 'lshr.check'
    cam.option(1-mode)
    cam.expect(mode)


def confirm(raw, mode, lag=0, wrap=False):
    cam = start(raw,mode,wrap)
    t0 = cam.now
    preflight(cam,mode)
    if lag:
        cam.tick(lag)
        cam.quiet(2)
    cam.receive(advertisement(PORT))
    cam.option(1-mode)
    cam.expect(mode)
    cam.tick(249)
    cam.quiet(2)
    cam.receive(advertisement(PORT))
    cam.tick(1)
    elapsed = (cam.now-t0) & 0xffffffff
    assert elapsed == (5000 if mode else 250)+lag
    assert cam.heap_size and not cam.control_sends and cam.display(9)=='lshr.open'
    cam.tick(1)
    assert cam.control_sends==1 and cam.display(9)=='lshr.sync'
    assert len(cam.pending)==1 and cam.pending[0][0]=='send'
    cam.pending.clear()  # Discard the emulated sync, never open a real socket.
    cam.action(8)
    cam.tick(1)
    cam.idle('stop')
    print('PASS',LABEL[mode], 'elapsed', elapsed, 'reply lag', lag, 'wrap', wrap)


def abort(raw, mode, when, event):
    cam = start(raw,mode)
    if when == 'hold':
        cam.tick(4749)
        cam.quiet(1)
    else:
        preflight(cam,mode)
        if when == 'settle':
            cam.receive(advertisement(PORT))
            cam.tick(249)
            cam.quiet(2)
    if event in ('cancel','menu'):
        if event == 'cancel':
            cam.action(8)
        else:
            cam.visible = False
        cam.tick(1)
        cam.idle('stop')
        cam.visible = True
    elif event == 'withdraw':
        cam.receive(WITHDRAW)
        cam.idle('off')
    else:
        assert event == 'change'
        cam.receive(advertisement(PORT+1))
        cam.idle('changed')
    cam.tick(6000)
    assert not cam.control_sends and not cam.peak_heap
    cam.option(1-mode)
    cam.expect(1-mode)
    cam.action(8)
    cam.idle('first')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--plugin',type=Path,default=ROOT/'mods/lumishr.s5p')
    raw = parser.parse_args().plugin.read_bytes()
    print('ARM SHA256',hashlib.sha256(raw).hexdigest())
    for mode in (SLOW,FAST):
        confirm(raw,mode)
        confirm(raw,mode,lag=177)
        for when in ('query','settle'):
            for event in ('cancel','menu','change','withdraw'):
                abort(raw,mode,when,event)
    confirm(raw,SLOW,wrap=True)
    for event in ('cancel','menu'):
        abort(raw,SLOW,'hold',event)
    print('PASS ARM wait: 5 timings, 18 terminal paths, no network')


if __name__ == '__main__':
    main()
