from vlog import basis,samples,decode,encode,grid,sample,Path,sys,np,json,hashlib
styles=[f"{i} Log" for i in range(21,25)]
def cube(root,name):
    data=(root/(name[:2]+'.cube')).read_bytes()
    text=data.decode('utf-8-sig')
    rows=[];size=0
    for line in text.splitlines():
        s=line.partition('#')[0].strip()
        if not s or s.startswith('TITLE '):continue
        if s.startswith('LUT_3D_SIZE '):size=int(s.split()[1]);continue
        if s.startswith('DOMAIN_'):
            k,*v=s.split();assert k in ('DOMAIN_MIN','DOMAIN_MAX')
            assert list(map(float,v))==[float(k=='DOMAIN_MAX')]*3
            continue
        rows.append(list(map(float,s.split())))
    assert size==33 and len(rows)==33**3
    values=np.array(rows).reshape(33,33,33,3)
    assert np.isfinite(values).all()
    return values*255,hashlib.sha256(data).hexdigest()
def build(root):
    x=np.vstack([samples(3,18000),np.column_stack((np.linspace(32,240,768),np.full((768,2),128)))])
    a=basis(x);test=samples(61,4000);z=basis(test)
    gram=a.T@a;den=np.diag(gram)+.5
    base=np.load('base.npy');assert base.shape==(21,729,3)
    tables=list(base);stats=[]
    for name in styles:
        raw,digest=cube(root,name)
        # Direct log RGB -> creator cube, no Soft709 before this transform.
        def target(q):return sample(raw,(decode(q,.2126,.0722)*255/256).clip(0,255),32/255).clip(0,255)
        initial=encode(target(grid),.2126,.0722)
        rhs=a.T@encode(target(x),.2126,.0722)+.5*initial
        t=initial
        for _ in range(75):t=(t+.32*(rhs-gram@t-.5*t)/den[:,None]).clip(0,255)
        t=np.rint(t).astype(int);tables.append(t)
        step=np.array([4*131/128,4,4])
        out=decode(z@(np.minimum(63,np.floor(t/step+.5))*step),.2126,.0722).clip(0,255)
        ref=target(test);err=np.abs(out-ref)
        assert np.isfinite(err).all()
        stats.append(dict(name=name,sha256=digest,mae=round(err.mean(),3),p95=round(np.percentile(err,95),3)))
        print(name,stats[-1]['mae'],stats[-1]['p95'])
    np.save('vlog.npy',np.array(tables))
    Path('lab.json').write_text(json.dumps(stats,indent=2),encoding='utf8')
    def rows(block):return ',\n'.join('{'+','.join(map(str,row))+'}' for row in block)
    Path('log.inc').write_text('static const uint8_t logs[25][729][3]={\n'+',\n'.join('{'+rows(t)+'}' for t in tables)+'};\n')
    p=Path('bank.inc');s=p.read_text(encoding='utf8')
    if '21 Log' not in s:
        s=s.replace('};',','+','.join(json.dumps(name) for j,name in enumerate(styles))+'};',1)
        p.write_text(s,encoding='utf8')
if __name__=='__main__':build(Path(sys.argv[1]))
