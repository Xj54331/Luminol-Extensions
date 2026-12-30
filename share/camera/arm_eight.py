# SPDX-License-Identifier: GPL-3.0-only
"""ARM loopback with eight advertised lanes and a four-slot SDK.

The peer accepts four connections under capped policies or eight in order under
the staged policy. This cannot predict whether a particular phone requires all
eight sockets to remain open.
"""
import argparse
import asyncio
import base64
import hashlib
from pathlib import Path
from unittest.mock import patch

import arm_multilane as m

f, tp = m.f, m.tp
POLICIES = ('lshr.four', 'lshr.batch', 'lshr.single')
SCENARIOS = ('accept', 'reject', 'no_receipt')
PROFILE = bytes.fromhex('0100ffff0000001500030000000000040000ff00000600010000000101')
DESCRIPTOR = base64.b64encode(m.choice(1, m.node(5,0,b''), m.node(1,1,b'\0'))) + b'\0'


async def check(raw, policy, mode, scenario, verbose):
    count = 8 if policy == 1 else 4
    active, opened, closed, sent = {}, [], [], []
    announced = checked = peak = 0
    invited = finished = False
    node0 = m.node
    req0 = m.Receiver.logical_request
    reply0 = m.Inbox.respond

    def announce(kind, tag, data):
        nonlocal announced
        if (kind, tag) == (1, 5):
            assert data == bytes([count])
            data = b'\x08'
            announced += 1
        return node0(kind, tag, data)

    async def request(self, kind, tag):
        nonlocal checked
        frame = await req0(self, kind, tag)
        if (kind, tag) == (1, 2):
            identity = m.fields(frame[3])
            assert identity[1] == 2 and identity[2] == b'local.lumishare.s5', identity
            digest = identity[3]
            assert len(digest) == 95 and len(bytes.fromhex(digest.decode().replace(':',''))) == 32
            assert identity[5] == PROFILE, identity[5].hex()
            if policy == 2:
                assert identity[4] == DESCRIPTOR and identity[6] == 1
            else:
                assert 4 not in identity and 6 not in identity
            checked += 1
        return frame

    async def reply(self, kind, frame, code):
        nonlocal invited, finished
        if kind == 2:
            assert not invited and not any(sent)
            assert len(opened) == count and sorted(active.values()) == [0, 1, count-2, count-1]
            assert closed == list(range(2, count-2)), closed
            assert code == (scenario == 'reject')
            invited, finished = True, bool(code)
        elif kind == 8:
            assert invited and not finished and {0,1} <= set(active.values())
            assert code == (scenario == 'no_receipt')
            finished = True
        return await reply0(self, kind, frame, code)

    async def responder(udp, dev, which):
        dev.approved = False
        await m.serve(udp, dev, which, count, mode)

    class CheckCamera(f.Camera):
        def dispatch(self, name, off, a, b, c, d):
            nonlocal peak
            if name == 'NET3':
                if off == 28:
                    assert not invited and len(active) < 4 and len(opened) < count
                    # Earlier connects and releases must have been flushed.
                    assert set(active) == set(self.writers)
                elif off == 32:
                    assert invited and self.peer.approved and not finished
                    assert active[a] in (0,1)
                elif off == 36:
                    assert a in active and a in self.writers
                    if not finished:
                        assert not invited and policy == 1 and len(active) == 4
                        assert set(active) == set(self.writers) and active[a] == len(closed)+2
                    closed.append(active.pop(a))
            rc = super().dispatch(name, off, a, b, c, d)
            if name == 'NET3':
                if off == 28:
                    assert rc in range(8,12) and rc not in active
                    active[rc] = len(opened)
                    opened.append(rc)
                    sent.append(0)
                    peak = max(peak, len(active))
                elif off == 32:
                    sent[active[a]] += rc
                assert set(active) == set(self.streams) and len(active) <= 4
            return rc

        async def exercise(self, which):
            ctx = self.offset(12,40)
            get = self.offset(12,44)
            assert self.call(get,ctx) == 0 and self.display(12) == POLICIES[0]
            self.call(self.offset(12,48),ctx,policy)
            assert self.call(get,ctx) == policy and self.display(12) == POLICIES[policy]
            await super().exercise(which)
            assert checked == announced == 1 and invited and finished
            assert peak == 4 and not active and self.peer.closed == count
            assert opened == [8,9,10,11] + [10,11] * ((count-4)//2), opened
            assert sorted(closed) == list(range(count))
            payload = [12458,0] if mode == 1 else [12352,106]
            expected = [0]*count if which == 'reject' else payload + [0]*(count-2)
            assert sent == expected, sent

    print('policy', policy, 'mode', mode, scenario, flush=True)
    with (patch.object(f,'Camera',CheckCamera), patch.object(tp,'_serve',responder),
          patch.object(m,'node',announce), patch.object(m.Receiver,'logical_request',request),
          patch.object(m.Inbox,'respond',reply)):
        await f.run(raw, scenario, verbose)
    print('PASS advertised=8 opened=', opened, 'peak=', peak, 'closed=', closed,
          'bytes=', sent, flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--plugin', type=Path, default=f.ROOT/'mods'/'lumishr.s5p')
    parser.add_argument('--policy', type=int, choices=range(3), action='append')
    parser.add_argument('--mode', type=int, choices=(1,2), action='append')
    parser.add_argument('--scenario', choices=SCENARIOS, action='append')
    parser.add_argument('--verbose', action='store_true')
    args = parser.parse_args()
    raw = args.plugin.read_bytes()
    print('SHA256', hashlib.sha256(raw).hexdigest(), flush=True)
    for policy in args.policy or range(3):
        for mode in args.mode or (1,2):
            for scenario in args.scenario or SCENARIOS:
                asyncio.run(check(raw, policy, mode, scenario, args.verbose))


if __name__ == '__main__':
    main()
