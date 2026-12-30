# SPDX-License-Identifier: GPL-3.0-only
"""Offline session interoperability. Run with LumiShare's lab Python.
No camera, network or personal data. Requires the pinned anDrop Python receiver.
"""
from pathlib import Path
import argparse
import asyncio
import ctypes as c
import secrets
import base64
import subprocess
import sys
import build_crypto as crypto

ROOT = Path(__file__).resolve().parent
BUILD = ROOT / 'build'
sys.path.insert(0, str(ROOT.parent/'vendor'/'pinned'/'Sources'))
from lyra_control import message, fields, envelope, unpack, ProtocolError
from lyra_receiver import Receiver
from lyra_express import choice,node
from lyra_session import LOCAL, EVERYONE, PHONE

if not __debug__:
    raise ValueError('Assertions must remain enabled')
DLL = BUILD/('test_session.dll' if sys.platform=='win32' else 'test_session.so')
N, P, Q = c.c_uint, c.c_void_p, c.c_uint64
MS = 1798545600123
DIGEST = bytes(range(32))


def library():
    api = c.CDLL(str(DLL))
    for func,ret,types in [
        ('test_single', None, [N]), ('test_begin', N, [P]), ('test_cleanup', None, []), ('test_remote', N, []),
        ('test_frame', N, [N,P,N,N,Q,P]), ('test_reply', N, [N,P,N]),
        ('test_ping', N, [P,N,P,N]), ('test_number', c.c_int, [P,N,N,P]),
        ('test_encode', N, [P,N,N,Q]),
    ]:
        fn = getattr(api,func)
        fn.restype=ret
        fn.argtypes=types
    return api


def basics(api):
    dest=c.create_string_buffer(1100)
    for tag in [1,2,31,32,64,128,2**29-1]:
        for value in [0,1,127,128,65535,2**32-1,2**32,2**63,2**64-1]:
            expected=message((tag,value))
            n=api.test_encode(dest,1100,tag,value)
            assert dest.raw[:n]==expected
            assert not api.test_encode(dest,n-1,tag,value)
            result=Q()
            assert api.test_number(expected,n,tag,c.byref(result))==1 and result.value==value
            assert api.test_number(expected*2,n*2,tag,c.byref(result))==-1
    for data in (b'\x08\x80',b'\x08\x80\x00',b'\x08'+b'\xff'*9+b'\x02',
                 b'\x08\x01\x10\x01\x10\x02', b'\x0a\0', b'\0', b'\x0f', b'\x0c',
                 b'\x08\x01\x12\x04ab',message((127,1),(127,0))):
        assert api.test_number(data,len(data),1,c.byref(Q()))==-1
    assert api.test_number(b'',0,1,c.byref(Q()))==0
    for data in (b'',b'keepalive',bytes(range(255))):
        req=envelope(9,message((2,4),(6,data)))
        reply=envelope(9,message((2,5),(7,data)))
        n=api.test_ping(req,len(req),dest,1100)
        assert dest.raw[:n]==reply
        assert not api.test_ping(req,len(req),dest,n-1)
        assert not api.test_ping(req,len(req)-1,dest,1100)
        assert not api.test_ping(reply,len(reply),dest,1100)
    print('PASS protobuf round trips, 64-bit boundaries, malformed/duplicate fields, keepalive and bounds')


class Rejected(Exception):
    pass


