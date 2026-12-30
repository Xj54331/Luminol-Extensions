# SPDX-License-Identifier: GPL-3.0-only
"""Exercise the packaged LumiShare playback HUD, keys and synthetic JPEG sender.
The ARM plugin runs in Unicorn. All network endpoints outside IPv4 loopback,
card files, playback controls and camera radio services are in-memory fixtures.
"""
import asyncio
import base64
import hashlib
import struct
import time
from types import SimpleNamespace
from unittest.mock import patch

import arm_flow as f
import arm_photo
import arm_photo_peer

MULTICAST = 0xfb0000e0
EVENT = f.SCRATCH + 0x2800
# key_id, ui_key, physical trigger
KEYS = {
    'fn2': (20,25,0x00100000), 'set': (42,58,0), 'ok': (7,7,0),
    'left': (5,3,0), 'right': (6,4,0), 'up': (3,5,0), 'down': (4,6,0),
    'dial_l': (25,16,0), 'dial_r': (26,17,0), 'back': (16,15,0), 'q': (16,15,0),
    'disp': (9,12,0), 'delete': (10,18,0x80), 'half': (2,19,0x100),
    'full': (1,20,0x200), 'afon': (14,21,0x400), 'movie': (15,22,0x800),
    'play': (8,8,0x20),
}


def advertisement(port,label='',instance=0x12345678,ttl=120,protected=False):
    """Match the binary fixture from arm_flow, optionally with a public name."""
    tag=label.encode('utf-8')
    assert len(tag)<=120
    app=struct.pack('!BBBI',0,8 if protected else 0,1,instance)+b'\1\1\x80'
    if tag:app+=bytes((2,len(tag)))+tag
    app+=b'\x0a\3\1'+struct.pack('!H',port)
    items=[b'mediumType=128',b'AppData='+base64.b64encode(app)]
    txt=b''.join(bytes([len(x)])+x for x in items)
    return (struct.pack('!6H',0,0x8400,0,1,0,0)+b'\x08'+f'{instance:08x}'.encode()
            +b'\x0a_lyra-mdns\x04_udp\x05local\0'+struct.pack('!HHIH',16,1,ttl,len(txt))+txt)


# ASCII advances in 1/32 em units from Luminol sdk/src/s5_ui_render.c,
# s_ascii_w32; Copyright (c) 2026 LumiMod (MIT).
ADVANCE = (
    10,10,13,20,19,27,23,8,12,12,16,20,10,12,10,13,
    19,19,19,19,19,19,19,19,19,19,10,10,20,20,20,18,
    29,22,22,22,23,20,19,24,23,10,17,22,19,27,23,25,
    21,25,22,21,20,23,21,29,21,20,20,12,13,12,18,18,
    11,18,19,17,19,18,12,19,19,9,9,18,9,28,19,19,
    19,19,13,16,12,19,17,25,17,17,16,13,10,13,20,
)


def signed(number):
    return number - (1 << 32) if number >= (1 << 31) else number


