"""Build the isolated GPL-3.0-only sample invitation plugin with SDK gates intact."""
import sys, os, struct, hashlib, zlib
from pathlib import Path
from datetime import datetime,timezone
from elftools.elf.elffile import ELFFile
import build_crypto
root = Path(__file__).resolve().parent
sdk = Path(sys.argv[1]).resolve()
sys.path.insert(0,str(sdk/'tools'))
os.chdir(sdk)
import build_devkit as dk
work=root/'build'
mods=root/'mods'
for d in (work,mods): d.mkdir(exist_ok=True)
from make_sample import ensure_sample
sample=ensure_sample()
data=sample.read_bytes()
if len(data)!=12246 or hashlib.sha256(data).hexdigest()!='f6c1c47202f3723a3aca7c767373b1964828710fbdb2a0e2f65eb9be856f1829':
    raise ValueError('Wrong fixed synthetic fixture')
def array(b):
    return '{\n'+',\n'.join(','.join(str(c) for c in b[i:i+28]) for i in range(0,len(b),28))+'\n}'
epoch=int(os.environ.get('SOURCE_DATE_EPOCH',datetime.now(timezone.utc).timestamp()))
(work/'sample.h').write_text('static const uint8_t photo_sample[]='+array(data)+';\n#define LS_BUILD_MS '+str(epoch*1000)+'ULL\n',encoding='ascii')
orig=dk.compile_and_link
def linked(arm,srcs,*args,**kwargs):
    kwargs['extra_cflags'] += build_crypto.flags()+['-I'+str(work)]
    return orig(arm,srcs+build_crypto.sources(),*args,**kwargs)
dk.compile_and_link=linked
dk.build_s5p_plugin(None,root/'lumishr.c',sdk/'sdk/include/generated/s5_plugin.ld',work,mods)
file=mods/'lumishr.s5p'
b=bytearray(file.read_bytes())
magic,abi,entry,n,bss,k,crc,flags=struct.unpack_from('<8I',b)
assert magic==0x33503553 and abi==3 and entry&1 and entry<n and not flags
assert len(b)==32+n+k*4 and zlib.crc32(b[32:])==crc and b.count(data)==1
# Embed a digest of this plugin's original linked executable text only.
with (work/'plg_lumishr.elf').open('rb') as ef:
    elf=ELFFile(ef)
    text=elf.get_section_by_name('.text').data()
    offset=elf.get_section_by_name('.symtab').get_symbol_by_name('ls_executable_id')[0]['st_value']
    assert offset>=len(text) and offset+32<=n
    assert b[32+offset:64+offset]==b'LS04'+bytes(28)
    b[32+offset:64+offset]=hashlib.sha256(text).digest()
struct.pack_into('<I',b,24,zlib.crc32(b[32:]))
file.write_bytes(b)
assert file.read_bytes()==b
print('PASS S5P3/CRC/fixture, size',len(b),'loaded',n+bss,'SHA256',hashlib.sha256(b).hexdigest())
