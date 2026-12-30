# SPDX-License-Identifier: GPL-3.0-only
"""Exercise authenticated service responses on S5 ARM over IPv4 loopback only."""
import argparse
import asyncio
import hashlib
from pathlib import Path
import socket
import time
from unittest.mock import patch

import arm_flow as f
from lyra_control import fields, message
from lyra_receiver import Receiver

BASE_SHA = '8f8f11a0763bd58e6cc582331ab4840b2c200935c74120ec3ec9b61d060d6175'
# Bytes prepended to the receiver's ordinary service reply. None means success.
CASES = {
    'code2': (message((1,2)), '2'),
    'zero': (message((1,0)), None),
    'omitted': (b'', None),
    'negative': (message((1,(1 << 64) - 1001)), '-1001'),
    'negative32': (message((1,(1 << 32) - 1001)), '-1001'),
    'min': (message((1,0x80000000)), '-2147483648'),
    'max': (message((1,0x7fffffff)), '2147483647'),
    'wrong_type': (message((1,b'2')), 'lshr.badcode'),
    'duplicate': (message((1,0), (1,2)), 'lshr.badcode'),
    'overflow': (message((1,1 << 32)), 'lshr.badcode'),
    'truncated': (b'\x08\x80', 'lshr.badcode'),
}


class NoDataCamera(f.Camera):
    """A refusal cannot even attempt to open a lane or write to TCP."""
    def dispatch(self, name, off, a, b, c, d):
        if name == 'NET3' and off in (28,32):
            raise AssertionError(f'unexpected TCP operation {off}')
        return super().dispatch(name, off, a, b, c, d)


async def refusal(raw, expected):
    async with f.peer() as dev, asyncio.timeout(10):
        cam = NoDataCamera(raw, dev)
        with socket.socket(socket.AF_INET,socket.SOCK_DGRAM) as sock:
            sock.bind((f.HOST,0))
            sock.connect((f.HOST,dev.port))
            sock.setblocking(False)
            cam.local_socket = sock
            cam.start = time.monotonic()
            cam.action(1)
            while cam.display(2) != 'lshr.found':
                await cam.step()
            cam.action(8)
            if cam.dialog:
                cb,ctx = cam.dialog
                cam.dialog = None
                cam.call(cb,ctx,1)
            while cam.udp:
                await cam.step()
                if dev.task.done():
                    dev.task.result()
            status,phase,detail = (cam.display(i) for i in (2,9,10))
            print(status,phase,detail,'TCP='+str(cam.tcp_bytes),flush=True)
            assert status == 'H42 lshr.noservice' and phase == 'lshr.service'
            assert detail == expected, (detail, expected)
            assert not cam.streams and not cam.writers and not cam.pending
            assert not cam.heap_size and not cam.tcp_bytes and not dev.received
            cam.call(cam.offset(4,48),cam.offset(4,40),3)
            assert cam.display(4) == '.3' and cam.display(10) == '--'
            cam.action(8)
            assert cam.display(2) == 'lshr.first' and not cam.udp


async def check(raw,case):
    prefix, expected = CASES[case]
    original = Receiver.reply
    intercepted = 0

    async def respond(self,kind,tag,payload):
        nonlocal intercepted
        if kind == 2:
            assert tag == 3 and self.cipher and 1 not in fields(payload)
            intercepted += 1
            # Truncation must be at the actual end. Keep the other fields intact.
            payload = payload + prefix if case == 'truncated' else prefix + payload
        return await original(self,kind,tag,payload)

    with patch.object(Receiver,'reply',respond):
        if expected is None:
            await f.run(raw,'accept',False)
        else:
            await refusal(raw,expected)
    assert intercepted == 1, (case,intercepted)


async def main():
    assert f.HOST == '127.0.0.1'
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--plugin',type=Path,action='append',metavar='S5P',
                        help='test this build; repeat to test multiple builds')
    parser.add_argument('--case',choices=CASES,action='append')
    args = parser.parse_args()
    seen = set()
    for path in args.plugin or [f.ROOT/'mods/lumishr.s5p']:
        raw = path.read_bytes()
        sha = hashlib.sha256(raw).hexdigest()

        if sha in seen:
            continue
        seen.add(sha)
        print('0.4.3' if sha == BASE_SHA else 'candidate',sha,flush=True)
        for case in args.case or CASES:
            print(case,end=': ',flush=True)
            await check(raw,case)
        print('PASS ARM service matrix',len(args.case or CASES),flush=True)


if __name__ == '__main__':
    asyncio.run(main())
