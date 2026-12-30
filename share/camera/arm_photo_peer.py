# SPDX-License-Identifier: GPL-3.0-only
"""Transfer a generated P1000123.JPG from emulated S5 FS3 to a loopback peer.

The receiver advertises eight lanes and accepts four under the capped policy.
Mode 2 tests round-robin over *connected* sockets. A pass validates that model,
not whether any particular phone supports a smaller set of sockets.
"""
import argparse
import asyncio
import hashlib
from pathlib import Path
import secrets
import socket
import time
from types import SimpleNamespace

import arm_multilane as m

HOST = '127.0.0.1'
assert HOST == m.f.HOST == m.tp.HOST
NAME = 'P1000123.JPG'
SCENARIOS = ('accept', 'reject', 'no_receipt')
DEFAULT_SIZE = 8 * 12246 + 33


class Meter:
    """Count bytes actually consumed by the pinned receiver on one lane."""
    def __init__(self, reader):
        self.reader = reader
        self.total = 0

    async def readexactly(self, n):
        data = await self.reader.readexactly(n)
        self.total += len(data)
        return data


async def collect(dev, readers, key, mode, expected):
    cipher = m.AESGCM(key)
    body = bytearray()
    sizes = []
    while True:
        lane = len(sizes) % len(readers) if mode == 2 else 0
        pos = len(body)
        # anDrop authenticates the packet, stream ID, exact starting offset,
        # declared length, bounds and the final zero-size marker.
        block = await asyncio.wait_for(
            m.read_block(readers[lane], cipher, 1, pos, len(expected)-pos), 20)
        if not block:
            break
        assert block == expected[pos:pos + len(block)], (lane, pos, len(block))
        body.extend(block)
        sizes.append(len(block))
    assert body == expected and sizes
    assert hashlib.sha256(body).digest() == hashlib.sha256(expected).digest()
    dev.received = bytes(body)
    dev.blocks = sizes
    dev.eof_lane = lane


async def serve(udp, dev, scenario, advertised, mode, expected):
    loop = asyncio.get_running_loop()
    packet, caller = await loop.sock_recvfrom(udp, 65535)
    assert caller[0] == HOST and udp.getsockname()[0] == HOST
    udp.connect(caller)
    control = m.Control(udp)
    await control.input(packet)
    session = m.Receiver(control)
    await session.accept_service(secrets.token_bytes(4), b'Photo test', lambda _:None)
    proxy = m.Express(session)
    assert m.fields(await proxy.read(5)).get(2) == m.LOCAL
    proxy.channel = 7
    await proxy.write(6, m.message((2,7), (3,0)))
    inbox = m.Inbox(session)
    inbox.lane, inbox.serial = proxy, 1
    key = secrets.token_bytes(16)
    count = min(advertised,4)
    lanes = []
    try:
        with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as listener:
            listener.bind((HOST,0))
            listener.setblocking(False)
            listener.listen(count)
            await proxy.post(m.choice(1, m.number(3, listener.getsockname()[1]),
                                      m.node(5,4,key), m.node(1,5,bytes([advertised]))))
            for _ in range(count):
                client, addr = await loop.sock_accept(listener)
                try:
                    assert addr[0] == HOST
                    lanes.append(await asyncio.open_connection(sock=client))
                except BaseException:
                    client.close()
                    raise
        readers = [Meter(reader) for reader,_ in lanes]
        offer = await inbox.request(1)
        name,size,identity,digest = m.manifest(offer)
        assert (name,size) == (NAME,len(expected)), (name,size)
        assert offer.get(3) and m.fields(offer[5]).get(5) == b'image/jpeg'
        if digest:
            assert digest.lower() == hashlib.sha256(expected).hexdigest().encode()
        reject = scenario == 'reject'
        dev.approved = not reject
        await inbox.respond(2, offer, int(reject))
        if not reject:
            row = await proxy.event(3)
            assert m.value(row,1,3) == 1 and m.value(row,2,4) == size.to_bytes(8,'big')
            assert m.value(row,4,5) == name.encode() and m.value(row,5,5) == identity
            await proxy.post(m.choice(4, m.number(1,1), m.number(2,mode)))
            dev.ready = True
            await collect(dev, readers, key, mode, expected)
            dev.ready = False
            await proxy.post(m.choice(5, m.number(1,1), m.number(2,1)))
            end = await inbox.request(7)
            assert end.get(2) == offer[3]
            await inbox.respond(8,end,int(scenario=='no_receipt'))
        # Empty reads also rule out extra data after EOF and any bytes on
        # unused lanes (especially after rejection).
        eof = await asyncio.gather(*(reader.read(1) for reader,_ in lanes))
        assert eof == [b'']*count, eof
        dev.closed = len(eof)
        dev.wire = [reader.total for reader in readers]
    finally:
        for _,writer in lanes:
            writer.close()
        await asyncio.gather(*(writer.wait_closed() for _,writer in lanes))


