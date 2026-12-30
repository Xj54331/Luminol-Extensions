# SPDX-License-Identifier: GPL-3.0-only
"""Replay synthetic reply headers on the actual ARM plugin. IPv4 loopback only."""
import argparse
import asyncio
import hashlib
from pathlib import Path
import socket
import time
from unittest.mock import patch

import arm_flow as f
from lyra_control import Control, envelope, fields, message, unpack

BASE_SHA = 'd751246f1aa694c87220487e9e4e90860b9e7cc0c161ccc59364633d80f750d6'
# Expected stage on the unmodified 0.4 binary and the candidate. None means delivered.
CASES = {
    'normal': (None, None),
    'wide': ('mode', None),
    'full_address': ('mode', None),
    'opaque': ('mode', None),
    'dupe_sync': ('mode', None),
    'wrong_address': ('mode','mode'),
    'changed_route': ('key','key'),
    'dupe_sync_twice': ('mode','mode'),
    'closed': ('mode','mode'),
    'bad_kind': ('mode','mode'),
    'missing_mode': ('mode','mode'),
    'invalid_body': ('mode','mode'),
    'huge_route': ('mode','mode'),
    'absent': (None, None),
    'omit_key': ('key', None),
    'changed_peer': ('key', 'key'),
    'private_mode': ('mode', 'mode'),
    'zero_peer': ('mode', 'mode'),
    'bad_protection': ('mode', 'mode'),
}


ERROR_CODES = {
    'wrong_address':'H22', 'changed_route':'H23', 'dupe_sync_twice':'H11',
    'closed':'H27', 'bad_kind':'H28', 'missing_mode':'H30', 'invalid_body':'H29',
    'huge_route':'H23','changed_peer':'H21', 'private_mode':'H31',
    'zero_peer':'H20','bad_protection':'H24',
}

def adapt(data, case):
    if data[0] != 17:
        return data
    family, h = unpack(data)
    kind = None if h.get(4) else fields(h[5])[1]
    if case == 'full_address': h[2] = 0x170002
    if case == 'wrong_address': h[2] = 2
    if case == 'opaque': h[3] = b'opaque labels'
    if case == 'huge_route': h[3] = bytes(65)
    if case == 'changed_route' and kind == 6: h[3] += 1
    if case == 'closed': h[5] = message((1,4),(5,message((1,9))))
    if case == 'bad_kind': h[5] = message((1,6))
    if case == 'missing_mode': h[5] = message((1,5),(6,message((1,10000))))
    if case == 'invalid_body': h[5] = message((1,5),(6,48))
    if case == 'wide':
        h[3] = (1 << 52) + 0x170002
    if case == 'absent' or (case == 'omit_key' and kind == 6):
        h.pop(3)
    if case == 'changed_peer' and kind == 6:
        h[1] += 1
    if case == 'private_mode' and kind == 5:
        h[5] = message((1, 5), (6, message((1, 10000), (2, 0), (5, b''))))
    if case == 'zero_peer' and kind == 5:
        h[1] = 0
    if case == 'bad_protection' and kind == 5:
        h[4] = 1
    return envelope(family, message(*h.items()))


async def check(raw, case, old):
    expected = CASES[case][int(not old)]
    write = Control.write
    async def reply(self, data):
        await write(self, adapt(data, case))
        if data[0]==9 and case.startswith('dupe_sync'):
            await write(self,data)
            if case.endswith('twice'): await write(self,data)
    with patch.object(Control, 'write', reply):
        if expected is None:
            await f.run(raw, 'accept', False)
            return
        async with f.peer() as dev, asyncio.timeout(6):
            cam = f.Camera(raw, dev)
            with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as sock:
                sock.bind((f.HOST, 0))
                sock.connect((f.HOST, dev.port))
                sock.setblocking(False)
                cam.local_socket = sock
                cam.start = time.monotonic()
                cam.action(1)
                while cam.display(2) != 'lshr.found':
                    await cam.step()
                cam.action(8)
                if cam.dialog:
                    cb, ctx = cam.dialog
                    cam.dialog = None
                    cam.call(cb, ctx, 1)
                while cam.udp:
                    await cam.step()
                    assert not cam.streams and not cam.tcp_bytes
                status, stage = cam.display(2), cam.display(9)
                print(f'{status} / {stage}, TCP={cam.tcp_bytes}', flush=True)
                assert stage == 'lshr.' + expected, (case, status, stage)
                if old:
                    assert status == 'lshr.protocol'
                else:
                    assert status.split()[0]==ERROR_CODES[case],(case,status)
                    cam.action(8)
                    assert cam.display(2)=='lshr.first'
                assert status not in ('lshr.done','lshr.deadline','lshr.running')
                assert not cam.heap_size and not cam.tcp_bytes and not dev.received


async def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--old', type=Path, metavar='S5P', help='test 0.4 baseline')
    p.add_argument('--new', type=Path, metavar='S5P', help='test candidate')
    p.add_argument('--case', choices=CASES, action='append')
    args = p.parse_args()
    if not args.old and not args.new:
        args.new = f.ROOT / 'mods/lumishr.s5p'
    for old, path in ((True, args.old), (False, args.new)):
        if not path:
            continue
        raw = path.read_bytes()
        sha = hashlib.sha256(raw).hexdigest()
        print('baseline' if old else 'candidate', sha, flush=True)
        if old:
            assert sha == BASE_SHA
        for case in args.case or CASES:
            print(case, end=': ', flush=True)
            await check(raw, case, old)
        print('PASS ARM reply header matrix', flush=True)


if __name__ == '__main__':
    asyncio.run(main())
