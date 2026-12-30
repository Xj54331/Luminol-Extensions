# SPDX-License-Identifier: GPL-3.0-only
"""ARM loopback for the optional Lyra reply index. No card or phone access."""
import argparse
import asyncio
import hashlib
from pathlib import Path
from unittest.mock import patch

import arm_flow
import arm_headers
from lyra_control import envelope, fields, message, unpack

BASE_SHA = '9b2dbb5fd827ecd5fd7247d5842c04d593cf04b82fc4d5c612ea9e913f90719f'
NORMAL = {'index_7': 7, 'index_65535': 65535, 'index_max': 2**32-1,
          'absent': None, 'zero': 0, 'one': 1}
INVALID = {
    'overflow':'H33', 'wire_type':'H33', 'duplicate':'H33',
    'no_reply':'H34', 'empty':'H34', 'truncated':'H35',
    'suite':'H36', 'nonce_length':'H37', 'key_length':'H38',
    'proxy_header':'H50', 'proxy_address':'H51','proxy_tag':'H52',
}
ALL = [*NORMAL, *INVALID]


def adapt(packet, case):
    if packet[0] == 33 and case.startswith('proxy_'):
        if case == 'proxy_header': return packet[:1]+b'\x03'+packet[2:]
        if case == 'proxy_address': return packet[:4]+b'\x07'+packet[5:]
        return packet[:-1]+bytes([packet[-1]^1])
    if packet[0] != 17 or case.startswith('proxy_'):
        return packet
    family, outer = unpack(packet)
    if outer.get(4):
        return packet
    body = fields(outer[5])
    if body[1] != 6:
        return packet
    auth = fields(body[7])
    assert auth[1] == 1 and auth[2]
    payload = auth[2]
    if case in ('suite','nonce_length','key_length'):
        response=fields(payload)
        phase=fields(response[8])
        container=fields(phase[3])
        suite=fields(container[1])
        if case=='suite': suite[4]=0
        if case=='nonce_length': suite[2]=suite[2][:-1]
        if case=='key_length':
            entry=fields(suite[5])
            entry[2]=entry[2][:-1]
            suite[5]=message(*entry.items())
        container[1]=message(*suite.items())
        phase[3]=message(*container.items())
        response[8]=message(*phase.items())
        updated=message((1,1),(2,message(*response.items())))
    elif case == 'absent':
        updated = message((2, payload))
    elif case in NORMAL:
        updated = message((1, NORMAL[case]), (2, payload))
    elif case == 'overflow':
        updated = message((1, 2**32), (2, payload))
    elif case == 'wire_type':
        updated = message((1, b'7'), (2, payload))
    elif case == 'duplicate':
        updated = message((1, 1), (1, 1), (2, payload))
    elif case == 'no_reply':
        updated = message((1, 1))
    elif case == 'truncated':
        updated = message((1, 1), (2, payload[:-1]))
    elif case == 'empty':
        updated = message((1, 1), (2, b''))
    else:
        raise AssertionError(case)
    body[7] = updated
    outer[5] = message(*body.items())
    return envelope(family, message(*outer.items()))


async def check(raw, case, baseline):
    failures = case in INVALID or (baseline and (NORMAL.get(case) or 0) > 1)
    expected = 'key' if failures else None
    code = 'H32' if baseline else INVALID.get(case)
    if case.startswith('proxy_'):
        expected = 'proxy'
    changed = 0
    def intercept(packet, tested):
        nonlocal changed
        if case.startswith('proxy_') and changed:
            return packet
        out = adapt(packet, tested)
        if out is not packet:
            changed += 1
        return out

    # Both versions report an H code. arm_headers.old is reserved for pre-H builds.
    with (patch.object(arm_headers, 'adapt', intercept),
          patch.dict(arm_headers.CASES, {case: (expected, expected)}),
          patch.dict(arm_headers.ERROR_CODES, {case: code})):
        await arm_headers.check(raw, case, old=False)
    assert changed == 1, (case, changed)


async def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--old', type=Path, metavar='S5P', help='0.4.1 plugin')
    p.add_argument('--new', type=Path, metavar='S5P', help='candidate plugin')
    p.add_argument('--case', choices=ALL, action='append')
    args = p.parse_args()
    if not args.old and not args.new:
        args.new = arm_flow.ROOT/'mods/lumishr.s5p'
    for old, path in ((True, args.old), (False, args.new)):
        if not path:
            continue
        raw = path.read_bytes()
        sha = hashlib.sha256(raw).hexdigest()
        print('baseline' if old else 'candidate', sha, flush=True)
        if old:
            assert sha == BASE_SHA
        cases=args.case or ALL
        for case in cases:
            if old and case.startswith('proxy_'): continue
            print(case, end=': ', flush=True)
            await check(raw, case, old)
        print('PASS ARM index matrix', flush=True)


if __name__ == '__main__':
    asyncio.run(main())