async def check(raw, advertised, mode, scenario, size, verbose=False, stress=False):
    import arm_photo
    expected = arm_photo.sample(size)
    assert len(expected) == size and expected.startswith(b'\xff\xd8') and expected.endswith(b'\xff\xd9')
    count = min(4,advertised)
    active, sent, injected = {}, [], []
    print('ARM photo', scenario,'size',size,'lanes',advertised,'->',count,'mode',mode,flush=True)

    class Camera(arm_photo.Camera):
        def dispatch(self, name, off, a, b, c, d):
            if name == 'NET3':
                if off == 28:
                    assert len(sent) < count and not self.peer.approved
                if off == 32:
                    assert self.peer.approved and self.peer.ready and len(active) == count
                    assert a in active and c > 0
                    if stress:
                        # The first packet on each lane encounters temporary
                        # congestion. A retry must continue at the same offset.
                        if a not in injected:
                            injected.append(a)
                            return (m.AGAIN,m.BUSY,m.FULL)[active[a] % 3]
                        c = min(c,1733)
                if off == 36:
                    active.pop(a)
            rc = super().dispatch(name,off,a,b,c,d)
            if name == 'NET3' and off == 28 and rc >= 0:
                assert rc not in active
                active[rc] = len(sent)
                sent.append(0)
            if name == 'NET3' and off == 32 and rc > 0:
                sent[active[a]] += rc
            return rc

    with socket.socket(socket.AF_INET,socket.SOCK_DGRAM) as udp, \
         socket.socket(socket.AF_INET,socket.SOCK_DGRAM) as local:
        for sock in (udp,local):
            sock.bind((HOST,0))
            sock.setblocking(False)
        local.connect(udp.getsockname())
        dev = SimpleNamespace(port=udp.getsockname()[1], approved=False, ready=False,
                              received=b'', closed=0, blocks=[], eof_lane=None)
        cam = Camera(raw,dev,verbose,data=expected)
        cam.local_socket = local
        # Allow the ARM sender to hit its own 480 s limit on a large file.
        cam.deadline_seconds = 490 if size > 2*1024*1024 else 90
        started = time.monotonic()
        dev.task = asyncio.create_task(serve(udp,dev,scenario,advertised,mode,expected))
        try:
            async with asyncio.timeout(cam.deadline_seconds+5):
                await cam.exercise(scenario)
                await dev.task
        except BaseException:
            print('FAIL',cam.display(2),cam.display(9),'wire',sent,flush=True)
            raise
        finally:
            dev.task.cancel()
            await asyncio.gather(dev.task,return_exceptions=True)
            for writer in cam.writers.values():
                writer.close()
            await asyncio.gather(*(w.wait_closed() for w in cam.writers.values()),
                                 return_exceptions=True)
        assert not active and not cam.writers and not cam.streams and not cam.udp
        assert not cam.pending and not cam.heap_size
        assert not cam.fs.handles and cam.fs.opened == cam.fs.closed
        assert count == len(sent) == dev.closed and dev.wire == sent
        assert sum(sent) == cam.tcp_bytes
        if stress:
            assert len(injected) == sum(bool(n) for n in sent)
        if scenario == 'reject':
            assert not any(sent) and not dev.received and not dev.blocks
        else:
            assert dev.received == expected
            expected_used = min(count,len(dev.blocks)+1) if mode == 2 else 1
            assert [i for i,n in enumerate(sent) if n] == list(range(expected_used))
            if size == DEFAULT_SIZE:
                assert len(dev.blocks) > 4 and dev.blocks[-1] < dev.blocks[0]
        print('PASS',scenario,'blocks',len(dev.blocks),'tail',dev.blocks[-1:],
              'EOF lane',dev.eof_lane,'wire',sent,'FS bytes',cam.fs.bytes_read,
              'retries',len(injected),'elapsed s',round(time.monotonic()-started,3),flush=True)


async def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--plugin',type=Path,default=m.f.ROOT/'mods'/'lumishr.s5p')
    parser.add_argument('--advertised',type=int,choices=range(1,9),action='append')
    parser.add_argument('--mode',type=int,choices=(1,2),action='append')
    parser.add_argument('--scenario',choices=SCENARIOS,action='append')
    parser.add_argument('--size',type=int,action='append')
    parser.add_argument('--verbose',action='store_true')
    parser.add_argument('--stress',action='store_true',
                        help='partial TCP writes and one retry per used lane')
    args = parser.parse_args()
    raw = args.plugin.read_bytes()
    print('ARM SHA256',hashlib.sha256(raw).hexdigest(),flush=True)
    total = 0
    for size in args.size or [DEFAULT_SIZE]:
        for advertised in args.advertised or [8,1]:
            for mode in args.mode or [2,1]:
                for scenario in args.scenario or SCENARIOS:
                    await check(raw,advertised,mode,scenario,size,args.verbose,args.stress)
                    total += 1
    print('PASS',total,'photo transfers on IPv4 loopback')


if __name__ == '__main__':
    asyncio.run(main())