class Camera(arm_photo.Camera):
    panel = True
    selection = 'list'
    realtime = True  # Drive our own clock when stepping through playback.

    def __init__(self,raw,remote=None,verbose=False,*,data=None,fs=True):
        self.screen,self.mask,self.lang = 0x3001,4,1
        self.commands,self.translations = [],{}
        self.timer = self.keyhook = self.hud = None
        self.hud_visible = self.rendering = self.enabled_key = False
        self.auto_reply,self.invalidated = True,False
        self.sim_offset,self.next_tick = 0,0
        self.multicasts,self.directed = 0,0
        self.group_answers = []
        self.label = ''
        super().__init__(raw,remote or SimpleNamespace(port=44440,approved=False),
                         verbose,data=data,fs=fs)
        # Only the OSD base pages are addressable by default. Zero bytes
        # present no valid playback digits to the optional prefill reader.
        for address in (0x0b14b000,0x0b352000):
            self.u.mem_map(address,4096)
        self.visible = False
        assert self.timer and self.keyhook and self.hud and self.enabled_key
        assert not self.hud_visible and not self.control_sends and not self.udp
        self.next_tick = self.now+self.timer[0]

    def _text(self,p):
        key = self.string(p)
        return self.string(self.translations.get((self.lang,key),p))

    def measure(self,style,text):
        # Use the SDK's layout measurements. No font rasterization here.
        px=24 if style==1 else 32
        def width(cp):
            units=ADVANCE[cp-32] if 32<=cp<=126 else 32 if cp>=0x2e80 else 18
            return (px*units+16)//32
        return sum(width(ord(c)) for c in text)

    def dispatch(self,name,off,a,b,c,d):
        u = self.u
        sp = u.reg_read(f.UC_ARM_REG_SP)
        if name=='KEY3':
            if off==8:
                assert self.rd(a+8)==4 and self.rd(a+12)&1
                self.keyhook = self.rd(a+36),self.rd(a+32)
                return 4
            if off==16:
                assert a==4
                self.enabled_key=bool(b)
                return 0
            if off==20:
                if a:
                    u.mem_write(a,struct.pack('<IHBB',self.mask,self.screen,
                                              2 if self.mask==4 else 0,int(self.mask==1)))
                return self.mask
        if name=='SCH3' and off==8:
            assert 0<a<=1000 and b&1
            self.timer = a,b,c
            return 7
        if name=='UI3 ':
            if off==104:
                for i in range(b):
                    entry=a+i*12
                    self.translations[(self.rd(entry+4)&255,self.string(self.rd(entry)))]=self.rd(entry+8)
                return 0
            if off==108 and self.rendering:
                return self.translations.get((self.lang,self.string(a)),a)
            if off==92:return self.lang
            if off==52:
                assert self.string(self.rd(a+4))=='Share'
                self.hud = self.rd(a+16),self.rd(a+12)
                return 5
            if off==56:
                assert a==5
                self.hud_visible = bool(b)
                return 0
            if off==60:
                self.invalidated = True
                return 0
            if off==12:
                assert self.rendering
                self.commands.append(['box',signed(a),signed(b),signed(c),signed(d),
                                      signed(self.rd(sp)),self.rd(sp+4)])
                return 0
            if off==16:
                assert self.rendering
                self.commands.append(['text',signed(a),signed(b),c&255,d&255,
                                      self._text(self.rd(sp))])
                return 0
            if off==20:
                return self.measure(a&255,self._text(b))
        if name=='NET3' and off==48 and c==5353 and b in (MULTICAST,f.PHONE):
            n=self.rd(sp)
            assert a in self.udp and 12<n<=4088
            query=bytes(u.mem_read(d,n))
            assert query[12:].startswith(b'\x0a_lyra-mdns')
            self.queries+=1
            if b==MULTICAST:self.multicasts+=1
            else:self.directed+=1
            if self.auto_reply:
                self.group_answers.append((a,f.PHONE,advertisement(self.peer.port,self.label)))
            return n
        return super().dispatch(name,off,a,b,c,d)

    async def flush(self):
        await super().flush()
        replies,self.group_answers = self.group_answers,[]
        for uid,ip,packet in replies:
            if uid in self.udp:self.deliver(uid,ip,5353,packet)

    def key(self,name,flags=1):
        ident,ui_key,trigger = KEYS[name.lower()] if isinstance(name,str) else name
        event=struct.pack('<IIIIHBBII',ident,ui_key,flags,self.mask,self.screen,
                          2 if self.mask==4 else 0,0,trigger,trigger if flags&1 else 0)
        self.u.mem_write(EVENT,event.ljust(84,b'\0'))
        return self.call(*self.keyhook,EVENT)

    def tick(self,ms=80):
        assert ms>=0
        self.sim_offset+=ms
        self.now+=ms
        interval,callback,context=self.timer
        self.call(callback,context,self.now)
        self.next_tick=self.now+interval

    def draw(self,width=960,height=640):
        self.commands=[]
        if self.hud_visible:
            self.rendering=True
            try:self.call(*self.hud,width,height)
            finally:self.rendering=False
        self.invalidated=False
        return self.commands

    @property
    def texts(self):
        return [op[-1] for op in self.commands if op[0]=='text']

    async def step(self):
        await super().step()
        if self.now>=self.next_tick:self.tick(0)
        if self.invalidated or (self.commands and not self.hud_visible):self.draw()

    async def press(self,name,ms=100,flags=1):
        code=self.key(name,flags)
        self.tick(ms)
        await self.step()
        self.draw()
        return code

    async def exercise(self,scenario):
        """Navigate the HUD only. No menu action or consent callback injection."""
        wanted={'accept':'lshr.done','reject':'lshr.deny','no_receipt':'lshr.nack'}[scenario]
        self.label='Test Phone 01'
        assert await self.press('fn2')==2
        for _ in range(15):
            self.tick(90)
            await self.step()
            self.draw()
            if self.label in self.texts:break
        assert self.label in self.texts and self.multicasts and '.2' in self.texts,self.texts
        assert not self.fs.listed and not self.control_sends and not self.fs.opened
        assert await self.press('ok')==2
        assert arm_photo.NAME in self.texts and arm_photo.OLDER in self.texts,self.texts
        if self.selection=='number':
            assert await self.press('ok')==2
            # Initial 100-0001 becomes 100-0123, pointing to the same synthetic file.
            for key in ('right',)*4+('up','right','up','up','right','up','up'):
                assert await self.press(key)==2
        else:
            assert await self.press('down')==2
        assert await self.press('ok')==2
        assert self.label in self.texts and arm_photo.NAME in self.texts,self.texts
        assert any('EXIF' in text for text in self.texts),self.texts
        assert not self.dialog and not self.control_sends and not self.tcp_bytes
        assert not self.fs.opened and not self.fs.before_approval
        # A held SET must never be interpreted as a second confirmation.
        assert await self.press('ok',ms=400,flags=2)==2
        assert any('EXIF' in text for text in self.texts) and not self.control_sends
        count_at_confirm=self.directed
        assert await self.press('ok')==2
        advanced=False
        while time.monotonic()-self.start<getattr(self,'deadline_seconds',90):
            if self.display(9)=='lshr.hold' and not advanced:
                self.tick(4750)
                advanced=True
            await self.step()
            if self.status and self.status[-1]==wanted:break
            if self.peer.task.done():self.peer.task.result()
            if not self.hud_visible:break
            if '发送未完成' in self.texts:break
        assert self.status[-1]==wanted,(self.status,self.texts,self.display(9))
        await asyncio.wait_for(self.peer.task,2)
        self.tick(100)
        self.draw()
        assert self.control_sends and self.directed>count_at_confirm
        assert not self.fs.before_approval and not self.dialog
        assert all(name==arm_photo.PATH for name in self.fs.paths)
        if scenario=='reject':
            assert not self.tcp_bytes and not self.peer.received and not self.fs.opened
        else:
            assert self.peer.received==self.data and self.tcp_bytes>len(self.data)
            assert self.fs.bytes_read==len(self.data)
        if self.verbose:print('HUD',self.texts,flush=True)
        assert ('100%' in self.texts)==(scenario=='accept'),self.texts
        assert ('已送达' in self.texts)==(scenario=='accept'),self.texts
        assert await self.press('ok')==2
        assert not self.hud_visible and not self.commands
        self.released()


