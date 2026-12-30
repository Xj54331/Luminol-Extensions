"""Replay wide-stop and AF with the actual plugin on an emulated camera.
No access to a real camera or card. The lens inputs are synthetic.
"""
import test_arm as m

put, get, call = m.put, m.get, m.call
ready, kind, special = 0x08AA9558, 0x08E21D20, 0x08AAA614
for a in (ready, special):
    if not any(lo <= a <= hi for lo,hi,_ in m.u.mem_regions()):
        m.u.mem_map(a & ~4095,4096)
assert call(m.register,m.ctx)==0
call(m.ready,m.ctx)
m.setmode(1)
m.setval('target_pct',150)
main, alt, whole, ret = [m.arg+i for i in (0x400,0x500,0x600,0x700)]
info, legacy = m.arg+0x900, m.arg+0xa00
def select(path, lo=20, hi=60):
    put(0x08e21c60,1)
    put(ready, int(path!=4))
    put(kind,{1:0,2:1,3:2,4:0,5:2}[path])
    put(special,int(path==5),1)
    put(m.obj+4,main)
    put(m.lens+0x4e4,alt)
    put(m.obj+0x50,whole)
    put(m.obj+8,info)
    put(m.obj+0x54,legacy)
    for a,b in ((main+10,main+12),(alt+10,alt+12),(m.lens+0x4f2,m.lens+0x4f0),(whole,whole+2)):
        put(a,768,2)
        put(b,2048,2)
    for a,b,k in ((info+0x48,info+0x4a,10),(legacy+0x48,legacy+0x4a,1),(m.lens+0xa82,m.lens+0xa80,1)):
        put(a,lo*k,2)
        put(b,hi*k,2)
def values(a,b,c,d):
    for address,v in zip((main+14,alt+6,m.lens+0x4ee,whole+16),(a,b,c,d)):
        put(address,v,2)
def sample():
    m.now+=200
    out=[call(m.active[i],m.arg) for i in range(4)]
    m.desc(6000,4000)
    out.append(m.jpeg[-1][2])
    call('hz_hud_render',0,960,640)
    return out,m.text[-1]
select(4)
print('Stationary 20 mm: V2.90 selected source #4. Only inactive #1 drifts.')
errors=0
for x in (600,400,200,210,240,300,400,500,600,600):
    values(x,600,600,20)
    out,txt=sample()
    errors+=int(out!=[1024]*5 or txt!='HZ 20mm 1.00x')
    print('inactive',x/10,'LV/box/shared/AF/JPEG',out,txt)
assert not errors,(errors,'active optical wide-stop was lost')
for route in (1,4):
    select(route)
    for rec in (0,1):
        put(m.movie,rec,1)
        for x,want in ((600,1536),(510,1420),(400,1280),(210,1030),(205 if route==1 else 200,1024)):
            values(x if route==1 else 580,600,600,x//10 if route==4 else 60)
            assert sample()[0]==[want]*5
        for j in range(300):
            drift=200+(j*17)%401
            values(200+j%10 if route==1 else drift,drift,drift,20 if route==4 else 60)
            put(main+16,j*1137)
            put(whole+20,j*3315)
            out,txt=sample()
            assert out==[1024]*5 and txt=='HZ 20mm 1.00x',(route,rec,j,txt,out)
        print('PASS 60 s wide hold after tele, route',route,'REC',rec,'inactive lens + focus fields moving')
        put(m.movie,0,1)
select(1)
m.setval('target_pct',300)
for x,q in ((600,3072),(209,1042),(205,1024),(206,1024),(209,1024),(210,1049),
            (209,1042),(205,1024),(209,1024),(250,1280),(200,1024)):
    values(x,600,600,60)
    out,txt=sample()
    assert out==[q]*5,(x,q,out,txt)
    if q==1024: assert txt=='HZ 20mm 1.00x'
values(209,600,600,60)
assert sample()[0]==[1024]*5
call('hz_fmt_telemetry',0,ret,64)
assert bytes(m.u.mem_read(ret,64)).startswith(b'E 20.9mm [20-60] 1.00x')
values(210,600,600,60)
assert m.ratio()==1049
values(209,600,600,60)
m.setmode(0)
m.setmode(1)
assert sample()[0]==[1024]*5
m.setval('target_pct',150)
print('PASS 20.5 mm lock, 20.9 mm hysteresis, 21.0 mm release, raw diagnostics, OFF reset')
select(4)
values(580,600,600,200)
assert sample()[0]==[1024]*5
values(580,600,600,400)
assert sample()[0]==[1280]*5
select(4,20,200)
values(1400,600,600,200)
assert sample()[0]==[1024]*5 and 'BYPASS' in m.text[-1]
print('PASS legacy pre/post conversion, ambiguous legacy units bypassed')
for route in (2,3,5):
    select(route)
    for x in range(200,601,50):
        values(x,x,200,x//10)
        assert sample()[0]==[1024]*5 and 'BYPASS' in m.text[-1]
for address,v,size in ((m.obj+4,0,4),(m.obj+8,0,4),(m.obj+8,0x0f,4),(0x08e21c60,0,4),
                       (m.lens+0xa82,24,2),(m.lens+0xa80,105,2),(info+0x48,0,2),
                       (main+14,0,2),(main+14,199,2),(main+14,601,2)):
    select(1)
    values(600,500,500,50)
    put(address,v,size)
    assert sample()[0]==[1024]*5 and 'BYPASS' in m.text[-1]
print('PASS manual/profile reports, disconnect, stale ranges and lens swaps do not command AF or JPEG zoom')
select(1)
put(info+0x48,206,2)
values(210,600,600,60)
assert sample()[0]==[1024]*5
values(600,600,600,60)
m.now+=60000
assert sample()[0]==[1536]*5
assert m.state('active_q10')==1536
values(206,600,600,60)
call('hz_hud_render',0,960,640)
assert m.text[-1]=='HZ 21mm 1.00x' and m.state('active_q10')==1536
assert m.ratio()==1024
print('PASS non-integer endpoint, tele hold, HUD does not write capture state')
m.stock=1280
assert m.ratio()==1280 and call(m.active[3],m.arg)==1280
m.stock=1024
m.setmode(0)
assert not m.active
buf=m.arg+0xc00
call('hz_fmt_telemetry',0,buf,64)
assert bytes(m.u.mem_read(buf,64)).split(b'\0')[0].startswith(b'E 20.6mm [20-60] 1.00x')
assert not m.active
print('PASS factory crop preserved, lens diagnostics in OFF mode install no hooks')
