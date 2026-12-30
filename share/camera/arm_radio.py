# SPDX-License-Identifier: GPL-3.0-only
"""Exercise ARM radio callbacks against a synthetic HCI/ATT central only.
No hardware, real network, saved identities, Bluetooth or actual SD card.
File protocol, trust and consent test cases live above this fixture.
"""
import argparse
import hashlib
import struct
import uuid as uuidlib
from collections import deque

import arm_panel
from arm_panel import f

RX = f.SCRATCH + 0x3000
HANDLE = 0x35
VALUE = 0x12
UUID_SUFFIX = bytes.fromhex('90354ec4bbc45650')
LINK_UUID = bytes.fromhex('71f50002') + UUID_SUFFIX
APP_UUID = bytes.fromhex('71f50001') + UUID_SUFFIX
SERVICE = bytes.fromhex('71f50003') + UUID_SUFFIX + bytes.fromhex('00000001')
CHAR = bytes.fromhex('71f50004') + UUID_SUFFIX + bytes.fromhex('00000001')


class Camera(arm_panel.Camera):
    """Public helpers are synchronous, with no sleeps or real radio."""
    radio = True

    def __init__(self, raw, remote=None, verbose=False, *, data=None, fs=True,
                 kv=None, ap=False, credits=4):
        self.kv = {} if kv is None else kv
        self.kv_flushes = 0
        self.fail_flush = False
        self.ap = ap
        self.ap_req = None
        self.ap_calls = []
        self.net_refs = int(ap)
        self.bt_refs = 0
        self.bt_error = 0
        self.bt_cb = None
        self.ready = False
        self.linux = ap
        self.scanning = self.connected = False
        self.adv_token = None
        self.qr_visible = False
        self.qr_events = []
        self.qr_draws = []
        self.disconnects = 0
        self.budget = credits
        self.outgoing = deque()
        self.inflight = 0
        self.fragments = 0
        self.tx_pdu = bytearray()
        self.mtu = 23
        self.power_calls = []
        self.init_hci = False
        self.events = deque()
        super().__init__(raw,remote,verbose,data=data,fs=fs)
        for s in (b'BT3 ',b'KV3 ',b'LSQ1'):
            assert int.from_bytes(s,'little') in self.tables, 'radio fixture services missing'
        assert not self.power_calls and not self.ap_calls and not self.bt_cb
        self._shm()

    def _shm(self):
        # Keep the synthetic entropy slot intact while changing readiness.
        self.u.mem_write(f.SHM+8, struct.pack('<IIII16s',self.net_refs>0,
            self.linux,self.ap,f.AP if self.ap else 0,b'ap0' if self.ap else b''))

    def net_status(self):
        return struct.pack('<BBBBI8x16s',self.net_refs>0,self.linux,self.ap,
                           len(self.streams),f.AP if self.ap else 0,b'ap0' if self.ap else b'')

    def bt_status(self):
        return struct.pack('<BBBB6sBBiII',bool(self.bt_refs),self.ready,
                           self.scanning,self.adv_token is not None,b'\0'*6,0,0,self.bt_error,0,0)

    def dispatch(self,name,off,a,b,c,d):
        u=self.u
        sp=u.reg_read(f.UC_ARM_REG_SP)
        if name=='KV3 ':
            if off==8:return 2
            if off==68:
                self.kv_flushes+=1
                return -6 if self.fail_flush else 0
            assert a==2
            key=self.string(b)
            if off==48:
                if key not in self.kv:return -2
                raw=self.kv[key]
                outlen=self.rd(sp)
                if outlen:self.wr(outlen,len(raw))
                if len(raw)>d:return -5
                u.mem_write(c,raw)
                return 0
            if off==52:
                assert d<=256
                self.kv[key]=bytes(u.mem_read(c,d))
                return 0
            if off==60:
                if key not in self.kv:return -2
                del self.kv[key]
                return 0
        if name=='NET3':
            if off==8:
                assert a in (0,1)
                self.net_refs+=1 if a else -1
                assert 0<=self.net_refs<=1
                self.power_calls.append(('net',a))
                if not a:
                    assert not self.bt_refs and not self.bt_cb
                    self.linux=self.ap=False
                self._shm()
                return 0
            if off==12:return int(bool(self.net_refs))
            if off==16:
                u.mem_write(a,self.net_status())
                return 0
            if off==84:
                req=bytes(u.mem_read(a,104))
                self.ap_calls.append(req[0])
                assert req[0] in (0,1)
                if req[0]:
                    assert self.net_refs and self.linux and not self.ap
                    self.ap_req=req
                self.ap=bool(req[0])
                self._shm()
                return 0
        if name=='LSQ1':
            if off==8:
                assert a in (0,1)
                self.qr_events.append(a)
                self.qr_visible=bool(a and self.ap)
                return -1 if a and not self.ap else 0
            if off==12:
                assert self.qr_visible and self.rendering
                assert a<=738 and b<=418
                self.qr_draws.append((a,b))
                return 0
        if name=='BT3 ':
            if off==8:
                assert self.net_refs and self.bt_cb and self.linux and a in (0,1)
                self.power_calls.append(('bt',a))
                if a:
                    assert b==1 and not self.bt_refs
                    self.bt_refs=1
                    self.init_hci=True
                else:
                    assert self.bt_refs
                    self.bt_refs=0
                    self.ready=self.connected=self.scanning=self.init_hci=False
                    self.adv_token=None
                    self.mtu=23
                    self.inflight=0
                    self.tx_pdu.clear()
                    self.outgoing.clear()
                    self.events.clear()
                return 0
            if off==12:
                u.mem_write(a,self.bt_status())
                return 0
            if off==16:
                assert not self.bt_cb and a&1 and self.net_refs
                self.bt_cb=(a,b)
                return 0  # deliberately exercise valid callback handle zero
            if off==20:
                assert self.bt_cb and a==0
                self.bt_cb=None
                return 0
            if off==24:
                assert self.ready and b<=264
                self._tx(bytes(u.mem_read(a,b)))
                return 0
            if off==28:
                assert self.ready and not self.scanning and self.adv_token is None
                assert (a,b,c,d)==(1,60,30,0)
                self.scanning=True
                return 0
            if off==32:
                assert self.scanning
                self.scanning=False
                return 0
            if off==40:
                assert self.adv_token is not None
                self.adv_token=None
                return 0
            if off==44:
                assert self.ready and not self.scanning and not self.connected
                assert a==1 and b==100 and d==21
                ad=bytes(u.mem_read(c,d))
                assert ad[:5]==bytes([2,1,6,17,7]) and ad[5:][::-1][:12]==LINK_UUID
                self.adv_token=int.from_bytes(ad[5:9],'little')
                assert self.adv_token
                return 0
        return super().dispatch(name,off,a,b,c,d)

    def _tx(self,p):
        if p[0]==1:
            if p[1:4]==b'\x06\x04\x03':
                assert self.connected and int.from_bytes(p[4:6],'little')==HANDLE
                self.disconnects+=1
                self.connected=False
                return
            assert p[1:3]==b'\x1b\x20'
            return
        assert self.connected and p[0]==2
        hf,n=struct.unpack_from('<HH',p,1)
        assert hf&4095==HANDLE and len(p)==n+5 and 0<n<=27
        assert (hf>>12)==int(bool(self.tx_pdu))
        self.fragments+=1
        self.inflight+=1
        assert self.inflight<=self.budget
        self.tx_pdu.extend(p[5:])
        length,cid=struct.unpack_from('<HH',self.tx_pdu)
        assert cid==4 and len(self.tx_pdu)<=length+4
        if len(self.tx_pdu)==length+4:
            self.outgoing.append(bytes(self.tx_pdu[4:]))
            self.tx_pdu.clear()

    def emit(self,kind,p):
        assert self.bt_cb and self.bt_refs and 0<len(p)<=264
        self.u.mem_write(RX,bytes(p))
        self.call(*self.bt_cb,kind,RX,len(p))
        self.u.mem_write(RX,b'\x00'*len(p))

    def _advance_radio(self):
        if self.net_refs:
            self.linux=True
            self._shm()
        if self.init_hci:
            self.init_hci=False
            self.ready=not self.bt_error
            if self.ready:self.emit(3,bytes([4,14,7,1,2,32,0,27,0,self.budget]))
            self.emit(1,self.bt_status())

    def tick(self,ms=80):
        self._advance_radio()
        super().tick(ms)

    def radio_tick(self,ms=80):
        """One deterministic timer period, then pending deferred jobs and HUD."""
        self.tick(ms)
        for due,fn,arg in tuple(self.jobs):
            if due<=self.now:
                self.jobs.remove((due,fn,arg))
                self.call(fn,arg)
        self.draw()
        return self.texts

    def phone_ad(self,token=None,name='Xiaomi',uuid=None,*,rssi=-49,event=0,raw=None):
        assert self.scanning and self.ready
        if uuid is None:
            if isinstance(token,str):token=int(token,16)
            uuid=APP_UUID+int(token).to_bytes(4,'big')
        if isinstance(uuid,str):uuid=uuidlib.UUID(uuid).bytes
        assert len(uuid)==16
        if raw is None:raw=bytes([2,1,6,17,7])+uuid[::-1]
        assert 0<len(raw)<=31
        report=struct.pack('<6sBBbBBB32s31sx',bytes([2,0])+uuid[-4:],1,event,
                           rssi,0,len(raw),0,name.encode()[:31],raw)
        assert len(report)==76
        self.emit(2,report)

    def connect(self,mtu=185,*,token=None):
        assert self.adv_token is not None and not self.scanning and not self.connected
        if token is not None:assert token==self.adv_token
        self.adv_token=None
        self.connected=True
        link=struct.pack('<BBBBBHBB6sHHHB',4,62,19,1,0,HANDLE,1,1,b'\x02'*6,24,0,500,0)
        assert len(link)==22
        self.emit(3,link)
        if mtu is not None:self.negotiate(mtu)

    def negotiate(self,mtu=185):
        rsp=self.att(struct.pack('<BH',2,mtu))
        assert rsp==bytes([3,185,0])
        self.mtu=max(23,min(mtu,185))

    def disconnect(self):
        assert self.connected
        self.connected=False
        self.emit(3,bytes([4,5,4,0,HANDLE,0,19]))

    def att(self,p,*,reply=True):
        assert self.connected and not self.outgoing and not self.tx_pdu
        p=struct.pack('<HH',len(p),4)+p
        for i in range(0,len(p),27):
            part=p[i:i+27]
            self.emit(3,struct.pack('<BHH',2,HANDLE|(0x1000 if i else 0x2000),len(part))+part)
        for _ in range(16):
            if not self.inflight:break
            count=self.inflight
            self.inflight=0
            self.emit(3,struct.pack('<BBBBHH',4,19,5,1,HANDLE,count))
        assert not self.inflight and not self.tx_pdu and len(self.outgoing)==int(reply)
        return self.outgoing.popleft() if reply else None

    def read(self):
        rsp=self.att(bytes([10,VALUE,0]))
        assert rsp[0]==11 and len(rsp)<=self.mtu, ('unexpected ATT read',rsp[:1])
        return rsp[1:]

    def write(self,data):
        assert len(data)<=self.mtu-3
        rsp=self.att(bytes([18,VALUE,0])+data)
        assert rsp==b'\x13',('unexpected ATT write',rsp[:1])

    def radio_released(self):
        assert not self.scanning and not self.connected and not self.bt_cb
        assert not self.bt_refs and self.adv_token is None and not self.qr_visible
        assert not self.net_refs and not self.ap and not self.hud_visible
        assert not self.pending and not self.udp and not self.streams
