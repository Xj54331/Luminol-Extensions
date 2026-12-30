# SPDX-License-Identifier: GPL-3.0-only
"""Failure paths of the ARM photo sender. All FS and network services in RAM."""
import argparse
import asyncio
import hashlib
from pathlib import Path
import struct
from types import SimpleNamespace

import arm_channel as ch
from arm_photo import Camera, FOLDER, NAME, PATH, entry, f, sample

CASES = {
    'nomem': 'lshr.nomem',
    'timestamp_pending': 'lshr.moved',
    'missing': 'lshr.fileread',
    'size_error': 'lshr.sizebad',
    'size64': 'lshr.sizebad',
    'read_zero': 'lshr.fileread',
    'bad_header': 'lshr.badjpg',
    'short_read': 'lshr.fileread',
    'changed_at_eof': 'lshr.sizebad',
    'cancel': 'lshr.stop',
    'menu_exit': 'lshr.stop',
    'tcp_close': 'H69 lshr.chlost',
    'udp_close': 'lshr.fail',
    'unload': None,
    'power_off': None,
}
BEFORE_DATA = {'nomem','timestamp_pending','missing','size_error','size64','read_zero','bad_header'}


class FaultCamera(Camera):
    # The channel harness substitutes only transport. The ARM code still
    # processes the discovery, approval and encrypted stream negotiation.
    tick = ch.Channel.tick
    signal = ch.Channel.signal
    read = ch.Channel.read
    write = ch.Channel.write

    def __init__(self, raw, case):
        self.case = case
        self.sn = self.una = self.stat_calls = 0
        self.shutdown = False
        self.shutdown_fs = []
        super().__init__(raw,SimpleNamespace(port=ch.UDP,approved=False),data=sample(38017))
        if case == 'nomem':
            self.heap_enabled = False
        if case == 'bad_header':
            self.fs.files[PATH] = b'GIF8' + self.data[4:]

    def service(self, u, pc, size, user):
        hook = self.hooks.get(pc)
        if self.shutdown and hook and hook[0] == 'FS3 ':
            self.shutdown_fs.append(hook[1])
        super().service(u,pc,size,user)

    def dispatch(self, name, off, a, b, c, d):
        if name == 'FS3 ':
            assert self.peer.approved
            if off == 16 and self.case == 'missing':
                assert self.string(a) == PATH and b == 0
                return -5
            if off == 56:
                self.stat_calls += 1
                if self.case == 'size_error':
                    return -5
                if self.case == 'size64' or (self.case == 'changed_at_eof' and self.stat_calls == 2):
                    # Same low 32 bits, different 64-bit length.
                    self.u.mem_write(b,struct.pack('<Q',len(self.data)+(1 << 32)))
                    return 0
            if off == 20:
                if self.case == 'read_zero':
                    return 0
                if self.case == 'short_read' and self.fs.reads == 1:
                    assert c > 1
                    c -= 1
        if name == 'NET3':
            if off == 28:
                assert (a,b) == (ch.PHONE,ch.TCP) and not self.streams
                self.streams[8] = (c,d)
                return 8
            if off == 32:
                assert self.peer.approved and a in self.streams and c > 0
                self.tcp_bytes += c
                return c
            if off == 36:
                self.streams.pop(a)
                return 0
        return super().dispatch(name,off,a,b,c,d)

    async def begin_photo(self):
        self.call(self.offset(11,48),self.offset(11,40),0)
        await self.scan()
        await self.invite()
        self.confirm(1)
        self.tick()
        await self.flush()  # Echo and discovery are both synthesized in RAM.
        self.tick(250)
        self.tick()
        assert self.queries == 2 and not self.fs.opened
        if self.case == 'nomem':
            assert not self.control_sends
            return
        assert self.display(9) == 'lshr.sync'
        receiver = ch.Receiver(self)
        await receiver.accept_service(b'ABCD', b'FS mock', lambda _: None)
        proxy = ch.Express(receiver)
        assert ch.fields(await proxy.read(5))[2] == ch.LOCAL
        proxy.channel = 7
        await proxy.write(6,ch.message((2,7),(3,0)))
        await proxy.post(ch.hello('count1'))
        self.signal(1)
        inbox = ch.Inbox(receiver)
        inbox.lane, inbox.serial = proxy, 1
        offer = await inbox.request(1)
        assert ch.manifest(offer)[:2] == (NAME,len(self.data))
        assert not self.fs.opened and not self.tcp_bytes
        if self.case == 'timestamp_pending':
            # The camera already confirmed this file and the phone is showing
            # the offer. Change only the FAT timestamp by a two-second tick.
            rows = self.fs.dirs[FOLDER]
            index = rows.index(entry(NAME,len(self.data)))
            rows[index] = entry(NAME,len(self.data),second=12)
        self.peer.approved = True
        await inbox.respond(2,offer,0)
        if self.case == 'timestamp_pending' and not self.udp:
            return
        await proxy.event(3)
        await proxy.post(ch.choice(4,ch.number(1,1),ch.number(2,1)))

    def deinit(self):
        # S5PluginDesc.on_deinit(ctx,reason). The SDK, not the plugin,
        # owns removal of registered network slots and scheduled callbacks.
        assert self.fs.opened == 1 and len(self.fs.handles) == 1
        assert self.heap_size and self.display(9) == 'lshr.bytes'
        self.shutdown = True
        power = self.case == 'power_off'
        self.call(self.rd(self.desc+24),f.CTX,int(power))
        if power:
            # Fast shutdown must not touch storage, including close().
            # The in-memory fd vanishes with the simulated power cycle.
            assert self.shutdown_fs == [], self.shutdown_fs
            assert self.fs.closed == 0 and len(self.fs.handles) == 1
        else:
            assert self.shutdown_fs == [32], self.shutdown_fs
            assert self.fs.closed == 1 and not self.fs.handles and not self.heap_size


