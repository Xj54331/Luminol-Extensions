# SPDX-License-Identifier: GPL-3.0-only
"""Test actual packaged Lab callbacks in ARM memory. No sockets or hardware.

Run python -B test_lab_arm.py [--plugin mods/lumixlab.s5p]. Requires
arm_flow's Python dependencies, Pillow and zxing-cpp. Simulated bodies are
synthetic. No SSID, PSK, QR or body identifiers are logged or saved.
"""
import argparse
import hashlib
import struct
import sys
import zlib
from pathlib import Path

import arm_flow as f
from PIL import Image

import zxingcpp

HEAP = 0x600000
TIME, BODY = 0x08ab6394, 0x062e0000
NAME_BUF = f.SCRATCH + 0x100
QR_X, QR_Y = 80, 72


class Lab(f.Camera):
    def __init__(self, raw, body=0):
        self.items, self.tables, self.hooks, self.published = {}, {}, {}, {}
        self.visible = self.ready = self.http = self.heap = False
        self.netref = 0
        self.requests = []
        self.now = 1000
        self.timer = self.canvas = None
        self.u = u = f.Uc(f.UC_ARCH_ARM, f.UC_MODE_THUMB)
        u.reg_write(f.UC_ARM_REG_C1_C0_2, 0xf00000)
        u.reg_write(f.UC_ARM_REG_FPEXC, 0x40000000)
        magic, abi, entry, size, bss, count, crc, flags = struct.unpack_from('<8I', raw)
        assert magic == 0x33503553 and abi == 3 and entry & 1 and entry < size and not flags
        assert zlib.crc32(raw[32:]) == crc and len(raw) == 32 + size + 4 * count
        assert 0 < size + bss <= 0x80000 and count <= 4096
        self.limit = f.BASE + size
        image = bytearray(raw[32:32 + size])
        for off, in struct.iter_unpack('<I', raw[32 + size:]):
            assert not off % 4 and off + 4 <= size
            value, = struct.unpack_from('<I', image, off)
            assert value <= size + bss
            struct.pack_into('<I', image, off, f.BASE + value)
        for addr, length in ((f.BASE, (size + bss + 4095) & ~4095), (f.CTX, 0x8000),
                             (f.STACK, 65536), (f.SHM, 4096), (0x07f00000, 0x100000),
                             (TIME & ~4095, 4096), (BODY, 4096), (HEAP, 0x400000)):
            u.mem_map(addr, length)
        u.mem_write(f.BASE, bytes(image))
        u.mem_write(f.SHM, struct.pack('<II', 0x544e3553, 2))
        u.mem_write(BODY, bytes([body]) * 128)
        self.wr(TIME, self.now)
        services = ('UI3 ', 'SYS3', 'NET3', 'SCH3', 'HEP3', 'HOK3')
        for i, name in enumerate(services):
            table = f.TABLES + 256 * i
            self.tables[int.from_bytes(name.encode(), 'little')] = table
            self.wr(table, 2 if name in ('UI3 ', 'SYS3') else 1)
            self.wr(table + 4, 256)
            for off in range(8, 256, 4):
                pc = f.API + 256 * (i + 1) + off
                self.wr(table + off, pc | 1)
                self.hooks[pc] = name, off
        u.hook_add(f.UC_HOOK_CODE, self.service, begin=f.API, end=f.API + 256 * (len(services) + 1))
        self.wr(f.CTX, 3)
        self.wr(f.CTX + 16, f.API | 1)
        self.wr(f.CTX + 20, f.API + 5)
        desc = self.call(f.BASE + entry)
        assert self.rd(desc) == 0x33443553 and self.call(self.rd(desc + 16), f.CTX) == 0
        assert {1, 2, 3, 5, 6, 7, 8}.issubset(self.items)
        assert self.timer and not self.requests and not self.netref
        self.wifi, self.qr = (self.published[s] for s in (b'LSW1', b'LSQ1'))
        for base in (self.wifi, self.qr):
            assert self.rd(base) == 1 and self.rd(base + 4) == 16

    def service(self, u, pc, size, ctx):
        a, b, c = (u.reg_read(f.UC_ARM_REG_R0 + i) for i in range(3))
        if pc == f.API:
            result = self.tables.get(a, 0)
        elif pc == f.API + 4:
            assert b == 1
            self.published[a.to_bytes(4, 'little')] = c
            result = 0
        else:
            return super().service(u, pc, size, ctx)
        u.reg_write(f.UC_ARM_REG_R0, result)
        u.reg_write(f.UC_ARM_REG_PC, u.reg_read(f.UC_ARM_REG_LR))

    def dispatch(self, name, off, a, b, c, d):
        if name == 'SCH3' and off == 8:
            self.timer = b, c
            return 11
        if name == 'SYS3' and off in (28, 32, 44, 48):
            return 0
        if name == 'NET3':
            if off == 8:
                self.netref += 1 if a else -1
                assert self.netref in (0, 1) or (self.netref == 2 and self.http)
                return 0
            if off == 12:
                return self.netref
            if off == 16:
                self.u.mem_write(a, struct.pack('<BBBBI8x16s', self.netref, self.netref,
                    self.ready, 0, f.AP if self.ready else 0, b'ap0' if self.ready else b''))
                return 0
            if off == 20:
                assert self.heap and not self.http and a == 443
                self.http = True
                return 7
            if off == 24:
                assert self.http and a == 7
                self.http = False
                return 0
            if off == 84:
                assert self.netref
                self.requests.append(bytes(self.u.mem_read(a, 104)))
                return 0
        if name == 'HEP3':
            if off == 8:
                assert not self.heap and a < 0x400000
                self.heap = True
                return HEAP
            if off == 12:
                assert self.heap and a == HEAP
                self.heap = False
                return 0
        if name == 'UI3 ' and off == 12:
            sp = self.u.reg_read(f.UC_ARM_REG_SP)
            rgba = self.rd(sp + 4)
            assert self.canvas and self.rd(sp) == 0 and rgba in (0xffffffff, 0xff)
            x, y = a - QR_X, b - QR_Y
            assert 0 <= x < x + c <= 222 and 0 <= y < y + d <= 222
            self.canvas.paste(255 if rgba == 0xffffffff else 0, (x, y, x + c, y + d))
            return 0
        if name in ('SYS3', 'UI3 '):
            return super().dispatch(name, off, a, b, c, d)
        raise AssertionError((name, off))

    def tick(self):
        self.now += 500
        self.wr(TIME, self.now)
        self.call(*self.timer, self.now)

    def show(self, value=1):
        return self.call(self.rd(self.qr + 8), value)

    def start(self):
        return self.call(self.rd(self.wifi + 8))

    def toggle(self, item, value):
        self.call(self.offset(item, 48), self.offset(item, 40), value)

    def public(self, expected=None):
        self.u.mem_write(NAME_BUF, b'?' * 16)
        rc = self.call(self.rd(self.wifi + 12), NAME_BUF, 14)
        data = bytes(self.u.mem_read(NAME_BUF, 16))
        assert data[14:] == b'??'
        if expected is None:
            assert rc and data[0] == 0
        else:
            assert not rc and data[:14] == expected + b'\0'

    def check(self, channel, profile=True):
        req = self.requests[-1]
        assert req[0] == 1 and req[1] == channel
        assert int.from_bytes(req[2:4], 'little') == int(profile)
        name, psk = (part.split(b'\0')[0] for part in (req[8:40], req[40:104]))
        assert name.startswith(b'SHARE-S5-' if profile else b'LUMIX-S5-')
        assert len(name) == 13 and len(psk) == 8 and psk.isdigit()
        assert self.display(8).encode() == name + b' / ' + psk
        self.ready = True
        self.wr(f.SHM + 276, 1)
        self.tick()
        self.public()
        assert self.show()
        self.u.mem_write(f.SHM + 272, bytes([5 if channel == 36 else 2, channel, 20,
                                            1 if profile else 2, 2]))
        self.tick()
        self.public()
        assert self.show()
        self.tick()
        self.public(name)
        assert ('WPA2/3' if not profile else 'WPA2') in self.display(3)
        assert not self.show()
        self.canvas = Image.new('L', (222, 222), 127)
        self.call(self.rd(self.qr + 12), QR_X, QR_Y)
        qr = zxingcpp.read_barcode(self.canvas)
        assert qr and qr.bytes == b'WIFI:T:WPA;S:' + name + b';P:' + psk + b';;'
        self.canvas = None
        assert not self.show(0)
        return req

    def off(self):
        self.toggle(6, 0)
        assert self.requests[-1][0] == 0 and not self.http and not self.heap
        assert not self.netref and self.show()
        self.public()
        self.ready = False
        self.wr(f.SHM + 276, 0)


