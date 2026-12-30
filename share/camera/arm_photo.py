# SPDX-License-Identifier: GPL-3.0-only
"""Read-only, in-memory FS3 for the S5 ARM photo sender.

Run this script for local selection and cancellation guards. arm_photo_peer.py
drives the same Camera.exercise with an IPv4 loopback receiver. Camera paths
are always dictionary keys, never passed to the host filesystem.
"""
import argparse
import asyncio
import hashlib
from pathlib import Path
import struct
import time
from types import SimpleNamespace

import arm_flow as f

DCIM = r'A:\DCIM'
FOLDER = DCIM + r'\100_PANA'
NAME = 'P1000123.JPG'
OLDER = 'P1000122.JPG'
PATH = FOLDER + '\\' + NAME
DIR_RETURN = f.API + 0x6fc
ENTRY = f.SCRATCH + 0x2000
R0, LR, PC, SP = f.UC_ARM_REG_R0, f.UC_ARM_REG_LR, f.UC_ARM_REG_PC, f.UC_ARM_REG_SP


def sample(size=12246):
    """Deterministic synthetic JPEG. Grow the fixture with JPEG COM segments."""
    path = f.ROOT/'SAMPLE.JPG'
    raw = path.read_bytes()
    assert hashlib.sha256(raw).hexdigest() == f.FIXTURE_SHA
    assert raw[:2] == b'\xff\xd8' and raw[-2:] == b'\xff\xd9'
    if size < 4:
        raise ValueError('A JPEG test payload needs at least SOI and EOI')
    if size < len(raw):
        return raw[:size-2] + raw[-2:]  # For short-file boundary tests only.
    extra = size-len(raw)
    padding = bytearray()
    while extra >= 4:
        length = min(65537, extra)
        padding += b'\xff\xfe' + struct.pack('>H', length-2)
        padding += (raw * ((length-4)//len(raw)+1))[:length-4]
        extra -= length
    return raw[:2] + bytes(padding) + b'\xff'*extra + raw[2:]


def entry(name, size=0, attr=0x20, second=10):
    """s5_fs_abi.h S5DirEntry in AAPCS layout, including uint64_t size."""
    return struct.pack('<64sQI6H', name.encode('ascii'), size, attr, 2026, 1, 2, 12, 0, second)


class Filesystem:
    def __init__(self, data):
        self.files = {PATH: data, FOLDER+'\\'+OLDER: sample()}
        self.dirs = {
            DCIM: [entry('MISC',attr=0x10), entry('100_PANA',attr=0x10)],
            FOLDER: [
                entry(OLDER, len(self.files[FOLDER+'\\'+OLDER]), second=2),
                entry('P1000124.RW2', 32768, second=14),
                entry(NAME, len(data)),
                entry('P1000125.JPG', 2048, attr=0x22, second=16),
                entry('P1000126.MP4', 60000, second=18),
            ],
        }
        self.handles = {}
        self.listed, self.paths = [], []
        self.opened = self.closed = self.bytes_read = self.before_approval = self.reads = 0
        self.iteration = None

    def enumerate(self, cam, begin):
        # Tail-call each real Thumb callback within the existing emu_start.
        # Nested emu_start or Camera.call would reset the caller's SP and LR.
        u = cam.u
        if begin:
            assert self.iteration is None, 'recursive FS call while directory lock held'
            path = cam.string(u.reg_read(R0)).rstrip('\\')
            self.listed.append(path)
            rows = self.dirs[path]
            self.iteration = SimpleNamespace(cb=u.reg_read(R0+1), ctx=u.reg_read(R0+2),
                                             lr=u.reg_read(LR), sp=u.reg_read(SP),
                                             rows=rows, count=0)
        it = self.iteration
        assert it is not None and it.sp == u.reg_read(SP)
        assert f.BASE <= it.cb < cam.limit and it.cb & 1
        if it.count == len(it.rows) or (not begin and not u.reg_read(R0)):
            self.iteration = None
            u.reg_write(R0, it.count)
            u.reg_write(LR, it.lr)
            u.reg_write(PC, it.lr)
            return
        u.mem_write(ENTRY, it.rows[it.count])
        it.count += 1
        u.reg_write(R0, ENTRY)
        u.reg_write(R0+1, it.ctx)
        u.reg_write(LR, DIR_RETURN | 1)
        u.reg_write(PC, it.cb)

    def dispatch(self, cam, off, a, b, c):
        assert self.iteration is None, 'file I/O while directory lock held'
        if off == 16:  # open(path, flags, out_fd)
            assert b == 0 and c, 'FS3 must be read-only'
            assert cam.peer.approved, 'file opened before phone approval'
            path = cam.string(a)
            if path not in self.files:
                assert path in (PATH, FOLDER+'\\'+OLDER), path
                return -5
            self.opened += 1
            self.paths.append(path)
            fd = 100 + self.opened
            self.handles[fd] = (self.files[path], 0)
            cam.wr(c, fd)
            return 0
        if off == 20:  # read(fd, dst, len)
            data, pos = self.handles[a]
            part = data[pos:pos+c]
            if part:
                cam.u.mem_write(b, part)
            self.handles[a] = data, pos+len(part)
            self.reads += 1
            self.bytes_read += len(part)
            if not getattr(cam.peer,'approved',False):
                self.before_approval += len(part)
            return len(part)
        if off == 32:  # close(fd)
            del self.handles[a]
            self.closed += 1
            return 0
        if off == 56:  # size64(fd, out_size)
            cam.u.mem_write(b, struct.pack('<Q',len(self.handles[a][0])))
            return 0
        raise AssertionError(f'Unexpected FS3 operation at {off}')


class Camera(f.Camera):
    def __init__(self, raw, remote, verbose=False, *, data=None, fs=True):
        self.data = sample() if data is None else data
        self.fs = Filesystem(self.data) if fs else None
        self.messages = []
        super().__init__(raw,remote,verbose)
        self.start = time.monotonic()
        if self.fs:
            assert not self.fs.listed and not self.fs.opened

    def service(self, u, pc, size, user):
        if self.fs and (pc == DIR_RETURN or self.hooks.get(pc) == ('FS3 ',36)):
            self.fs.enumerate(self, pc != DIR_RETURN)
            return
        super().service(u,pc,size,user)

    def dispatch(self, name, off, a, b, c, d):
        if name == 'FS3 ':
            return self.fs.dispatch(self,off,a,b,c)
        if name == 'UI3 ' and off == 72:
            assert self.rd(a+16) & 255 == 0, 'popup defaults to sending'
            self.messages.append(self.string(self.rd(a+4)))
        if name == 'NET3' and off == 32:
            assert self.peer.approved, 'payload before approval'
        return super().dispatch(name,off,a,b,c,d)

    def get_index(self):
        return self.call(self.offset(14,44),self.offset(14,40))

    def select(self, index):
        self.call(self.offset(14,48),self.offset(14,40),index)
        assert self.get_index() == index

    async def scan(self):
        assert {13,14,15}.issubset(self.items), self.items.keys()
        self.action(13)
        for _ in range(100):
            if self.fs.listed and NAME in self.display(14):
                break
            await self.step()
        assert self.fs.listed == [DCIM,FOLDER], self.fs.listed
        assert self.fs.iteration is None and not self.fs.opened
        assert self.display(2) == 'lshr.listed', self.display(2)
        assert self.get_index() == 1 and self.display(14) == '1/2 '+NAME, self.display(14)
        assert not self.udp and not self.pending and not self.queries

    async def invite(self):
        self.call(self.offset(4,48),self.offset(4,40),2)
        assert self.display(4) == '.2'
        self.action(1)
        for _ in range(100):
            await self.step()
            if self.status[-1] == 'lshr.found':
                break
        assert self.status[-1] == 'lshr.found' and self.queries == 1
        assert not self.fs.opened and not self.control_sends
        self.action(15)
        assert self.dialog and not self.control_sends and not self.udp, self.display(2)
        assert self.messages[-1] == f'A/100_PANA/{NAME}\n{(len(self.data)+1023)//1024} KiB\n192.168.54.2', self.messages

    def confirm(self, button):
        cb,ctx = self.dialog
        self.dialog = None
        self.call(cb,ctx,button & 0xffffffff)

    def released(self):
        assert not self.udp and not self.pending and not self.streams and not self.writers
        assert not self.heap_size and not self.dialog
        if self.fs:
            assert self.fs.iteration is None and not self.fs.handles
            assert self.fs.opened == self.fs.closed

    async def exercise(self, scenario):
        await self.scan()
        await self.invite()
        if scenario in ('cancel','back'):
            self.confirm(0 if scenario == 'cancel' else -1)
            self.start -= 6
            await self.step()
            assert self.queries == 1 and not self.control_sends and not self.tcp_bytes
            assert not self.fs.opened and self.display(2) == 'lshr.stop'
            self.released()
            return
        expect = {'accept':'lshr.done','reject':'lshr.deny','no_receipt':'lshr.nack'}[scenario]
        self.confirm(1)
        while time.monotonic()-self.start < getattr(self,'deadline_seconds',90):
            await self.step()
            if self.status[-1] == expect:
                break
            if self.peer.task.done():
                self.peer.task.result()
            if not self.udp and not self.streams:
                break
        assert self.status[-1] == expect, (scenario,self.status,self.display(9))
        await asyncio.wait_for(self.peer.task, 2)
        assert self.queries == 2 and self.control_sends
        assert not self.fs.before_approval
        assert all(path == PATH for path in self.fs.paths), self.fs.paths
        if scenario == 'reject':
            assert self.tcp_bytes == 0 and not self.peer.received and not self.fs.opened
        else:
            assert self.peer.received == self.data and self.tcp_bytes > len(self.data)
            assert self.fs.bytes_read >= len(self.data)
        self.released()
        if self.verbose:
            print('FS3 opens/closes', self.fs.opened, self.fs.closed,
                  'reads/bytes/pre-approval',self.fs.reads,self.fs.bytes_read,
                  self.fs.before_approval,flush=True)


async def guards(raw,verbose):
    def make(**kwargs):
        return Camera(raw, SimpleNamespace(port=44440, approved=False), verbose, **kwargs)
    cam = make()
    cam.action(15)
    assert cam.display(2) == 'lshr.nopick' and not cam.fs.listed
    await cam.scan()
    cam.select(2)
    assert OLDER in cam.display(14), cam.display(14)
    cam.select(1)
    assert NAME in cam.display(14)
    for invalid in [0,3,0xffffffff]:
        cam.call(cam.offset(14,48),cam.offset(14,40),invalid)
        assert cam.get_index() == 1
    cam.call(cam.offset(16,48),cam.offset(16,40),2)
    cam.action(15)
    assert cam.display(2) == 'lshr.nopick' and not cam.fs.opened
    cam.released()
    print('PASS DCIM enumeration, date ordering, filtering, selection and card change')
    for action in ('cancel','back'):
        cam = make()
        await cam.exercise(action)
        print('PASS',action,'without payload or control requests')
    for change, expected in [('hidden','stop'), ('expired','expired'), ('removed','moved'),
                             ('resized','moved'), ('timestamp','moved'), ('cancel_pending','stop')]:
        cam = make()
        await cam.scan()
        await cam.invite()
        cb,ctx = cam.dialog
        if change == 'hidden':
            cam.visible = False
        if change == 'expired':
            cam.now += 50001
        if change == 'removed':
            cam.fs.dirs[FOLDER].pop(2)
        if change in ('resized','timestamp'):
            cam.fs.dirs[FOLDER][2] = entry(NAME,len(cam.data)+int(change=='resized'),
                                            second=12 if change=='timestamp' else 10)
        cam.confirm(1)
        if change == 'cancel_pending':
            assert cam.udp and not cam.control_sends
            cam.action(15)
            await cam.step()
        assert cam.display(2) == 'lshr.'+expected, (change,cam.display(2))
        cam.call(cb,ctx,1)  # Late duplicate callbacks must not start a session.
        assert cam.display(2) == 'lshr.'+expected
        assert not cam.fs.opened and not cam.tcp_bytes and not cam.control_sends
        cam.released()
        print('PASS',change,'without file access')
    cam = make(fs=False)
    cam.action(13)
    await cam.step()
    assert cam.display(2) == 'lshr.nofs'
    cam.action(15)
    await cam.step()
    cam.released()
    assert not cam.queries and not cam.tcp_bytes and not cam.control_sends
    print('PASS missing FS3, transfer blocked')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--plugin',type=Path,default=f.ROOT/'mods'/'lumishr.s5p')
    parser.add_argument('--verbose',action='store_true')
    args = parser.parse_args()
    asyncio.run(guards(args.plugin.read_bytes(),args.verbose))
