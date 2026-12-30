# SPDX-License-Identifier: GPL-3.0-only
"""Emulate a packaged S5 plugin. Sends only the compiled synthetic fixture to
testpeer on IPv4 loopback. All camera services, AP and mDNS are simulated.
Use a Python environment with Unicorn and the LumiShare lab packages.
"""
import argparse
import asyncio
import base64
from collections import deque
import hashlib
from pathlib import Path
import secrets
import socket
import struct
import sys
import time
import zlib
from types import SimpleNamespace

ROOT = Path(__file__).resolve().parent
sys.path[:0] = [str(ROOT.parent), str(ROOT.parent/'vendor'/'pinned'/'Sources')]
from unicorn import Uc, UC_ARCH_ARM, UC_MODE_THUMB, UC_HOOK_CODE
from unicorn.arm_const import (UC_ARM_REG_C1_C0_2, UC_ARM_REG_FPEXC, UC_ARM_REG_SP,
                                UC_ARM_REG_PC, UC_ARM_REG_LR, UC_ARM_REG_R0)
from testpeer import peer

if not __debug__:
    raise RuntimeError('Tests require assertions')
HOST = '127.0.0.1'
BASE, CTX, API = 0x100000, 0x200000, 0x201000
TABLES, STOP, SCRATCH = 0x202000, 0x203000, 0x204000
HEAP, STACK, SP = 0x300000, 0x500000, 0x50ff80
SHM, AP, PHONE = 0x87a00000, 0x0136a8c0, 0x0236a8c0
FIXTURE_SHA = 'f6c1c47202f3723a3aca7c767373b1964828710fbdb2a0e2f65eb9be856f1829'
SENTINEL = b'\xa5'*(SP-STACK)


def advertisement(port):
    # Fictional phone with a random local testpeer port and sharing enabled.
    info = bytes.fromhex('000001123456780101800a0301') + struct.pack('!H', port)
    rows = [b'mediumType=128', b'AppData='+base64.b64encode(info)]
    txt = b''.join(bytes([len(x)])+x for x in rows)
    return (struct.pack('!6H',0,0x8400,0,1,0,0)
            + b'\x0812345678\x0a_lyra-mdns\x04_udp\x05local\0'
            + struct.pack('!HHIH',16,1,120,len(txt)) + txt)


