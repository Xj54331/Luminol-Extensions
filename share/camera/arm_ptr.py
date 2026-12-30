# SPDX-License-Identifier: GPL-3.0-only
"""Exercise per-phone PTR follow-ups on an ARM package. No real network or SD."""
import argparse
import asyncio
import hashlib
import struct
from pathlib import Path

from arm_panel import Camera, advertisement, f

SERVICE = b'\x0a_lyra-mdns\x04_udp\x05local\0'
HEADER = struct.pack('!6H', 0, 0x8400, 0, 1, 0, 0)


def ip(suffix):
    return (f.AP & 0xffffff) | (suffix << 24)


def instance(suffix):
    return 0x12345000 + suffix


def name(suffix):
    return b'\x08' + f'{instance(suffix):08x}'.encode('ascii')


def ptr(suffix, ttl=120):
    # Compress the target's service name against the owner at DNS offset 12.
    target = name(suffix) + b'\xc0\x0c'
    return HEADER + SERVICE + struct.pack('!HHIH', 12, 1, ttl, len(target)) + target


class PtrCamera(Camera):
    def __init__(self, raw):
        super().__init__(raw)
        self.auto_reply = False
        self.followups = []

    def dispatch(self, svc, off, a, b, c, d):
        if svc == 'NET3' and off == 48 and c == 5353 and b != f.AP:
            n = self.rd(self.u.reg_read(f.UC_ARM_REG_SP))
            assert a in self.udp and 12 < n <= 4088
            req = bytes(self.u.mem_read(d, n))
            if req[12:].startswith(b'\x08'):
                suffix = b >> 24
                assert ip(suffix) == b and 2 <= suffix <= 254
                assert req == (struct.pack('!6H', 0, 0, 1, 0, 0, 0)
                               + name(suffix) + SERVICE + struct.pack('!HH', 16, 0x8001))
                self.followups.append(suffix)
                return n
        return super().dispatch(svc, off, a, b, c, d)


async def check(raw):
    cam = PtrCamera(raw)
    assert await cam.press('fn2') == 2
    for _ in range(10):
        if cam.multicasts:
            break
        cam.tick(80)
        await cam.step()
    assert cam.multicasts and len(cam.udp) == 1
    uid, = cam.udp
    # Invalid and withdrawn PTR records must not elicit TXT or charge the limit.
    for suffix in (0, 1, 255):
        cam.deliver(uid, ip(suffix), 5353, ptr(suffix))
    cam.deliver(uid, ip(6), 5353, ptr(6, 0))
    cam.deliver(uid, ip(6), 5353, ptr(6)[:-1])
    assert not cam.followups, cam.followups
    # Neither phone sends a TXT until individually asked. Duplicates count once.
    for suffix in (2, 2, 21, 2, 21):
        cam.deliver(uid, ip(suffix), 5353, ptr(suffix))
    assert cam.followups == [2, 21], cam.followups
    for suffix in reversed(cam.followups):
        packet = advertisement(44440 + suffix, f'Phone-{suffix}', instance(suffix))
        cam.deliver(uid, ip(suffix), 5353, packet)
    cam.tick()
    cam.draw()
    assert all(s in cam.texts for s in ('Phone-2', 'Phone-21', '.2', '.21')), cam.texts
    print('PASS two PTR-only phones, duplicate suppression, reversed TXT arrivals')
    eight = [2, 21, 6, 30, 31, 64, 128, 254]
    for suffix in eight + [3, 4, 5, 254, 21, 2]:
        cam.deliver(uid, ip(suffix), 5353, ptr(suffix))
    assert cam.followups == eight, cam.followups
    # Same round, subsequent multicast does not refresh the eight-query cap.
    cam.tick(3200)
    await cam.step()
    assert cam.multicasts >= 2
    cam.deliver(uid, ip(4), 5353, ptr(4))
    assert cam.followups == eight, cam.followups
    cam.tick(6200)
    await cam.step()
    cam.tick(300)
    await cam.step()
    assert len(cam.udp) == 1 and cam.multicasts >= 3
    uid, = cam.udp
    cam.deliver(uid, ip(4), 5353, ptr(4))
    assert cam.followups == eight + [4], cam.followups
    assert await cam.press('back') == 2
    cam.tick()
    await cam.step()
    assert not cam.hud_visible and not cam.control_sends and not cam.tcp_bytes
    assert not cam.fs.listed and not cam.fs.opened
    cam.released()
    print('PASS 8-source cap, new round reset, no invitation or SD access')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--plugin', type=Path, default=f.ROOT/'mods/lumishr.s5p')
    raw = parser.parse_args().plugin.read_bytes()
    print('ARM SHA256', hashlib.sha256(raw).hexdigest())
    asyncio.run(check(raw))
