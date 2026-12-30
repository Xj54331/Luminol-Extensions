# SPDX-License-Identifier: GPL-3.0-only
"""Simulate one phone explicitly configured at .31; real loopback Lyra endpoint."""
from pathlib import Path
from unittest.mock import patch
import asyncio,hashlib,arm_photo,arm_photo_peer,arm_osd_panel
from arm_panel import f,advertisement

class Static(arm_osd_panel.Live):
    async def find(self):
        self.label="Phone";self.auto_reply=False
        assert self.key('fn2')==2
        self.tick()
        for _ in range(10):
            self.tick();await self.step()
            if self.multicasts:break
        await self.press('right')
        assert '192.168.54.31' in self.texts
        await self.press('ok')
        self.auto_reply=True
        f.PHONE=0x1f36a8c0
        self.tick(3210);await self.step();self.draw()
        assert '.31' in self.texts and 'Phone' in self.texts
        assert not self.fs.opened and not self.control_sends
async def main():
    raw=Path('mods/lumishr.s5p').read_bytes()
    print('ARM',hashlib.sha256(raw).hexdigest(),flush=True)
    with patch.object(arm_photo,'Camera',Static),patch.object(f,'PHONE',f.PHONE):
        await arm_photo_peer.check(raw,8,2,'accept',49153,False,True)
    print('PASS static-IP .31, camera-confirmed JPEG and four Wi-Fi lanes')
if __name__=='__main__':asyncio.run(main())
