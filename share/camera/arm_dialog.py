# SPDX-License-Identifier: GPL-3.0-only
"""ARM dialog regression tests. RAM-only FS3 and mDNS, no external sockets.

Quick03/s5_ui_mgr.c can clear a dialog without invoking its result callback
(s5_ui_close or ui_hook_egl_terminate). A stale token must never approve a
new selection. The tests end before the phone handshake.
"""
import argparse
import asyncio
import hashlib
from pathlib import Path
from types import SimpleNamespace

from arm_photo import Camera, NAME, OLDER, f


def state(cam):
    return (cam.dialog, tuple(cam.messages), cam.display(2), cam.display(14),
            len(cam.fs.listed), cam.fs.opened, cam.queries, len(cam.udp),
            cam.control_sends, cam.tcp_bytes)


def stale(cam, token):
    before = state(cam)
    for button in (1, 0, 0xffffffff):
        cam.call(*token, button)
        assert state(cam) == before, 'dropped dialog callback altered the current transaction'


async def confirm_and_cancel(cam, old=None):
    token = cam.dialog
    assert token and not cam.udp and not cam.fs.opened
    cam.confirm(1)
    assert cam.udp and not cam.fs.opened and not cam.control_sends
    # A positive camera response only starts fresh endpoint verification.
    stale(cam, token)
    if old:
        stale(cam, old)
    cam.action(15)
    await cam.step()
    assert cam.display(2) == 'lshr.stop'
    stale(cam, token)
    assert not cam.fs.opened and not cam.control_sends and not cam.tcp_bytes
    cam.released()


async def check(raw, drop):
    cam = Camera(raw, SimpleNamespace(port=44440, approved=False))
    await cam.scan()
    await cam.invite()
    if not drop:
        await confirm_and_cancel(cam)
        print('PASS actual ARM confirm, duplicate token ignored, cancel before handshake')
        return
    old, cam.dialog = cam.dialog, None
    assert old and NAME in cam.messages[0]
    cam.visible = False
    for step in range(1, 16):
        cam.sim_offset = step * 100
        await cam.step()
    assert not cam.udp and cam.queries == 1 and not cam.fs.opened
    cam.visible = True
    # Menu reopened after abrupt UI teardown. Starting a manual search
    # must work even though the SDK never called the prior result handler.
    cam.action(1)
    for _ in range(100):
        await cam.step()
        if cam.queries == 2 and cam.display(2) == 'lshr.found':
            break
    assert cam.queries == 2 and cam.display(2) == 'lshr.found', (
        'stale dialog blocks new search', cam.queries, cam.display(2))
    stale(cam, old)
    cam.action(13)
    cam.select(2)
    cam.action(15)
    assert cam.dialog and cam.dialog[1] != old[1] and OLDER in cam.messages[-1]
    stale(cam, old)
    await confirm_and_cancel(cam, old)
    print('PASS silent close, reopen, new selection, old accept/cancel/back ignored; zero JPEG reads')


async def main(raw):
    assert __debug__
    print('ARM plugin SHA256', hashlib.sha256(raw).hexdigest(), flush=True)
    for drop in (False, True):
        await check(raw, drop)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--plugin', type=Path, default=f.ROOT/'mods'/'lumishr.s5p')
    asyncio.run(main(parser.parse_args().plugin.read_bytes()))
