# SPDX-License-Identifier: GPL-3.0-only
"""S5 multi-lane interoperability test. All sockets bind to IPv4 loopback."""
import argparse
import asyncio
import hashlib
from pathlib import Path
import secrets
import socket
from unittest.mock import patch

import arm_flow as f
import testpeer as tp
from lyra_control import Control, fields, message
from lyra_express import Express, choice, node, number, value
from lyra_receiver import Inbox, Receiver, manifest, read_block
from lyra_session import LOCAL
from cryptography.hazmat.primitives.ciphers.aead import AESGCM

assert f.HOST == tp.HOST == '127.0.0.1'


async def serve(udp, dev, scenario, count, mode):
    """Extend testpeer._serve to collect all announced lanes and check EOF."""
    loop = asyncio.get_running_loop()
    packet, caller = await loop.sock_recvfrom(udp, 65535)
    assert caller[0] == f.HOST
    udp.connect(caller)
    control = Control(udp)
    await control.input(packet)
    session = Receiver(control)
    await session.accept_service(secrets.token_bytes(4), b'Lab receiver', lambda _: None)
    proxy = Express(session)
    init = fields(await proxy.read(5))
    assert init.get(2) == LOCAL
    proxy.channel = 7
    await proxy.write(6, message((2, proxy.channel), (3, 0)))
    inbox = Inbox(session)
    inbox.lane, inbox.serial = proxy, 1
    key = secrets.token_bytes(16)
    lanes = []
    try:
        with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as listener:
            listener.bind((f.HOST, 0))
            listener.setblocking(False)
            listener.listen(count)
            await proxy.post(choice(1, number(3, listener.getsockname()[1]),
                                    node(5,4,key), node(1,5,bytes([count]))))
            for _ in range(count):
                client, addr = await loop.sock_accept(listener)
                try:
                    assert addr[0] == f.HOST
                    lanes.append(await asyncio.open_connection(sock=client))
                except BaseException:
                    client.close()
                    raise
        offer = await inbox.request(1)
        name, size, identity, _ = manifest(offer)
        assert name == 'SAMPLE.JPG' and size == 12246
        reject = scenario == 'reject'
        dev.approved = not reject
        await inbox.respond(2, offer, int(reject))
        if not reject:
            row = await proxy.event(3)
            assert value(row,1,3) == 1 and value(row,4,5) == name.encode()
            assert value(row,5,5) == identity and value(row,2,4) == size.to_bytes(8,'big')
            await proxy.post(choice(4, number(1,1), number(2,mode)))
            cipher = AESGCM(key)
            # The synthetic fixture fits in one 256 KiB block. Parallel
            # delivery moves the empty end marker to the next lane.
            data = await read_block(lanes[0][0], cipher, 1, 0, size)
            assert len(data) == size and hashlib.sha256(data).hexdigest() == f.FIXTURE_SHA
            assert await read_block(lanes[mode-1][0], cipher, 1, size, 0) == b''
            dev.received = data
            await proxy.post(choice(5, number(1,1), number(2,1)))
            end = await inbox.request(7)
            assert end.get(2) == offer.get(3)
            await inbox.respond(8,end,int(scenario=='no_receipt'))
        # Detect stray bytes, including on the unused 3rd and 4th lanes.
        eof = await asyncio.gather(*(reader.read(1) for reader,_ in lanes))
        assert eof == [b'']*count, eof
        dev.closed = len(eof)
    finally:
        for _,writer in lanes:
            writer.close()
        await asyncio.gather(*(writer.wait_closed() for _,writer in lanes))


# s5_net_abi.h. Negative replies are generated *before* NET3 allocates a slot.
FULL, AGAIN, BUSY = -3, -6, -7


