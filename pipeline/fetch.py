"""Download the open source data for all of South Tyrol into raw/."""
import os, sys, io, math, concurrent.futures as cf, urllib.request, time
import pyarrow.dataset as ds, pyarrow.parquet as pq, pyarrow.compute as pc, pyarrow.fs as fs
import numpy as np
from PIL import Image
RAW=os.path.join(os.path.dirname(__file__),'..','raw')
REL='2026-12-16.0'
W,S,E,N=10.36,46.20,12.50,47.11
def overture(theme,typ,cols):
    out=f'{RAW}/{typ}.parquet'
    if os.path.exists(out): return
    t=time.time()
    s3=fs.S3FileSystem(anonymous=True,region='us-west-2',
        proxy_options=os.environ.get('HTTPS_PROXY') or None, tls_ca_file_path=os.environ.get('SSL_CERT_FILE','/root/.ccr/ca-bundle.crt')) if False else fs.S3FileSystem(anonymous=True,region='us-west-2')
    d=ds.dataset(f'overturemaps-us-west-2/release/{REL}/theme={theme}/type={typ}/',filesystem=s3,format='parquet')
    f=(pc.field('bbox','xmin')<E)&(pc.field('bbox','xmax')>W)&(pc.field('bbox','ymin')<N)&(pc.field('bbox','ymax')>S)
    cols=[c for c in cols if c in d.schema.names]
    tb=d.to_table(filter=f,columns=cols); pq.write_table(tb,out)
    print(typ,tb.num_rows,f'{time.time()-t:.0f}s',flush=True)
def dem(z=12):
    out=f'{RAW}/dem.npz'
    if os.path.exists(out): return
    n=2**z; tx=lambda lo:int((lo+180)/360*n); ty=lambda la:int((1-math.asinh(math.tan(math.radians(la)))/math.pi)/2*n)
    x0,x1,y0,y1=tx(W),tx(E),ty(N),ty(S)
    def g(p):
        x,y=p
        for i in range(4):
            try:
                b=urllib.request.urlopen(f'https://s3.amazonaws.com/elevation-tiles-prod/terrarium/{z}/{x}/{y}.png',timeout=40).read(); break
            except Exception as e:
                if i==3: raise
                time.sleep(2**i)
        a=np.asarray(Image.open(io.BytesIO(b)).convert('RGB')).astype(np.float32)
        return p,a[...,0]*256+a[...,1]+a[...,2]/256-32768
    H=np.zeros(((y1-y0+1)*256,(x1-x0+1)*256),np.float32)
    with cf.ThreadPoolExecutor(16) as ex:
        for (x,y),a in ex.map(g,[(x,y) for x in range(x0,x1+1) for y in range(y0,y1+1)]): H[(y-y0)*256:(y-y0+1)*256,(x-x0)*256:(x-x0+1)*256]=a
    np.savez(out,h=H,z=z,x0=x0,y0=y0); print('dem',H.shape,H.min(),H.max(),flush=True)
def cover():
    for t in ('N45E009','N45E012'):
        o=f'{RAW}/wc_{t}.tif'
        if os.path.exists(o): continue
        urllib.request.urlretrieve(f'https://esa-worldcover.s3.eu-central-1.amazonaws.com/v200/2021/map/ESA_WorldCover_10m_2021_v200_{t}_Map.tif',o); print(t,os.path.getsize(o),flush=True)
if __name__=='__main__':
    os.makedirs(RAW,exist_ok=True)
    B=['id','geometry','names','subtype','class']
    jobs=[(dem,()),(cover,()),
     (overture,('divisions','division_area',B+['country','region','division_id','is_land'])),
     (overture,('transportation','segment',B+['subclass','road_surface','road_flags','rail_flags','level_rules','width_rules'])),
     (overture,('buildings','building',B+['height','num_floors','roof_shape','roof_height','roof_color','facade_color','is_underground'])),
     (overture,('base','water',B)),(overture,('base','land_use',B))]
    with cf.ThreadPoolExecutor(4) as ex:
        for f,fu in [(j,ex.submit(j[0],*j[1])) for j in jobs]:
            try: fu.result()
            except Exception as e: print('FAILED',f[1],repr(e)[:400],flush=True)
