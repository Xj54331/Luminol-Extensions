# SPDX-License-Identifier: GPL-3.0-only
"""Run the ARM FN2 panel against a mock Lab service. No real radio, SD or network."""
import argparse
import asyncio
import hashlib
import struct
from pathlib import Path

from arm_panel import Camera, f

LSW1 = int.from_bytes(b'LSW1', 'little')
STATUS = {
    'cold': bytes(32),
    'busy': struct.pack('<II8x16s', 0x01000101, 0, b''),
    'other': struct.pack('<II8x16s', 0x01010101, 0x0101a8c0, b'wlan0'),
    'ready': struct.pack('<II8x16s', 0x00010101, f.AP, b'ap0'),
}


class RadioCamera(Camera):
    def __init__(self, raw, *, status='cold', provider=True, answer=2):
        self.radio, self.answer = status, answer
        self.requests = self.lookups = 0
        super().__init__(raw)
        assert not self.requests and not self.lookups
        self.label = 'Phone'
        if provider:
            table, pc = f.TABLES + 0x800, f.API + 4
            assert pc not in self.hooks and table not in self.tables.values()
            self.tables[LSW1] = table
            self.u.mem_write(table, struct.pack('<III', 1, 12, pc | 1))
            self.hooks[pc] = ('LSW1', 8)

    def service(self, u, pc, size, data):
        if pc == f.API and u.reg_read(f.UC_ARM_REG_R0) == LSW1:
            self.lookups += 1
        super().service(u, pc, size, data)

    def dispatch(self, name, off, a, b, c, d):
        if name == 'LSW1':
            assert self.radio == 'cold' and off == 8
            self.requests += 1
            return self.answer
        if name == 'NET3':
            if off == 16:
                self.u.mem_write(a, STATUS[self.radio])
                return 0
            # No direct radio control or peer connection. DNS only after AP up.
            assert self.radio == 'ready' and off in (44, 48, 52, 56), (off, self.radio)
        return super().dispatch(name, off, a, b, c, d)

    async def advance(self, ms):
        self.tick(ms)
        await self.step()
        self.draw()

    async def start_panel(self):
        await self.advance(500)
        assert not self.requests and not self.lookups and not self.queries
        assert await self.press('fn2') == 2
        await self.advance(100)
        assert self.lookups == 1 and self.hud_visible

    async def exit_panel(self):
        assert await self.press('back') == 2
        await self.advance(100)
        assert not self.hud_visible and not self.control_sends and not self.tcp_bytes
        assert not self.fs.opened and not self.fs.listed
        self.released()


async def check(raw):
    cam = RadioCamera(raw)
    await cam.start_panel()
    assert cam.requests == 1 and '正在启动热点' in cam.texts, cam.texts
    for state in ('cold', 'busy', 'busy'):
        cam.radio = state
        await cam.advance(1200)
        assert not cam.udp and not cam.queries and cam.requests == 1
    cam.radio = 'ready'
    await cam.advance(100)
    await cam.advance(100)
    assert not cam.udp and not cam.queries and cam.requests == 1
    await cam.advance(1600)
    await cam.advance(100)
    assert cam.multicasts and cam.directed and 'Phone' in cam.texts, cam.texts
    await cam.exit_panel()
    assert cam.requests == 1
    print('PASS FN2 cold start: one deferred LSW1 request, no early UDP, automatic discovery after ap0 ready')

    for state, provider, answer, count in [
            ('cold', False, 2, 0), ('busy', True, 2, 0),
            ('other', True, 2, 0), ('cold', True, -7, 1)]:
        cam = RadioCamera(raw, status=state, provider=provider, answer=answer)
        await cam.start_panel()
        await cam.advance(26100)
        assert not cam.udp and not cam.queries and cam.requests == count
        assert any(x in cam.texts for x in ('请先在 LUMIX Lab 开热点', '需 Lab 独立热点', '系统忙，重试','热点启动超时')), cam.texts
        await cam.exit_panel()
        assert cam.requests == count
        print('PASS no takeover: state=%s provider=%s result=%d requests=%d' %
              (state, provider, answer, count))

    cam = RadioCamera(raw, status='ready')
    await cam.start_panel()
    assert not cam.requests and cam.multicasts and 'Phone' in cam.texts, cam.texts
    await cam.exit_panel()
    print('PASS reuse existing AP without calling LSW1 or changing radio')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--plugin', type=Path, default=f.ROOT/'mods/lumishr.s5p')
    raw = parser.parse_args().plugin.read_bytes()
    print('ARM SHA256', hashlib.sha256(raw).hexdigest())
    asyncio.run(check(raw))
