# SPDX-License-Identifier: GPL-3.0-only
"""Exercise the packaged ARM sender with eight advertised lanes, no phone consent.
Only in-memory messages, simulated time and SDK callbacks. No real sockets.
"""
import argparse
import asyncio
import hashlib
from pathlib import Path

from arm_channel import (Channel, ROOT, Receiver, Express, LOCAL, Inbox, manifest,
                         fields, message, PHONE, TCP, UDP, HEADER, CONVERSATION,
                         ACK, PUSH, hello)

COMMON = {'silent':'H74 ', 'no_ack':'H75 ', 'cancel':'lshr.stop',
          'cancel_wait':'lshr.stop', 'full':'H67 '}
BATCH = {'release_error':'H73 ', 'cancel_reused':'lshr.stop', 'refill_full':'H67 '}


class Limited(Channel):
    def __init__(self, raw, case):
        self.opened = []
        self.closed = []
        self.active = {}
        self.confirmed = self.peak = 0
        self.connecting = self.failed = self.blocked_at = None
        super().__init__(raw, case)

    def dispatch(self, name, off, a, b, c, d):
        if name == 'NET3':
            if off == 28:
                assert (a,b) == (PHONE,TCP) and self.connecting is None
                self.attempts.append(self.now)
                index = len(self.opened)
                if index == {'full':2, 'refill_full':4}.get(self.case):
                    if self.blocked_at is None:
                        self.blocked_at = self.now
                    return -3
                assert index < 8 and len(self.streams) < 4
                cid = next(x for x in range(8,12) if x not in self.streams)
                self.active[cid] = index
                self.streams[cid] = (c,d)
                self.opened.append(cid)
                self.peak = max(self.peak, len(self.active))
                self.connecting = cid
                return cid
            if off == 32:
                self.writes += 1
                return -5
            if off == 36:
                # Model an SDK close error that relinquishes the identifier.
                # A second close would risk closing another client's socket.
                assert a in self.active and a != self.failed, (a,self.closed)
                index = self.active.pop(a)
                self.streams.pop(a)
                self.closed.append(index)
                if a == self.connecting:
                    self.connecting = None
                if self.case == 'release_error' and self.failed is None:
                    assert 2 <= index < self.confirmed == len(self.opened) == 4
                    self.failed = a
                    return -3
                return 0
        return super().dispatch(name,off,a,b,c,d)

    def connect_or_cancel(self):
        for _ in range(48):
            if not self.udp or self.display(9) != 'lshr.lanes':
                return
            for index in range(min(2, len(self.opened))):
                assert self.active[self.opened[index]] == index
            cid = self.connecting
            if cid is None:
                self.tick(100)
                continue
            if len(self.opened) == {'cancel':2, 'cancel_reused':5}.get(self.case):
                self.action(8)
                self.tick()
                return
            self.connecting = None
            cb,ctx = self.streams[cid]
            assert self.active[cid] == self.confirmed
            self.confirmed += 1
            self.call(cb,ctx,cid,1,0,0)
            self.tick()
        raise AssertionError('connection loop stalled')

    def ignore_offer(self):
        if self.case == 'cancel_wait':
            self.action(8)
            self.tick()
        elif self.case == 'silent':
            # A transport ACK never authorizes file transfer.
            packet = HEADER.pack(CONVERSATION,ACK,0,128,self.now,self.una-1,self.una,0)
            self.deliver(next(iter(self.udp)),PHONE,UDP,packet)
            self.tick(39999)
            assert self.display(2) == 'lshr.running' and not self.pending, self.display(2)
            self.tick()
        else:
            assert self.case == 'no_ack'
            data = None
            for _ in range(78):
                if not self.udp:
                    break
                self.tick(500)
                while self.pending:
                    _,_,packet = self.pending.popleft()
                    hdr = HEADER.unpack_from(packet)
                    assert hdr[1] == PUSH and hdr[5] == self.una-1
                    if data is None:
                        data = packet[HEADER.size:]
                    assert data == packet[HEADER.size:]
            assert data

    def verify(self, expected):
        status = self.display(2)
        assert status.startswith(expected), (self.case,status,self.display(9),self.display(10))
        if self.case in ('full','refill_full'):
            assert len(self.attempts) > len(self.opened)+1
            assert self.now-self.blocked_at >= 1200
            assert self.display(10).endswith(' -3')
        elif self.case == 'release_error':
            assert self.failed is not None and self.display(10).endswith(' -3')
        elif self.case in ('cancel','cancel_reused'):
            assert self.confirmed == (1 if self.case=='cancel' else 4)
        assert not self.streams and not self.writers and not self.udp and not self.active
        assert self.connecting is None and self.local_socket is None
        assert sorted(self.closed) == list(range(len(self.opened)))
        assert not self.heap_size and not self.writes and not self.tcp_bytes
        assert all(HEADER.unpack_from(pkt)[1] == ACK for _,_,pkt in self.pending)


async def check(raw, policy, case, expected):
    cam = Limited(raw,case)
    ctx, get, put = (cam.offset(12,n) for n in (40,44,48))
    assert cam.call(get,ctx) == 0
    cam.call(put,ctx,policy)
    assert cam.call(get,ctx) == policy
    cam.begin()
    cam.call(put,ctx,(policy+1)%3)
    assert cam.call(get,ctx) == policy
    peer = Receiver(cam)
    await peer.accept_service(b'ABCD',b'Limit test',lambda _:None)
    proxy = Express(peer)
    assert fields(await proxy.read(5))[2] == LOCAL
    proxy.channel = 7
    await proxy.write(6,message((2,proxy.channel),(3,0)))
    await proxy.post(hello('count8'))
    cam.connect_or_cancel()
    if case in ('silent','no_ack','cancel_wait'):
        assert cam.display(9) == 'lshr.waitphone', (cam.display(2),cam.display(9))
        count = 8 if policy == 1 else 4
        assert len(cam.opened) == cam.confirmed == count
        assert len(cam.active) == cam.peak == 4 and {0,1} <= set(cam.active.values())
        inbox = Inbox(peer)
        inbox.lane, inbox.serial = proxy, 1
        offer = await inbox.request(1)
        assert manifest(offer)[:2] == ('SAMPLE.JPG',12246)
        cam.ignore_offer()
    cam.verify(expected)
    print('PASS', policy,case,cam.display(2),'opened',len(cam.opened),
          'peak',cam.peak,'closed',len(cam.closed),'bytes',cam.tcp_bytes,flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--plugin',type=Path,default=ROOT/'mods'/'lumishr.s5p')
    parser.add_argument('--policy',type=int,choices=range(3),action='append')
    parser.add_argument('--case',choices=COMMON|BATCH,action='append')
    args = parser.parse_args()
    raw = args.plugin.read_bytes()
    print('ARM SHA256',hashlib.sha256(raw).hexdigest(),flush=True)
    total = 0
    for policy in args.policy or range(3):
        for case,expected in (COMMON|BATCH if policy == 1 else COMMON).items():
            if not args.case or case in args.case:
                asyncio.run(check(raw,policy,case,expected))
                total += 1
    if not total:
        parser.error('no applicable cases for selected policy')
    print('PASS',total,'ARM resource tests, no approval and no file bytes')


if __name__ == '__main__':
    main()