class Control:
    def __init__(self,api,medium,invalid_tag=False):
        self.invalid_tag=invalid_tag
        self.api=api
        self.phase=0
        self.medium=medium
        self.buf=c.create_string_buffer(1100)

    def frame(self,phase,cap=1100,digest=DIGEST):
        n=self.api.test_frame(phase,self.buf,cap,self.medium,MS,digest)
        return self.buf.raw[:n]

    def accept(self,payload):
        return self.api.test_reply(self.phase,payload,len(payload))

    async def read(self):
        self.phase+=1
        assert not self.frame(self.phase+1)
        if self.phase==4:
            assert not self.frame(4,digest=None)
            assert not self.frame(4,digest=bytes(32))
        out=self.frame(self.phase)
        assert out and not self.frame(self.phase)
        family,outer=unpack(out)
        if self.phase==1:
            assert family==9 and outer[1]==LOCAL-1
            info=fields(outer[3])
            assert (info[1],info[3],info[5])==(MS,self.medium,128)
            sender=fields(info[2])
            assert sender[5]==21 and sender[6]==b'LumiShare'
            assert len(bytes.fromhex(sender[2].decode('ascii')))==4
        else:
            assert family==17 and outer[3]==LOCAL and outer.get(4,0)==int(self.phase>=4)
            if self.phase==4:
                clear=self.peer.cipher.decrypt(outer[5][:12],outer[5][12:],None)
                service=fields(fields(clear)[2])
                identity=fields(service[3])
                assert (service[1],service[2],service[4],service[5],service[6])==(1,PHONE,EVERYONE,10000,128)
                assert identity[1]==2 and identity[2]==b'local.lumishare.s5'
                assert identity[3]==DIGEST.hex(':').upper().encode('ascii')
                assert identity[5]==bytes.fromhex('0100ffff0000001500030000000000040000ff00000600010000000101')
                if self.single:
                    assert set(identity)=={1,2,3,4,5,6}
                    assert identity[6]==1
                    assert identity[4]==base64.b64encode(choice(1,node(5,0,b""),node(1,1,b"\0")))+b"\0"
                else:assert set(identity)=={1,2,3,5}
        return out

    async def write(self,payload):
        assert not self.accept(payload[:-1]) and not self.accept(payload+b'\0')
        family,outer=unpack(payload)
        if self.phase==1:
            assert not self.accept(envelope(9,message((2,1))))
            wrong=256 if self.medium==128 else 128
            assert not self.accept(envelope(9,message((2,2),(4,message((3,wrong))))))
        else:
            def replace(**changed):
                modified=outer.copy()
                modified.update({int(k):v for k,v in changed.items()})
                return envelope(family,message(*modified.items()))
            assert not self.accept(replace(**{'1':0}))
            assert not self.accept(replace(**{'2':2}))
            assert not self.accept(replace(**{'4':int(self.phase!=4)}))
            if self.phase>2:
                assert not self.accept(replace(**{'1':2}))
            if self.phase==2:
                changed=message((1,5),(6,message((2,0))))
                assert not self.accept(replace(**{'5':changed}))
            if self.phase==4 and self.invalid_tag:
                invalid=outer[5][:-1]+bytes([outer[5][-1]^1])
                assert not self.accept(replace(**{'5':invalid}))
                raise Rejected()
        assert self.accept(payload), self.phase
        assert not self.accept(payload)
        assert self.api.test_remote()==(0 if self.phase==1 else outer[1])


async def scenario(api,mode,invalid_tag=False,single=False):
    assert api.test_begin(secrets.token_bytes(32))
    try:
        ctrl=Control(api,mode,invalid_tag)
        ctrl.single=single
        if single:api.test_single(1)
        ctrl.peer=Receiver(ctrl)
        steps=[]
        try:
            await ctrl.peer.accept_service(secrets.token_bytes(4),b'Local receiver',steps.append)
        except Rejected:
            assert invalid_tag and ctrl.phase==4 and steps[-1]=='service'
            print('PASS bad service tag rejected')
            return
        assert not invalid_tag
        assert steps==['sync','negotiation','agreement','service','ack','express']
        assert ctrl.phase==5 and not ctrl.frame(5)
        print('PASS S5 C session and pinned Python Receiver, through service ACK, medium',mode,'single',single)
    finally:
        api.test_cleanup()


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--zig')
    parser.add_argument('--cc',default='cc')
    parser.add_argument('--reuse',action='store_true')
    args=parser.parse_args()
    if not args.reuse:
        BUILD.mkdir(exist_ok=True)
        cc=[args.zig,'cc'] if args.zig else [args.cc]
        subprocess.run([*cc,'-shared','-O1',*(['-fPIC'] if sys.platform!='win32' else []),
                        *crypto.flags(),ROOT/'test_session.c',*crypto.sources(),'-o',DLL],check=True)
    api=library()
    basics(api)
    for mode in (128,256):
        asyncio.run(scenario(api,mode,single=True))
        asyncio.run(scenario(api,mode))
    asyncio.run(scenario(api,128,True))


if __name__=='__main__':
    main()