async def check(raw,scenario='accept',size=arm_photo_peer.DEFAULT_SIZE,
                selection='list',advertised=8,mode=2,verbose=False,stress=True):
    assert selection in ('list','number')
    class PanelCamera(Camera):
        pass
    PanelCamera.selection=selection
    # The peer's local Camera subclass implements all wire-level assertions.
    # Scope the substitution to one sequential in-process loopback test.
    with patch.object(arm_photo,'Camera',PanelCamera):
        await arm_photo_peer.check(raw,advertised,mode,scenario,size,verbose,stress)
    print('PASS FN2',selection,scenario,flush=True)


async def main():
    import argparse
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--plugin',type=arm_photo.Path,default=f.ROOT/'mods/lumishr.s5p')
    parser.add_argument('--verbose',action='store_true')
    parser.add_argument('--selection',choices=('list','number'))
    parser.add_argument('--scenario',choices=('accept','reject','no_receipt'))
    parser.add_argument('--size',type=int,default=arm_photo_peer.DEFAULT_SIZE)
    args=parser.parse_args()
    assert __debug__
    raw=args.plugin.read_bytes()
    print('ARM SHA256',hashlib.sha256(raw).hexdigest(),flush=True)
    for sel in [args.selection] if args.selection else ('list','number'):
        for scenario in [args.scenario] if args.scenario else ('accept','reject','no_receipt'):
            await check(raw,scenario,args.size,sel,verbose=args.verbose)


if __name__=='__main__':
    asyncio.run(main())
