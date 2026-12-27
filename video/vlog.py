"""Fit scene samples to trilinear interpolation in Panasonic 9^3 hardware order."""
from bake import *
M=np.array([[.585196,.322642,.092162],[.078588,.819627,.101784],[.022794,.114217,.862989]])
def restore(log):
    lin=np.where(log<.181, (log-.125)/5.6,10**((log-.598206)/.241514)-.00873)
    rgb=lin@np.linalg.inv(M).T
    # Smooth shoulder with a neutral axis. Map scene 18% gray to about 45%.
    x=np.maximum(0,rgb)
    x=x/(.88+x)
    return 255*np.where(x<.0031308,12.92*x,1.055*x**(1/2.4)-.055)
def basis(x):
    f=(x/32).clip(0,8)
    q=np.minimum(f.astype(int),7);u=f-q
    lookup=np.empty((9,9,9),int);lookup[tuple((grid//32).T)]=np.arange(729)
    a=np.zeros((len(x),729))
    for d in product(range(2),repeat=3):
        a[np.arange(len(x)),lookup[tuple((q+d).T)]]=np.where(d,u,1-u).prod(1)
    return a
def samples(seed,n):
    rng=np.random.default_rng(seed)
    rgb=np.exp2(rng.uniform(-7,3,(n,1)))*rng.uniform(.02,1,(n,3))
    rgb[:n//4]=np.exp2(rng.uniform(-7,2,(n//4,1)))*rng.uniform([.6,.32,.18],[1,.58,.4],(n//4,3))
    v=rgb@M.T
    log=np.where(v<.01,5.6*v+.125,.241514*np.log10(v+.00873)+.598206)
    return encode(log.clip(0,1)*256,.2126,.0722)
def pack(root):
    data=json.loads(Path('manifest.json').read_text(encoding='utf8'))
    funcs=[lambda x:x]
    for item in data:
        f=root/item['file']
        assert hashlib.sha256(f.read_bytes()).hexdigest()==item['sha256']
        funcs.append(load(f)[1])
    x=np.vstack([samples(3,14000),np.column_stack((np.linspace(32,240,512),np.full((512,2),128)))])
    a=basis(x);test=samples(12,2400);z=basis(test)
    def rgb(q):return restore(decode(q,.2126,.0722)/256)
    def target(q,lut):return encode(lut(rgb(q)),.2126,.0722)
    # Regularize against direct evaluation and bound fitted table codes.
    gram=a.T@a;den=np.diag(gram)+.5
    all_tables=[];errors=[]
    for i,lut in enumerate(funcs):
        initial=target(grid,lut)
        desired=target(x,lut)
        rhs=a.T@desired+.5*initial
        t=initial
        for j in range(75):
            t=(t+.32*(rhs-gram@t-.5*t)/den[:,None]).clip(0,255)

        if not i:
            axis=(grid[:,1:]==128).all(1)
            t[axis,1:]=128
            t[axis,0]=np.maximum.accumulate(t[axis,0][np.argsort(grid[axis,0])])[np.argsort(np.argsort(grid[axis,0]))]
        t=np.rint(t).astype(int);all_tables.append(t)
        def err(tab):
            step=np.array([4*131/128,4,4])
            y=z@(np.minimum(63,np.floor(tab/step+.5))*step)
            return np.abs(decode(y,.2126,.0722).clip(0,255)-lut(rgb(test))).mean()
        errors.append((err(initial),err(t)))
    print('direct vs fitted RGB MAE',np.mean(errors,axis=0),'neutral', errors[0])
    arr=np.array(all_tables);np.save('base.npy',arr)
    def rows(block):return ',\n'.join('{'+','.join(map(str,row))+'}' for row in block)
    Path('log.inc').write_text('static const uint8_t logs[21][729][3]={\n'+',\n'.join('{'+rows(t)+'}' for t in arr)+'};\n')
if __name__=='__main__':pack(Path(sys.argv[1]))
