# SPDX-License-Identifier: GPL-3.0-only
"""Exercise temporary IPC congestion and partial writes, loopback only."""
import asyncio
import arm_flow as f
dispatch=f.Camera.dispatch
seen=set()
def busy(self,name,off,a,b,c,d):
    if name=='NET3' and self.streams:
        if off==48 and bytes(self.u.mem_read(d+4,1))==b'Q' and 'queue' not in seen:
            seen.add('queue')
            return -3
        if off==32:
            if 'tcp' not in seen:
                seen.add('tcp')
                return -6
            if c>700:
                c=700
                seen.add('short')
    return dispatch(self,name,off,a,b,c,d)
f.Camera.dispatch=busy
asyncio.run(f.run((f.ROOT/'mods/lumishr.s5p').read_bytes(),'accept',False))
assert seen=={'queue','tcp','short'}
print('PASS delayed invitation, TCP retry, short writes')
