# SPDX-License-Identifier: GPL-3.0-only
"""Check lane disposal, delayed signals, delivery receipts and menu details in memory."""
from arm_channel import Channel, ROOT, Receiver, Express, LOCAL, Inbox, fields, message, node, choice, number, PHONE, TCP
import asyncio

class Check(Channel):
    def __init__(self,raw,case):
        self.gone = set()
        self.sent = [0,0]
        self.created = []
        super().__init__(raw,case)
    def dispatch(self,name,off,a,b,c,d):
        if name=='NET3':
            if off==28:
                assert (a,b)==(PHONE,TCP)
                idx=8+len(self.created)
                assert idx<10
                if idx==9: assert self.signalled
                self.created.append(idx)
                self.streams[idx]=(c,d)
                return idx
            if off==32:
                assert self.approved and a in self.streams and a not in self.gone
                if self.case=='stall':return -6
                self.sent[a-8]+=c
                return c
        return super().dispatch(name,off,a,b,c,d)
    def event(self,idx,ev):
        cb,ctx=self.streams[idx]
        if ev==1:self.signalled=True
        if ev==3:
            self.gone.add(idx)
            del self.streams[idx]
        self.call(cb,ctx,idx,ev,0,0)
        self.tick()

async def run(raw,case):
    c=Check(raw,case)
    c.begin()
    peer=Receiver(c)
    await peer.accept_service(b'ABCD',b'Channel test',lambda _:None)
    e=Express(peer)
    assert fields(await e.read(5))[2]==LOCAL
    e.channel=7
    await e.write(6,message((2,7),(3,0)))
    await e.post(choice(1,number(3,TCP),node(5,4,bytes(range(16))),node(1,5,b'\x02'),
                        node(4,65535,b'x'),node(5,64,b'x')))
    assert c.created==[8]
    c.event(8,1)
    assert c.created==[8,9]
    c.event(9,1)
    inbox=Inbox(peer)
    inbox.lane,inbox.serial=e,1
    offer=await inbox.request(1)
    if case in ('idle','needed','reject'):c.event(9,3)
    assert c.display(2)=='lshr.running'
    await inbox.respond(2,offer,int(case=='reject'))
    if case=='reject':
        assert c.sent==[0,0] and c.display(2)=='lshr.deny'
    else:
        await e.event(3)
        c.approved=True
        mode=1 if case=='idle' else 2
        await e.post(choice(4,number(1,1),number(2,mode)))
        if case=='needed':
            assert c.display(2)=='H69 lshr.chlost' and c.sent==[0,0]
            assert c.display(10)=='2/2/2/1'
        elif case=='stall':
            c.tick(8500)
            assert c.display(2)=='H72 lshr.chstall' and c.display(10)=='2/2/2/0 -6' and c.sent==[0,0]
        else:
            for _ in range(3):c.tick()
            assert c.sent==[12352,0]
            if case=='finished':c.event(8,3)
            else:c.tick()
            assert c.sent==([12458,0] if mode==1 else [12352,106])
            assert c.display(2)=='lshr.running'
            await e.post(choice(5,number(1,1),number(2,1)))
            end=await inbox.request(7)
            assert end[2]==offer[3]
            await inbox.respond(8,end,0)
            assert c.display(2)=='lshr.done'
    assert not c.streams and not c.udp and not c.heap_size
    print('PASS',case,c.display(2),c.display(10),c.sent)

if __name__=='__main__':
    raw=(ROOT/'mods/lumishr.s5p').read_bytes()
    for case in ('idle','needed','reject','stall','finished'):asyncio.run(run(raw,case))
