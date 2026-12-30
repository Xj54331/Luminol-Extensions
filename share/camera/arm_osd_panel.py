# SPDX-License-Identifier: GPL-3.0-only
"""ARM FN2 integration. Synthetic rear OSD, cards & phones, host loopback only."""
import asyncio,struct,json,hashlib,time
from unittest.mock import patch
from pathlib import Path
import arm_flow as f
import arm_photo,arm_photo_peer
from arm_panel import Camera,advertisement
planes=[0x0da0a800,0x0dd0a800]
digits=[[14,17,17,17,17,17,14],[4,12,4,4,4,4,14],[14,17,1,2,4,8,31],
        [30,1,1,14,1,1,30],[2,6,10,18,31,2,2],[31,16,16,30,1,1,30],
        [14,16,16,30,17,17,14],[31,1,2,4,8,8,8],[14,17,17,14,17,17,14],
        [14,17,17,15,1,1,14],[0,0,0,14,0,0,0]]
scenes={}
def draw_id(cam,base,value):
    buf=bytearray(21*4096)
    for i,ch in enumerate(value):
        for row,mask in enumerate(digits[10 if ch=='-' else int(ch)]):
            for col in range(5):
                if mask & (16>>col):
                    for d in range(3):
                        off=(row*3+d)*4096+(i*18+col*3)*4
                        buf[off:off+12]=b'\xff'*12
    cam.u.mem_write(base+25*4096+730*4,bytes(buf))
def capture(name,cam):
    cmds=cam.draw()
    assert cmds
    for op in cmds:
        if op[0]=='box':x,y,w,h=op[1:5]
        else:
            _,x,y,style,color,txt=op
            assert 'lshr.' not in txt,(name,txt)
            w,h=cam.measure(style,txt),24 if style==1 else 32
        assert x>=0 and y>=0 and x+w<=960 and y+h<=640,(name,op)
    if name not in scenes:scenes[name]=cmds
class Live(Camera):
    def __init__(self,*a,**kw):
        super().__init__(*a,**kw)
        self.u.mem_map(0x0b360000,4096)
        self.wr(0x0b352de8+24,960);self.wr(0x0b352de8+28,640);self.wr(0x0b352de8+44,0x0b360000)
        self.wr(0x0b360004,1)
        for i,base in enumerate(planes):
            self.wr(0x0b360010+i*4,base)
            self.u.mem_map(base&~4095,4096*162)
            draw_id(self,base,'100-0123')
        self.fs.dirs[r'B:\DCIM']=[]
        self.label='小米测试手机'
    async def find(self):
        self.auto_reply=False
        assert self.key('fn2')==2 and not self.fs.opened and not self.udp
        self.tick()
        for _ in range(10):
            self.tick();await self.step()
            if self.multicasts:break
        assert self.multicasts and self.directed and not self.control_sends,self.texts
        capture('01  查找手机',self)
        self.auto_reply=True
        self.deliver(next(iter(self.udp)),f.PHONE,5353,advertisement(self.peer.port,self.label))
        self.draw()
    async def exercise(self,scenario):
        await self.find()
        self.deliver(next(iter(self.udp)),0x0336a8c0,5353,advertisement(44221,'Redmi K80',instance=0x59591919))
        capture('02  选择设备',self)
        assert '100-0123' in self.texts,self.texts
        assert await self.press('ok')==2
        capture('03  核对原片',self)
        assert '请核对候选照片' in self.texts and arm_photo.NAME in self.texts,self.texts
        assert not self.control_sends and not self.fs.opened
        await self.press('ok',flags=2,ms=400)
        assert not self.control_sends
        await self.press('ok')
        advanced=False
        want={'reject':'lshr.deny','accept':'lshr.done','no_receipt':'lshr.nack'}[scenario]
        while time.monotonic()-self.start<80:
            if self.display(9)=='lshr.hold' and not advanced:
                self.tick(4750); advanced=True
            await self.step()
            if self.peer.task.done():self.peer.task.result()
            if self.status[-1]==want:break
            if not self.hud_visible or '发送未完成' in self.texts:break
            if scenario=='accept' and '04  四路传输' not in scenes and self.tcp_bytes>len(self.data)//2:
                capture('04  四路传输',self)
        assert self.status[-1]==want,(self.status,self.texts)
        await asyncio.wait_for(self.peer.task,2)
        self.tick()
        if scenario=='accept':
            capture('05  已送达',self)
            assert '100%' in self.texts and self.peer.received==self.data and self.fs.paths==[arm_photo.PATH]
        if scenario=='reject':
            assert not self.fs.opened and not self.tcp_bytes
        assert not self.fs.before_approval
        await self.press('ok')
        self.released()
        print('PASS Fn2 via matching OSD',scenario,self.fs.bytes_read,self.control_sends,'control frames')