class Camera:
    def __init__(self, raw, remote, verbose=False):
        self.peer, self.verbose = remote, verbose
        self.visible, self.heap_enabled = True,True
        self.pending, self.jobs = deque(), []
        self.udp, self.streams, self.writers = {}, {}, {}
        self.items, self.tables, self.hooks = {}, {}, {}
        self.heap_size, self.dialog, self.local_socket = 0,None,None
        self.control_sends = self.tcp_bytes = self.queries = 0
        self.peak_heap = self.now = 0
        self.status = []
        self.u = u = Uc(UC_ARCH_ARM,UC_MODE_THUMB)
        u.reg_write(UC_ARM_REG_C1_C0_2,0xf00000)
        u.reg_write(UC_ARM_REG_FPEXC,0x40000000)
        magic,abi,entry,size,bss,count,crc,flags = struct.unpack_from('<8I',raw)
        assert magic==0x33503553 and abi==3 and entry&1 and entry<size and not flags
        assert zlib.crc32(raw[32:])==crc and len(raw)==32+size+4*count
        assert 0<size+bss<=0x80000 and count<=4096
        self.limit=BASE+size
        image=bytearray(raw[32:32+size])
        for off, in struct.iter_unpack('<I',raw[32+size:]):
            assert not off%4 and off+4<=size
            value,=struct.unpack_from('<I',image,off)
            assert value<=size+bss
            struct.pack_into('<I',image,off,BASE+value)
        for addr,length in [(BASE,(size+bss+4095)&~4095),(CTX,0x8000),(STACK,65536),(SHM,4096)]:
            u.mem_map(addr,length)
        u.mem_write(BASE,bytes(image))
        u.mem_write(STACK,SENTINEL)
        u.mem_write(SHM,struct.pack('<6I16s',0x544e3553,2,1,1,1,AP,b'ap0'))
        self.wr(SHM+100,1)
        u.mem_write(SHM+104,secrets.token_bytes(32))
        services=('UI3 ','SYS3','NET3','SCH3','HEP3')
        if getattr(self,'fs',None) is not None:
            services+=('FS3 ',)
        if getattr(self,'panel',False):
            services+=('KEY3',)
        if getattr(self,'radio',False) is True:
            services+=('BT3 ','KV3 ','LSQ1')
        for i,svc in enumerate(services):
            table=TABLES+256*i
            self.tables[int.from_bytes(svc.encode(),'little')]=table
            self.wr(table,2 if svc in ('UI3 ','SYS3','FS3 ') else 1)
            table_size=60 if svc=='FS3 ' else 256
            self.wr(table+4,table_size)
            for off in range(8,table_size,4):
                pc=API+256*(i+1)+off
                self.wr(table+off,pc|1)
                self.hooks[pc]=(svc,off)
        u.hook_add(UC_HOOK_CODE,self.service,begin=API,end=API+256*(len(services)+1))
        self.wr(CTX,3);self.wr(CTX+16,API|1)
        self.now=1000
        self.desc=self.call(BASE+entry)
        assert self.rd(self.desc)==0x33443553
        assert self.call(self.rd(self.desc+16),CTX)==0
        assert not self.udp and not self.pending and not self.streams and not self.control_sends
        assert {1,2,4,8}.issubset(self.items)

    def rd(self,p):
        return int.from_bytes(self.u.mem_read(p,4),'little')

    def wr(self,p,v):
        self.u.mem_write(p,struct.pack('<I',v))

    def string(self,p):
        return bytes(self.u.mem_read(p,96)).split(b'\0')[0].decode()

    def call(self,fn,*args):
        assert BASE<=fn<self.limit and fn&1,hex(fn)
        u=self.u
        u.reg_write(UC_ARM_REG_SP,SP)
        u.reg_write(UC_ARM_REG_LR,STOP|1)
        for i,arg in enumerate(args):
            if i<4:u.reg_write(UC_ARM_REG_R0+i,arg)
            else:self.wr(SP+4*(i-4),arg)
        u.emu_start(fn,STOP,timeout=4000000)
        assert u.reg_read(UC_ARM_REG_PC)==STOP and u.reg_read(UC_ARM_REG_SP)==SP
        return u.reg_read(UC_ARM_REG_R0)

    def offset(self,ident,k):
        return self.rd(self.items[ident]+k)

    def display(self,ident):
        self.call(self.offset(ident,56),self.offset(ident,40),SCRATCH,64)
        return self.string(SCRATCH)

    def action(self,ident):
        self.call(self.offset(ident,52),self.offset(ident,40))

    def service(self,u,pc,_size,_data):
        a,b,c,d=(u.reg_read(UC_ARM_REG_R0+i) for i in range(4))
        if pc==API:
            # FS3 is optional. Existing fixture-only tests have no filesystem.
            assert (a in self.tables or a in (0x20335346,0x3359454b,0x3157534c,0x20335442,0x2033564b,0x3151534c)) and b in (1,2)
            result=self.tables.get(a,0)
        else:
            name,off=self.hooks[pc]
            result=self.dispatch(name,off,a,b,c,d)
        u.reg_write(UC_ARM_REG_R0,result&0xffffffff)
        u.reg_write(UC_ARM_REG_PC,u.reg_read(UC_ARM_REG_LR))

    def dispatch(self,name,off,a,b,c,d):
        u=self.u
        if name=='UI3 ':
            if off==32:return 42
            if off==44:
                assert a==42
                ident=self.rd(b+4)&0xffff
                assert ident and ident not in self.items
                self.items[ident]=b
                return ident
            if off==80:return int(self.visible)
            if off==108:return a
            if off==72:
                assert self.rd(a+12) and not self.dialog
                self.dialog=(self.rd(a+24),self.rd(a+20))
                return 0
            if off in (60,68,104):return 0
        elif name=='SYS3':
            if off==24:return self.now
            if off==36:
                u.mem_write(c,hashlib.sha256(bytes(u.mem_read(a,b))).digest())
                return 0
        elif name=='HEP3':
            if off==8:
                assert not self.heap_size and 0<a<=65536 and (not b or HEAP%b==0)
                if not self.heap_enabled:return 0
                self.heap_size=a
                self.peak_heap=max(self.peak_heap,a)
                u.mem_map(HEAP,(a+4095)&~4095)
                return HEAP
            if off==12:
                assert a==HEAP and self.heap_size
                assert not any(self.u.mem_read(HEAP,self.heap_size)), 'transfer buffer not cleared'
                u.mem_unmap(HEAP,(self.heap_size+4095)&~4095)
                self.heap_size=0
                return 0
        elif name=='SCH3' and off==20:
            assert c and len(self.jobs)<32
            self.jobs.append((self.now+a,c,d))
            return 0
        elif name=='NET3':
            if off==16:
                u.mem_write(a,struct.pack('<II8x16s',0x10101|(len(self.streams)<<24),AP,b'ap0'))
                return 0
            if off==28:
                assert a==PHONE and 1024<=b<=65535
                cid=next(x for x in range(8,12) if x not in self.streams)
                self.streams[cid]=(c,d)
                self.pending.append(('connect',cid,b))
                return cid
            if off==32:
                assert a in self.streams and a in self.writers and c<56*1024
                self.pending.append(('write',a,bytes(u.mem_read(b,c))))
                return c
            if off==36:
                assert a in self.streams
                del self.streams[a]
                self.pending.append(('close',a,None))
                return 0
            if off==44:
                assert a in (0,5353) and not b
                uid=next(i for i in range(6) if i not in self.udp)
                self.udp[uid]=(c,d,a or 54000+uid)
                return uid
            if off==48:
                n=self.rd(u.reg_read(UC_ARM_REG_SP))
                assert a in self.udp and 0<n<=4088
                blob=bytes(u.mem_read(d,n))
                if b==AP:
                    assert c==self.udp[a][2]
                    self.pending.append(('echo',a,(c,blob)))
                elif b==PHONE and c==5353 and blob[12:].startswith(b'\x0a_lyra-mdns'):
                    self.queries+=1
                    self.pending.append(('dns',a,None))
                else:
                    assert b==PHONE and c==self.peer.port and self.queries>=2
                    self.control_sends+=1
                    self.pending.append(('send',a,blob))
                return n
            if off==52:
                assert a in self.udp
                del self.udp[a]
                return 0
            if off==56:return self.udp[a][2]
        raise AssertionError(f'Unmodeled service {name} offset {off}')

    def deliver(self,uid,ip,port,packet):
        callback,ctx,_=self.udp[uid]
        assert 0<len(packet)<=4088
        self.u.mem_write(SCRATCH,packet)
        self.call(callback,ctx,uid,5,ip,port,SCRATCH,len(packet))

    async def flush(self):
        while self.pending:
            kind,idx,data=self.pending.popleft()
            if kind=='echo':self.deliver(idx,AP,*data)
            if kind=='dns':self.deliver(idx,PHONE,5353,advertisement(self.peer.port))
            if kind=='send':
                assert self.local_socket.send(data)==len(data)
            if kind=='connect':
                _,writer=await asyncio.open_connection(HOST,data)
                self.writers[idx]=writer
                cb,ctx=self.streams[idx]
                self.call(cb,ctx,idx,1,0,0)
            if kind=='write':
                self.writers[idx].write(data)
                await self.writers[idx].drain()
                self.tcp_bytes+=len(data)
            if kind=='close':
                writer=self.writers.pop(idx)
                writer.close()
                await writer.wait_closed()

    async def step(self):
        # Simulate elapsed preflight time. Do not advance the deadlines for
        # network operations after the UDP query. arm_wait.py also steps the
        # actual ARM entry points manually at both edges of the interval.
        if (11 in self.items and self.udp and self.display(9)=='lshr.hold'
                and not getattr(self,'realtime',False) and self.queries==1
                and not getattr(self,'advanced_delay',False)):
            self.sim_offset=4750
            self.advanced_delay=True
        self.now=1000+int((time.monotonic()-self.start)*1000)+getattr(self,'sim_offset',0)
        for due,fn,ctx in tuple(self.jobs):
            if self.now>=due:
                self.jobs.remove((due,fn,ctx))
                self.call(fn,ctx)
        for uid,(cb,ctx,port) in tuple(self.udp.items()):
            if port!=5353 and self.local_socket is not None:
                for _ in range(16):
                    try:raw=self.local_socket.recv(8192)
                    except BlockingIOError:break
                    self.deliver(uid,PHONE,self.peer.port,raw)
                    if uid not in self.udp:break
        for cid,(cb,ctx) in tuple(self.streams.items()):
            if cid in self.writers:self.call(cb,ctx,cid,4,0,0)
        for uid,(cb,ctx,port) in tuple(self.udp.items()):
            self.call(cb,ctx,uid,4,0,0,0,0)
        await self.flush()
        status=self.display(2)
        if self.verbose and status=="lshr.running" and 9 in self.items:
            stage=self.display(9)
            if getattr(self,"last_stage",None)!=stage:
                print(self.now,stage,flush=True)
                self.last_stage=stage
        if not self.status or status!=self.status[-1]:
            self.status.append(status)
            if self.verbose:print(self.now,status,flush=True)
        await asyncio.sleep(.005)

    async def exercise(self,scenario):
        self.start=time.monotonic()
        self.call(self.offset(4,48),self.offset(4,40),2)
        assert self.display(4)=='.2'
        self.action(1)
        for _ in range(100):
            await self.step()
            if self.status[-1]=='lshr.found':break
        assert self.status[-1]=='lshr.found' and self.queries==1 and not self.control_sends
        self.action(8)
        if self.dialog:
            cb,ctx=self.dialog;self.dialog=None
            self.call(cb,ctx,1)
        expect={'accept':'lshr.done','reject':'lshr.deny','no_receipt':'lshr.nack'}[scenario]
        for _ in range(1200):
            await self.step()
            if self.status[-1]==expect:break
            if self.peer.task.done():self.peer.task.result()
            if time.monotonic()-self.start>10:break
        assert self.status[-1]==expect,(scenario,self.status)
        await asyncio.wait_for(self.peer.task,2)
        assert self.queries==2 and self.control_sends
        if scenario=='reject':assert not self.tcp_bytes and self.peer.received==b''
        else:
            sample=ROOT/'SAMPLE.JPG'
            original=sample.read_bytes()
            assert len(original)==12246 and hashlib.sha256(original).hexdigest()==FIXTURE_SHA
            assert self.peer.received==original and self.tcp_bytes>12246
        assert not self.udp and not self.streams and not self.writers and not self.heap_size
        self.action(8)
        assert self.display(2)=='lshr.first' and not self.udp
        stack=len(bytes(self.u.mem_read(STACK,len(SENTINEL))).lstrip(b'\xa5'))
        print(f'PASS ARM {scenario}: {expect}, plaintext={len(self.peer.received)}, '
              f'TCP bytes={self.tcp_bytes}, stack watermark={stack}, peak heap={self.peak_heap}',flush=True)


