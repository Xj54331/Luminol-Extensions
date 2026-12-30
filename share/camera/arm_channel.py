# SPDX-License-Identifier: GPL-3.0-only
"""LumiShare channel regressions against a packaged S5 ARM binary.

All transport is in memory. The pinned Receiver and Express build and verify
the control messages. Fake SDK events replace every UDP/TCP system call.
Use --old with --plugin pointing at the unmodified 0.4.4 image.
"""
import argparse
import asyncio
import hashlib
from pathlib import Path
from types import SimpleNamespace

from arm_flow import ROOT, Camera, PHONE, advertisement
from lyra_control import HEADER, CONVERSATION, PUSH, ACK, message, fields
from lyra_express import Express, choice, node, number
from lyra_receiver import Receiver, Inbox, manifest
from lyra_session import LOCAL

OLD_SHA = 'a5abe1f886f9a8bc288a14d250a5d26db2fd3da9ff647321ecb19506448f9ca5'
UDP, TCP = 53123, 44777
CASES = {
    'proxy_kind':60, 'rtm':61, 'duplicate':62, 'too_many':62, 'broken_tlv':62,
    'port':63, 'port_hi':63, 'key_size':64, 'key_type':64,
    'count0':65, 'count9':65, 'count_type':65, 'count5':66, 'count8':66,
    'invalid':67, 'count4':67, 'full':67, 'high_tag':67, 'max_tag':67,
    'unused_size':67, 'sixty_four':67, 'connect_closed':68,
    'lane_closed':69, 'write':70, 'connect_timeout':71,
}
EXTENSION = {'high_tag','max_tag','unused_size','sixty_four'}


class Channel(Camera):
    def __init__(self, raw, case):
        self.case = case
        self.attempts = []
        self.writes = 0
        self.approved = False
        self.sn = self.una = 0
        super().__init__(raw, SimpleNamespace(port=UDP))

    def dispatch(self, name, off, a, b, c, d):
        if name == 'NET3':
            if off == 28:  # tcp_connect
                assert (a,b) == (PHONE,TCP)
                self.attempts.append(self.now)
                if self.case == 'full':
                    return -3
                if self.expected == 67:
                    return -2
                assert self.expected > 67 and not self.streams
                self.streams[8] = (c,d)
                return 8
            if off == 36:  # tcp_close
                self.streams.pop(a)
                return 0
            if off == 32:  # tcp_send, force an unrecoverable write error
                assert self.case == 'write' and self.approved and a == 8 and c > 0
                self.writes += 1
                return -5
        return super().dispatch(name,off,a,b,c,d)

    def tick(self, dt=1):
        self.now += dt
        for uid,(cb,ctx,_) in tuple(self.udp.items()):
            self.call(cb,ctx,uid,4,0,0,0,0)

    def signal(self, event):
        cb,ctx = self.streams[8]
        if event == 3:
            del self.streams[8]  # SDK releases a closed slot before the callback
        self.call(cb,ctx,8,event,0,0)
        self.tick()

    def begin(self):
        self.call(self.offset(11,48),self.offset(11,40),0)
        for action in (1,8):
            self.action(action)
            self.tick()
            assert [item[0] for item in self.pending] == ['echo','dns']
            self.pending.clear()
            self.deliver(next(iter(self.udp)),PHONE,5353,advertisement(UDP))
        self.tick(250)
        self.tick()
        assert self.display(9) == 'lshr.sync'

    async def read(self,timeout=5):
        # Match the normal peer interface without opening a real socket.
        while self.pending:
            kind,_,packet = self.pending.popleft()
            assert kind == 'send'
            conv,cmd,frag,_,_,seq,_,n = HEADER.unpack_from(packet)
            assert conv == CONVERSATION and frag == 0 and n == len(packet)-HEADER.size
            if cmd == ACK:
                continue
            assert cmd == PUSH and seq == self.una
            self.una += 1
            return packet[HEADER.size:]
        raise AssertionError((self.case,'missing request',self.display(2),self.display(9)))

    async def write(self,frame):
        packet = HEADER.pack(CONVERSATION,PUSH,0,128,self.now,self.sn,self.una,len(frame))
        self.sn += 1
        self.deliver(next(iter(self.udp)),PHONE,UDP,packet+frame)
        self.tick()