async def guards(raw):
    for scope,scr,menu in [(1,0x1001,False),(2,0x7000,False),(4,0x5004,False),(4,0x3001,True)]:
        c=Live(raw)
        c.mask,c.screen,c.visible=scope,scr,menu
        assert c.key('fn2')==0
        c.tick()
        assert not c.udp and not c.hud_visible and not c.fs.listed
    print('PASS live view / menu / transient screen untouched')
    for case in ['mismatch','older','changed','duplicate','cancel','withdraw','exit','unlisted','dial']:
        c=Live(raw)
        if case=='duplicate':
            c.fs.dirs[r'B:\DCIM']=c.fs.dirs[arm_photo.DCIM]
            c.fs.dirs[r'B:\DCIM\100_PANA']=c.fs.dirs[arm_photo.FOLDER]
        if case=='mismatch':draw_id(c,planes[0],'100-0122')
        if case=='older':
            for base in planes:draw_id(c,base,'100-0122')
        if case=='unlisted':
            for base in planes:draw_id(c,base,'100-0789')
        await c.find()
        if case=='dial':
            c.deliver(next(iter(c.udp)),0x0336a8c0,5353,advertisement(44221,'Redmi K80',instance=0x59591919))
            await c.press('down')
        await c.press('ok')
        if case in ('mismatch','duplicate','unlisted'):
            assert '选择原片' in c.texts,c.texts
            capture('06  手动核对',c)
        elif case=='older':
            assert arm_photo.OLDER in c.texts and arm_photo.NAME not in c.texts
        else:
            assert '请核对候选照片' in c.texts,c.texts
            if case=='changed':
                for base in planes:draw_id(c,base,'100-0122')
                await c.press('ok',ms=450)
                c.tick();await c.step();c.draw()
                assert '请重新核对回放编号' in c.texts,c.texts
            if case=='cancel':
                await c.press('back');assert '附近设备' in c.texts
            if case=='withdraw':
                c.deliver(next(iter(c.udp)),f.PHONE,5353,advertisement(c.peer.port,c.label,ttl=0))
                c.tick();await c.step()
                assert not c.control_sends
            if case=='exit':
                assert await c.press('half')==0
                c.tick();assert not c.hud_visible
            if case=='dial':assert 'Redmi K80' in c.texts
        if c.hud_visible:
            await c.press('fn2')
            c.tick();await c.step()
        assert not c.hud_visible and not c.fs.opened and not c.control_sends and not c.tcp_bytes
        c.released()
        print('PASS',case,'0 file reads, 0 invitations')
async def main():
    assert __debug__
    raw=Path('mods/lumishr.s5p').read_bytes()
    print('ARM',hashlib.sha256(raw).hexdigest(),flush=True)
    with patch.object(arm_photo,'Camera',Live):
        for scenario in ['accept','reject','no_receipt']:
            await arm_photo_peer.check(raw,8,2,scenario,294913,False,True)
    await guards(raw)
    Path('build/panel.json').write_text(json.dumps({k[4:]:v for k,v in sorted(scenes.items())},ensure_ascii=False),encoding='utf8')
    print('PASS',len(scenes),'HUD scenes captured')
if __name__=='__main__':asyncio.run(main())
