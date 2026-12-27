from pathlib import Path
from itertools import product
import sys,struct,zlib,hashlib,json
import numpy as np
def order(t):
    edge=tuple(x==8 for x in t)
    return tuple(x%2 for x in t),sum(edge),tuple(not x for x in edge),t
# Hardware bank order per Enhanced tools/lut.py, MIT.
grid=np.array(sorted(product(range(9),repeat=3),key=order))*32
def decode(x,r,b):
    y,u,v=x.T;R=y+(2-2*r)*(v-128);B=y+(2-2*b)*(u-128)
    return np.stack([R,(y-r*R-b*B)/(1-r-b),B],1)
def encode(x,r,b):
    R,G,B=x.T;y=r*R+(1-r-b)*G+b*B
    return np.stack([y,128+(B-y)/(2-2*b),128+(R-y)/(2-2*r)],1)
def sample(a,x,scale):
    f=np.clip(x,0,255)*scale
    q=np.minimum(f.astype(int),len(a)-2)
    t=f-q
    if scale in (1/16,1/8):t=np.where(q==len(a)-2,t/(1-scale),t)
    y=np.zeros_like(x,dtype=float)
    for d in product(range(2),repeat=3):
        w=np.where(d,t,1-t).prod(1)
        y+=w[:,None]*a[tuple((q+d).T[::-1])]
    return y
def load(p):
    data=p.read_bytes()
    if p.suffix=='.S5L':
        magic,v,flags,crc,name,meta=struct.unpack_from('<4sIII24s24s',data)
        assert magic==b'S5L1' and v==1 and flags in [3,5] and meta[-1] in (0,2)
        assert zlib.crc32(data[64:])==crc
        size=17 if flags==3 else 33
        a=np.frombuffer(data[3008:],np.uint8).reshape(size,size,size,4)[:,:,:,:3].astype(float)
        def lut(x):
            return decode(sample(a,encode(x,.299,.114),(size-1)/256),.299,.114).clip(0,255)
        return name.split(b'\0')[0].decode().removesuffix(' 33'),lut,size
    rows=[]
    for line in data.decode('utf-8-sig').splitlines():
        s=line.partition('#')[0].strip()
        if not s or s.startswith('TITLE'):continue
        if s.startswith('LUT_3D_SIZE'):size=int(s.split()[1]);continue
        if s.startswith('DOMAIN_'):
            assert list(map(float,s.split()[1:]))==[float('MAX' in s)]*3;continue
        rows.append(list(map(float,s.split())))
    assert size in (17,33)
    a=np.array(rows).reshape(size,size,size,3)*255
    assert np.isfinite(a).all()
    return p.stem,lambda x:sample(a,x,(size-1)/255).clip(0,255),size
def table(lut):
    raw=decode(grid,.2126,.0722)
    rgb=raw.clip(0,255)
    # Extend RGB changes outside the gamut, avoiding saturation loss for a neutral LUT.
    output=lut(rgb)
    dst=grid+encode(output,.2126,.0722)-encode(rgb,.2126,.0722)
    # A monochrome source must remain neutral even at out-of-gamut grid vertices.
    if np.max(np.ptp(output,axis=1))<1e-6:
        dst[:,1:]=128
    return np.rint(dst).clip(0,255).astype(int)
def packfile(root):
    files=[root/f"{i:02}.cube" for i in range(1,21)]
    manifest=[];rows=[];names=[]
    for f in files:
        _,lut,size=load(f);name=f.stem+" Normal"
        t=table(lut)
        names.append(name);rows.append(t)
        manifest.append(dict(file=f.name,grid=size,name=name,sha256=hashlib.sha256(f.read_bytes()).hexdigest()))
    assert len(set(names))==20
    def array(a):return ',\n'.join('{' + ','.join(map(str,t))+'}' for t in a)
    s='static const char *const names[]={'+','.join(json.dumps(x,ensure_ascii=False) for x in names)+'};\n'
    s+='static const uint16_t points[729][3]={\n'+array(grid)+'};\n'
    s+='static const uint8_t colors[20][729][3]={\n'+',\n'.join('{\n'+array(t)+'}' for t in rows)+'};\n'
    Path('bank.inc').write_text(s,encoding='utf8')
    Path('manifest.json').write_text(json.dumps(manifest,ensure_ascii=False,indent=2),encoding='utf8')
    np.save('bank.npy',np.array(rows))
    assert np.array_equal(table(lambda x:x),grid.clip(0,255))
    print('Converted',len(rows),'max changes at mid gray',np.max(abs(np.array(rows)[:,list(map(tuple,grid)).index((128,128,128))]-128),axis=0))
if __name__=='__main__':packfile(Path(sys.argv[1]))