async def check(raw, case):
    cam = FaultCamera(raw,case)
    await cam.begin_photo()
    expected = CASES[case]
    if case not in BEFORE_DATA:
        assert cam.fs.handles and cam.fs.reads == 1 and cam.tcp_bytes
        assert cam.display(2) == 'lshr.running' and cam.display(17) != '100%'
        first = cam.tcp_bytes
        if expected is None:
            cam.deinit()
            assert cam.tcp_bytes == first
            print('PASS',case,'FS3 calls during deinit',cam.shutdown_fs,flush=True)
            return
        if case == 'cancel':
            cam.action(15)
        if case == 'menu_exit':
            cam.visible = False
        if case == 'tcp_close':
            cam.signal(3)  # SDK releases a failed TCP slot before notifying.
        if case == 'udp_close':
            uid,(callback,ctx,_) = cam.udp.popitem()
            cam.call(callback,ctx,uid,3,0,0,0,0)
        for _ in range(12):
            if not cam.udp:
                break
            cam.tick()
            assert cam.display(2) != 'lshr.done' and cam.display(17) != '100%'
        if case == 'changed_at_eof':
            assert cam.stat_calls == 2 and cam.fs.bytes_read == len(cam.data)
        else:
            assert cam.tcp_bytes == first
    else:
        assert not cam.tcp_bytes, (case,cam.display(2),cam.fs.opened,cam.fs.bytes_read,cam.tcp_bytes)
    assert cam.display(2) == expected, (case,cam.display(2),cam.display(9))
    assert cam.display(17) != '100%' and not cam.fs.before_approval
    assert cam.fs.opened == int(case not in ('nomem','missing','timestamp_pending'))
    # Consume only final transport ACKs, never an invitation or completion.
    while cam.pending:
        kind,_,packet = cam.pending.popleft()
        assert kind == 'send' and ch.HEADER.unpack_from(packet)[1] == ch.ACK
    cam.released()
    print('PASS',case,expected,'fd',cam.fs.opened,cam.fs.closed,
          'read',cam.fs.bytes_read,'sent',cam.tcp_bytes,flush=True)


async def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--plugin',type=Path,default=f.ROOT/'mods'/'lumishr.s5p')
    parser.add_argument('--case',choices=CASES,action='append')
    args = parser.parse_args()
    raw = args.plugin.read_bytes()
    print('S5P3 SHA256',hashlib.sha256(raw).hexdigest(),flush=True)
    for case in args.case or CASES:
        await check(raw,case)


if __name__ == '__main__':
    asyncio.run(main())
