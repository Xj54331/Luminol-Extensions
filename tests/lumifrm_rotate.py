exec(open('tests/lumifrm_arm.py',encoding='utf8').read().split('def axis(')[0])
def sample(m,p,nv=0):
    pose(p)
    for addr in (Y,C):u.mem_write(addr,bytes([93 if addr==Y else 0])*size)
    run(m,2,nv)
    a,b=[np.frombuffer(u.mem_read(addr,size),dtype=np.uint8).reshape(4000,S) for addr in (Y,C)]
    assert (a[:,6000:]==93).all() and not b[:,6000:].any()
    h=4000 if nv else 2000
    assert not b[h:].any()
    return tuple(np.rot90(t,[0,1,-1,2,0][p]) for t in (a[:,:6000],b[:h,:6000].reshape(h,3000,2)))
for m in range(1,8 if custom else 7):
    ref,c=sample(m,0)
    for p in (1,2,3):
        img,uv=sample(m,p)
        if p==3:
            assert np.array_equal(ref,img) and np.array_equal(c,uv),(m,p)
        elif m<=4:
            bg=[0,255,0,255,10][m]
            assert (img[300:5700,200:3800]==93).all()
            assert (img[:298]==bg).all() and (img[:,0:198]==bg).all() and (img[:,3802:]==bg).all()
            for left,right,shift in [(120,1100,100),(1200,2800,1000),(2900,3900,1900)]:
                assert np.array_equal(img[-204:-96,left:right],ref[3846:3954,left+shift:right+shift]),(m,p)
            if m==4:
                assert np.array_equal(uv[-102:-48,60:550],c[1923:1977,110:600])
                assert np.count_nonzero(c)==np.count_nonzero(uv)
            else:assert not uv.any()
        else:
            assert (img[:-340]==93).all()
            target=np.full((340,4000),93,dtype='uint8')
            if m==6:
                target[:,:1000]=ref[-340:,:1000];target[:,-1000:]=ref[-340:,-1000:]
                assert np.array_equal(uv[-170:,-500:],c[-170:,-500:])
                assert np.count_nonzero(uv)==np.count_nonzero(c)
            else:
                target[:]=ref[-340:,1000:5000]
                assert not uv.any()
            assert np.array_equal(target,img[-340:]),(m,p)
    print('PASS 4 orientations, NV12, mode',m,flush=True)
for m in [4,6]:
    for p in [1,2]:
        img,uv=sample(m,p,1)
        assert np.count_nonzero(uv)>1000
        if m==4:assert (uv[-98:-52,200:214]==[226,90]).all()
        else:assert not uv[:-130].any() and not uv[:,:2800].any()
print('PASS NV16 rotated chroma')
last=7 if custom else 5
ref,_=sample(last,0)
assert np.array_equal(ref,sample(last,4)[0])
call(syms['set'],syms['follow'],0)
assert np.array_equal(ref,np.rot90(sample(last,1)[0],-1))
print('PASS fallback and disabled rotation')
