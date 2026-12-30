"""Offline C ↔ Python Lyra interoperability. Uses ephemeral local data only."""
from pathlib import Path
import ctypes as ct
import os
import secrets
import subprocess
import sys

import build_crypto

ROOT = Path(__file__).resolve().parent
sys.path.insert(0, str(ROOT.parent / 'vendor' / 'pinned' / 'Sources'))
from lyra_session import Agreement, AESGCM, fields, message


def bind(lib):
    b, n = ct.c_void_p, ct.c_uint
    for name, args in {
        'init': [b,b,n], 'pair': [b], 'fresh': [b,n], 'agree': [b,b],
        'seal': [b,b,n], 'unseal': [b,b,n], 'sample': [b,b,b,n],
        'clear_keys': [], 'finish': [],
    }.items():
        op = getattr(lib, name)
        op.argtypes = args
        op.restype = ct.c_int if args else None
    return lib


def interop(c):
    array = ct.create_string_buffer
    public, nonce = array(65), array(32)
    assert not c.fresh(nonce, 32) and not c.pair(public)
    assert not c.init(bytes(32), None, 0)
    assert c.init(secrets.token_bytes(32), b'LumiShare-interoperability', 25)
    for run in range(3):
        assert c.pair(public) and c.fresh(nonce, 32)
        incoming = Agreement()
        offer = fields(incoming.offer(responder=True))
        suite = fields(fields(fields(offer[8])[3])[1])
        assert c.agree(fields(suite[5])[2], nonce.raw + suite[2])
        left = message((1,1), (2,nonce.raw), (3,32), (4,2), (5,message((1,1),(2,public.raw))))
        packet = message((1,5), (2,6), (8, message((1,1),(2,message((1,left))))))
        right = incoming.finish(packet, responder=True)
        for size in (0,1,15,16,17,147,1001,1350):
            text = secrets.token_bytes(size)
            sealed, opened = array(size + 28), array(size)
            assert c.seal(sealed, text, size)
            assert right.decrypt(sealed.raw[:12], sealed.raw[12:], None) == text
            iv = secrets.token_bytes(12)
            reply = iv + right.encrypt(iv, text, None)
            assert c.unseal(opened, reply, len(reply)) and opened.raw == text
        key, plain, sample = secrets.token_bytes(16), secrets.token_bytes(12400), array(12428)
        assert c.sample(key, sample, plain, len(plain))
        assert AESGCM(key).decrypt(sample.raw[:12], sample.raw[12:], None) == plain
        assert not c.sample(key, sample, plain, 12401)
        assert c.unseal(opened, reply, len(reply)) and opened.raw == text
        if run == 1:
            corrupted = reply[:-1] + bytes([reply[-1] ^ 1])
            assert not c.unseal(opened, corrupted, len(corrupted))
            assert opened.raw == bytes(size) and not c.seal(sealed, text, size)
        c.clear_keys()
        assert not c.seal(sealed, text, size) and not c.unseal(opened, reply, len(reply))
    c.finish()
    assert not c.pair(public) and not c.fresh(nonce, 32)
    print("PASS BearSSL ↔ Python Lyra, three fresh sessions, 24 bidirectional records, "
          "128-bit sample key, authentication failure, shutdown")


if __name__ == '__main__':
    if not __debug__:
        raise RuntimeError('Enable assertions')
    dll = ROOT / 'build' / 'crypto' / ('test_crypto.dll' if os.name=='nt' else 'test_crypto.so')
    dll.parent.mkdir(exist_ok=True, parents=True)
    if sys.argv[1:] != ['--skip-build']:
        tools = [sys.argv[1],'cc'] if len(sys.argv) > 1 else ['cc']
        subprocess.run([*tools,'-shared','-O1','-fPIC',*build_crypto.flags(),
                        ROOT / 'test_crypto.c',*build_crypto.sources(),'-o',dll], check=True)
    interop(bind(ct.CDLL(str(dll))))