def hello(case):
    port = {'port':1023,'port_hi':65536}.get(case,TCP)
    count = int(case[5:]) if case.startswith('count') and case[5:].isdigit() else 1
    extra = []
    if case == 'duplicate':
        extra.append(number(3,TCP))
    elif case in ('too_many','sixty_four'):
        extra.extend(node(5,k,b'') for k in range(6,68 if case=='too_many' else 67))
    elif case == 'broken_tlv':
        extra.append(node(5,7,b'abc')[:-1])
    elif case == 'high_tag':
        extra.append(node(5,64,b'x'))
    elif case == 'max_tag':
        extra.append(node(5,65535,b'x'))
    elif case == 'unused_size':
        extra.append(node(4,6,b'x'))
    key = node(1 if case=='key_type' else 5,4,bytes(range(15 if case=='key_size' else 16)))
    lanes = node(5 if case=='count_type' else 1,5,bytes([count]))
    return choice(1,number(3,port),key,lanes,*extra)


async def test(raw,case,old):
    cam = Channel(raw,case)
    # With lane policies available, fail the first connect on valid large
    # counts, while the 0.4.5 baseline should still refuse before connecting.
    cam.expected=67 if CASES[case]==66 and 12 in cam.items else CASES[case]
    cam.begin()
    peer = Receiver(cam)
    await peer.accept_service(b'ABCD',b'Channel test',lambda _: None)
    proxy = Express(peer)
    assert fields(await proxy.read(5))[2] == LOCAL
    proxy.channel = 7
    await proxy.write(6,message((2,proxy.channel),(3,0)))
    assert cam.display(9) == 'lshr.hello'
    if case == 'proxy_kind':
        await proxy.write(2,bytes(12)+hello(case))
    elif case == 'rtm':
        await proxy.write(1,bytes(12)+hello(case))
    else:
        await proxy.post(hello(case))

    # Allow a staged connector to start on the following SDK tick.
    for _ in range(5):
        if cam.attempts or not cam.udp:
            break
        cam.tick()
    if case in ('full','connect_timeout'):
        for _ in range(140):
            if not cam.udp:
                break
            cam.tick(100)
        if not old and case == 'full':
            assert len(cam.attempts)>1 and cam.now-cam.attempts[0]>=1200
    elif case == 'connect_closed':
        cam.signal(3)
    elif case in ('lane_closed','write'):
        cam.signal(1)
        inbox = Inbox(peer)
        inbox.lane, inbox.serial = proxy, 1
        offer = await inbox.request(1)
        assert manifest(offer)[:2] == ('SAMPLE.JPG',12246)
        await inbox.respond(2,offer,0)
        await proxy.event(3)
        cam.approved = True
        if case == 'lane_closed':
            cam.signal(3)
        if cam.udp:
            await proxy.post(choice(4,number(1,1),number(2,1)))
        if cam.udp:
            cam.tick()

    status,stage = cam.display(2),cam.display(9)
    print(case,status,stage,'connects',len(cam.attempts),'writes',cam.writes,flush=True)
    if old:
        assert status == ('lshr.deadline' if case=='connect_timeout' else 'lshr.tcpfail')
        if CASES[case] <= 66 or case in EXTENSION:
            assert stage == 'lshr.hello' and not cam.attempts
    else:
        assert status.startswith('H%d ' % cam.expected),(case,status)
        assert bool(cam.attempts) == (cam.expected >= 67)
    assert cam.writes == int(case == 'write')
    assert not cam.udp and not cam.streams and not cam.heap_size and not cam.tcp_bytes
    assert cam.local_socket is None and not cam.writers


async def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument('--plugin',type=Path,default=ROOT/'mods/lumishr.s5p')
    cli.add_argument('--old',action='store_true',help='assert 0.4.4 failure behavior')
    cli.add_argument('--case',choices=CASES,action='append')
    args = cli.parse_args()
    raw = args.plugin.read_bytes()
    sha = hashlib.sha256(raw).hexdigest()
    print('S5P3 SHA256',sha,flush=True)
    assert (sha == OLD_SHA) == args.old, 'pass --old only for the original 0.4.4'
    for case in (args.case or CASES):
        await test(raw,case,args.old)
    print('PASS ARM channel matrix',len(args.case or CASES))


if __name__ == '__main__':
    asyncio.run(main())