def run(raw):
    fixtures = []
    for body in (0, 0, 37):
        c = Lab(raw, body)
        ordinary = c.display(8)
        assert ordinary.startswith('LUMIX-S5-')
        c.public()
        assert c.start() == 2 and len(c.requests) == 1
        assert not c.http and not c.show(0)
        c.toggle(6, 1)
        c.toggle(7, 1)
        c.toggle(2, 1)
        assert len(c.requests) == 1 and not c.http
        req = c.check(36)
        assert c.start() == 3 and len(c.requests) == 1
        c.toggle(7, 0)
        c.toggle(7, 0)
        assert len(c.requests) == 2 and not c.http
        assert c.check(6)[2:] == req[2:]
        c.off()
        assert c.display(8) == ordinary
        c.toggle(6, 1)
        assert c.http and len(c.requests) == 4
        normal = c.check(6, profile=False)
        assert normal[17:] == req[17:]
        assert c.start() == 3 and len(c.requests) == 4
        c.off()
        fixtures.append(req)
    assert fixtures[0] == fixtures[1] and fixtures[0] != fixtures[2]
    foreign = Lab(raw)
    foreign.netref, foreign.ready = 1, True
    assert foreign.start() == 3 and not foreign.requests
    foreign.public()
    assert foreign.show()
    print('PASS ARM Lab cold starts, repeat, same synthetic body across reboots, different body')
    print('PASS menu, LSW1, QR decode, WPA2 profile, both bands, regular Lab restore and reuse')
    print('PASS no control, public name or QR for foreign AP. sha256=' + hashlib.sha256(raw).hexdigest())


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--plugin', type=Path, default=f.ROOT / 'mods/lumixlab.s5p')
    run(parser.parse_args().plugin.read_bytes())
