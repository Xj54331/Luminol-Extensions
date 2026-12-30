# SPDX-License-Identifier: GPL-3.0-only
"""Single-link response after an opt-in hint. Loopback only, never a real phone."""
import asyncio
from unittest.mock import patch
from arm_eight import f, m, DESCRIPTOR, SCENARIOS, POLICIES

async def run():
    raw=(f.ROOT/'mods/lumishr.s5p').read_bytes()
    original=m.Receiver.logical_request
    seen=[]
    async def read(self,kind,tag):
        req=await original(self,kind,tag)
        if (kind,tag)==(1,2):
            ident=m.fields(req[3])
            assert ident[4]==DESCRIPTOR and ident[6]==1
            seen.append(1)
        return req

    class Cam(f.Camera):
        def dispatch(self,name,off,a,b,c,d):
            if name=='NET3' and off==28:
                assert not self.streams
                self.opens+=1
            return super().dispatch(name,off,a,b,c,d)

        async def exercise(self,scenario):
            self.opens=0
            ctx,get,setter=[self.offset(12,k) for k in (40,44,48)]
            assert self.display(12)==POLICIES[0]
            for before,after in [(3,0),(2,2),(255,2),(0xffffffff,2)]:
                self.call(setter,ctx,before)
                assert self.call(get,ctx)==after
            await super().exercise(scenario)
            assert self.opens==1 and self.display(12)==POLICIES[2]
            self.call(setter,ctx,0)
            assert self.display(10)=='--' and self.display(12)==POLICIES[0]
    with patch.object(f,'Camera',Cam),patch.object(m.Receiver,'logical_request',read):
        for scenario in SCENARIOS:
            await f.run(raw,scenario,False)
    assert len(seen)==len(SCENARIOS)
    print('PASS single-link profile, actual one-lane response, invalid settings and reset')
if __name__=='__main__':asyncio.run(run())