async def check_guards(raw):
    # All cases are confined to emulated services. Never create a socket.
    for case,expected in [
            ('missing','first'),('auto','choose'),('cancel','stop'),
            ('expired','expired'),('changed','changed'),('rng_off','entropy'),
            ('zero_seed','entropy'),('nomem','nomem'),('menu_exit','stop')]:
        camera=Camera(raw,SimpleNamespace(port=44440))
        camera.start=time.monotonic()
        if case in ('auto','missing'):
            camera.call(camera.offset(4,48),camera.offset(4,40),1 if case=='auto' else 2)
            camera.action(8)
        else:
            camera.call(camera.offset(4,48),camera.offset(4,40),2)
            camera.action(1)
            await camera.step()
            assert camera.display(2)=='lshr.found' and not camera.control_sends
            if case=='expired':camera.now+=50001
            if case=='changed':camera.peer.port+=1
            if case=='rng_off':camera.wr(SHM+100,0)
            if case=='zero_seed':camera.u.mem_write(SHM+104,bytes(32))
            if case=='nomem':camera.heap_enabled=False
            camera.action(8)
            if case=='cancel':camera.action(8)
            await camera.step()
            if 10 in camera.items and case not in ('expired','changed','cancel'):
                assert not camera.heap_size and not camera.control_sends
                # Advance the emulated monotonic clock, not wall time.
                camera.start-=0.300
                await camera.step()
            if case=='menu_exit':
                assert camera.heap_size and not camera.control_sends
                camera.visible=False
                await camera.step()
        assert camera.display(2)=='lshr.'+expected,(case,camera.display(2))
        assert not camera.udp and not camera.streams and not camera.heap_size
        assert not camera.pending and not camera.control_sends and not camera.tcp_bytes
    print('PASS ARM guards: no selection, automatic, cancel, expiry, endpoint change, '
          'missing/zero entropy, low memory, menu exit',flush=True)


async def run(raw,scenario,verbose):
    async with peer(scenario) as dev:
        cam=Camera(raw,dev,verbose)
        with socket.socket(socket.AF_INET,socket.SOCK_DGRAM) as sock:
            sock.bind((HOST,0));sock.connect((HOST,dev.port))
            sock.setblocking(False)
            cam.local_socket=sock
            try:await cam.exercise(scenario)
            finally:
                for writer in cam.writers.values():writer.close()


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--plugin',type=Path,default=ROOT/'mods'/'lumishr.s5p')
    parser.add_argument('--scenario',choices=['accept','reject','no_receipt'])
    parser.add_argument('--verbose',action='store_true')
    args=parser.parse_args()
    raw=args.plugin.read_bytes()
    print('S5P3 SHA256',hashlib.sha256(raw).hexdigest(),flush=True)
    if not args.scenario:asyncio.run(check_guards(raw))
    for scenario in ([args.scenario] if args.scenario else ['accept','reject','no_receipt']):
        asyncio.run(run(raw,scenario,args.verbose))


if __name__=='__main__':
    main()