async def check(raw, count, mode, scenario, verbose, swap_connect=False, stress=False):
    totals = {}
    closed = set()
    original = f.Camera.dispatch
    flush0 = f.Camera.flush
    step0 = f.Camera.step
    injected = []
    # First connection encounters a full queue. Retry the second connection
    # while the first lane remains allocated and idle.
    faults = [(0,FULL),(1,AGAIN),(1,BUSY)] if stress else []
    delayed = {}
    completed = set()
    tick = 0

    async def step(self):
        await step0(self)
        if self.display(2) == 'lshr.tcpfail':
            raise AssertionError(('TCP setup failed', self.display(9), injected))


    async def flush(self):
        # Fault injection: only reorder connections that were initiated in
        # the same tick. A sequential sender naturally has nothing to swap.
        if swap_connect:
            ids = [n for n,(kind,_,_) in enumerate(self.pending) if kind == 'connect']
            if len(ids)>1:
                i,j = ids[:2]
                self.pending[i],self.pending[j] = self.pending[j],self.pending[i]
                print('reordered first two concurrent opens',flush=True)
        if stress:
            nonlocal tick
            tick += 1
            for _ in range(len(self.pending)):
                event = self.pending.popleft()
                if event[0] == 'connect':
                    assert event[1] not in delayed
                    delayed[event[1]] = (tick + 3, event)
                else:
                    self.pending.append(event)
            for cid,(due,event) in list(delayed.items()):
                if tick >= due:
                    del delayed[cid]
                    self.pending.append(event)
                    completed.add(cid)
        await flush0(self)

    async def responder(udp, dev, which):
        await serve(udp, dev, which, count, mode)

    def observe(self,name,off,a,b,c,d):
        if name == 'NET3' and off == 28 and stress:
            if faults and len(totals) == faults[0][0]:
                _, result = faults.pop(0)
                injected.append(result)
                return result
        if name == 'NET3' and off == 32:
            assert self.peer.approved and len(totals)==count and a not in closed
        rc = original(self,name,off,a,b,c,d)
        if name == 'NET3':
            if off == 28:
                assert rc not in totals
                totals[rc] = 0
            if off == 32:
                totals[a] += rc
            if off == 36:
                assert a in totals and a not in closed
                closed.add(a)
        return rc

    print('lanes',count,'mode',mode,scenario,flush=True)
    with (patch.object(tp, '_serve', responder), patch.object(f.Camera,'dispatch',observe),
          patch.object(f.Camera, 'flush', flush), patch.object(f.Camera,'step',step)):
        async with tp.peer(scenario) as dev:
            dev.approved = False
            cam = f.Camera(raw,dev,verbose)
            with socket.socket(socket.AF_INET,socket.SOCK_DGRAM) as sock:
                sock.bind((f.HOST,0))
                sock.connect((f.HOST,dev.port))
                sock.setblocking(False)
                cam.local_socket = sock
                try:
                    await cam.exercise(scenario)
                except BaseException:
                    print('FAIL',cam.display(2),cam.display(9),totals,closed,flush=True)
                    raise
                finally:
                    for writer in cam.writers.values():
                        writer.close()
            if stress:
                assert injected == [FULL, AGAIN, BUSY] and not faults
                assert not delayed and completed == set(totals)
                print('recovered',injected,'delayed opens',len(completed),flush=True)
            assert dev.closed == len(closed) == len(totals) == count
            assert not cam.pending and not cam.heap_size
            assert sum(totals.values()) == cam.tcp_bytes
            active = [i for i,n in enumerate(totals.values()) if n]
            assert active == ([] if scenario=='reject' else list(range(mode))), totals
            print('wire bytes by lane',list(totals.values()),'EOFs',dev.closed,flush=True)


async def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--plugin',type=Path,default=f.ROOT/'mods/lumishr.s5p')
    parser.add_argument('--count',type=int,choices=(2,4),action='append')
    parser.add_argument('--mode',type=int,choices=(1,2),action='append')
    parser.add_argument('--scenario',choices=('accept','reject','no_receipt'),action='append')
    parser.add_argument('--verbose', action='store_true')
    parser.add_argument('--swap-connect', action='store_true',
                        help='fault injection: swap concurrent opens; 0.4.4 may fail')
    parser.add_argument('--stress', action='store_true',
                        help='inject SDK FULL, AGAIN, BUSY and delay each connect by 3 ticks')
    args = parser.parse_args()
    raw = args.plugin.read_bytes()
    sha = hashlib.sha256(raw).hexdigest()

    print('S5P SHA256',sha,flush=True)
    for count in args.count or [2,4]:
        for mode in args.mode or [2,1]:
            for scenario in args.scenario or ['accept','reject','no_receipt']:
                await check(raw,count,mode,scenario,args.verbose,args.swap_connect,args.stress)
    print('PASS ARM multilane',flush=True)


if __name__ == '__main__':
    asyncio.run(main())
