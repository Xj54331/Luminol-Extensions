# SPDX-License-Identifier: GPL-3.0-only
"""Simulate a remote logical close on S5 ARM. All sockets use 127.0.0.1."""
import argparse
import asyncio
import hashlib
from pathlib import Path
import socket
import time
from unittest.mock import patch

import arm_flow as f
from lyra_control import message
from lyra_receiver import Receiver

BASE_SHA = '6c36338c128368bbfd1709164ae9461c1a49582926630c43372e983fa5426296'
STAGES = {'mode':5, 'key':6, 'service':2}
# Simulate protobuf int32 values, encoded as varints, including sign extension.
REASONS = {
    'absent': b'',
    'zero': message((1, 0)),
    'positive': message((1, 9)),
    'negative': message((1, (1 << 64) - 1001)),
    'max': message((1, 0x7fffffff)),
    'min_unsigned': message((1, 0x80000000)),
    'negative_unsigned': message((1, (1 << 32) - 1001)),
    'min_signed': message((1, (1 << 64) - (1 << 31))),
    'underflow': message((1, (1 << 64) - (1 << 31) - 1)),
    'wrong_type': message((1, b'9')),
    'overflow': message((1, 1 << 32)),
    'duplicate': message((1, 4), (1, 5)),
    'truncated': b'\x08\x80',
}


EXPECTED = {
    'absent':'lshr.nocode', 'zero':'0', 'positive':'9', 'negative':'-1001',
    'max':'2147483647', 'min_unsigned':'-2147483648', 'negative_unsigned':'-1001',
    'min_signed':'-2147483648', 'underflow':'lshr.badcode', 'wrong_type':'lshr.badcode',
    'overflow':'lshr.badcode', 'duplicate':'lshr.badcode', 'truncated':'lshr.badcode',
}
assert EXPECTED.keys() == REASONS.keys()


async def check(raw, stage, case, baseline):
    original = Receiver.reply
    intercepted = 0

    async def respond(self, kind, tag, payload):
        nonlocal intercepted
        if kind == STAGES[stage]:
            assert bool(self.cipher) == (stage == 'service')
            intercepted += 1
            # Preserve the real receiver header and, for service, encryption.
            return await original(self, 4, 5, REASONS[case])
        return await original(self, kind, tag, payload)

    with patch.object(Receiver, 'reply', respond):
        async with f.peer() as dev, asyncio.timeout(9):
            cam = f.Camera(raw, dev)
            with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as sock:
                assert f.HOST == '127.0.0.1'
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
                    callback, ctx = cam.dialog
                    cam.dialog = None
                    cam.call(callback, ctx, 1)
                while cam.udp:
                    await cam.step()
                    assert not cam.streams and not cam.tcp_bytes
                    if dev.task.done():
                        dev.task.result()
                status, phase = cam.display(2), cam.display(9)
                detail = None if baseline else cam.display(10)
                print(stage, case, status, phase, detail, 'TCP=' + str(cam.tcp_bytes), flush=True)
                assert intercepted == 1 and phase == 'lshr.' + stage
                assert not cam.heap_size and not cam.tcp_bytes and not dev.received
                assert status == 'H27 lshr.endpeer'
                if not baseline:
                    assert detail == EXPECTED[case], (stage, case, detail)
                cam.call(cam.offset(4,48),cam.offset(4,40),3)
                assert cam.display(4) == '.3'
                if not baseline:
                    assert cam.display(10) == '--'
                cam.action(8)
                assert cam.display(2) == 'lshr.first' and not cam.udp


async def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--old', type=Path, metavar='S5P', help='0.4.2 baseline')
    parser.add_argument('--new', type=Path, metavar='S5P', help='test candidate')
    parser.add_argument('--stage', choices=STAGES, action='append')
    parser.add_argument('--case', choices=REASONS, action='append')
    args = parser.parse_args()
    if not args.old and not args.new:
        args.new = f.ROOT / 'mods/lumishr.s5p'
    for baseline, path in ((True,args.old), (False,args.new)):
        if not path:
            continue
        raw = path.read_bytes()
        sha = hashlib.sha256(raw).hexdigest()
        print('baseline' if baseline else 'candidate', sha, flush=True)
        if baseline:
            assert sha == BASE_SHA
        count = 0
        for stage in args.stage or STAGES:
            for case in args.case or REASONS:
                await check(raw, stage, case, baseline)
                count += 1
        print('PASS ARM close matrix', count, flush=True)


if __name__ == '__main__':
    asyncio.run(main())
