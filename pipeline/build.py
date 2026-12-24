"""Turn raw/ into the game's data: one base pack (all of South Tyrol, infrastructure only)
and one pack per town listed in towns.json (buildings, lanes, squares, trees).

    python pipeline/build.py            base + every town in towns.json
    python pipeline/build.py --towns    town packs only (after editing towns.json)

World coordinates: metres, x = east, z = south, y = up, origin 46.5N 11.35E.
"""
import os, sys, json, re, time, math, collections, unicodedata
import numpy as np, shapely, shapely.ops, pyarrow.parquet as pq, tifffile
from pyproj import Transformer
from scipy import ndimage as nd
from scipy.spatial import cKDTree
from PIL import Image, ImageDraw
HERE=os.path.dirname(os.path.abspath(__file__)); RAW=HERE+'/../raw'; OUT=HERE+'/../web/data'
X0,Z0,X1,Z1=-80000,-80000,100000,40000; BLOCK=20000; CELL=50; CC=25
CRS='+proj=tmerc +lat_0=46.5 +lon_0=11.35 +k=1 +x_0=0 +y_0=0 +ellps=WGS84'
FWD=Transformer.from_crs('EPSG:4326',CRS,always_xy=True); INV=Transformer.from_crs(CRS,'EPSG:4326',always_xy=True)
def local(wkbs):
    g=shapely.from_wkb(np.asarray(wkbs,dtype=object))
    def f(c):
        x,y=FWD.transform(c[:,0],c[:,1]); return np.c_[x,-y]
    return shapely.transform(g,f)
def rows(t,cols=None): return pq.read_table(f'{RAW}/{t}.parquet',columns=cols).to_pylist()
def names(x):
    n=x['names'] or {}; c=dict(n.get('common') or []); return n.get('primary') or '',c.get('de') or '',c.get('it') or ''
def slug(s): return re.sub('[^a-z0-9]+','-',unicodedata.normalize('NFKD',s.lower().replace('ß','ss')).encode('ascii','ignore').decode()).strip('-')
def dump(p,o):
    os.makedirs(os.path.dirname(p),exist_ok=True)
    with open(p,'w') as f: json.dump(o,f,ensure_ascii=False,separators=(',',':'))
    return os.path.getsize(p)

def heights():
    d=np.load(RAW+'/dem.npz'); h=d['h']
    med=nd.median_filter(h[::4,::4],9); med=np.kron(med,np.ones((4,4),np.float32))
    bad=(np.abs(h-med)>700)|(h<50)|(h>3950); h=np.where(bad,med,h); print('spikes repaired',bad.sum())
    h=nd.gaussian_filter(h,1.0)
    xs=np.arange(X0,X1+1,CELL); zs=np.arange(Z0,Z1+1,CELL); gx,gz=np.meshgrid(xs,zs)
    lo,la=INV.transform(gx,-gz); n=2**int(d['z'])*256
    px=(lo+180)/360*n-int(d['x0'])*256-.5; py=(1-np.arcsinh(np.tan(np.radians(la)))/np.pi)/2*n-int(d['y0'])*256-.5
    return (np.round(nd.map_coordinates(h,[py,px],order=1,mode='nearest')*10)/10).astype(np.float32)
def sampler(H):
    def f(x,z): return nd.map_coordinates(H,[(np.asarray(z)-Z0)/CELL,(np.asarray(x)-X0)/CELL],order=1,mode='nearest')
    return f

def landcover(H):
    xs=np.arange(X0+CC/2,X1,CC); zs=np.arange(Z0+CC/2,Z1,CC); C=np.zeros((len(zs),len(xs)),np.uint8)
    tifs=[(9,np.asarray(tifffile.imread(RAW+'/wc_N45E009.tif'))),(12,np.asarray(tifffile.imread(RAW+'/wc_N45E012.tif')))]
    lut=np.zeros(256,np.uint8)
    for k,v in {10:1,20:2,30:3,40:4,50:5,60:6,70:7,80:8,90:9,95:1,100:10}.items(): lut[k]=v
    for r in range(0,len(zs),400):
        gx,gz=np.meshgrid(xs,zs[r:r+400]); lo,la=INV.transform(gx,-gz)
        for w,t in tifs:
            c=((lo-w)*12000).astype(int); q=((48-la)*12000).astype(int)
            m=(c>=0)&(c<t.shape[1])&(q>=0)&(q<t.shape[0]); C[r:r+400][m]=lut[t[q[m],c[m]]]
    im=Image.fromarray(C); dr=ImageDraw.Draw(im)
    lu=[x for x in rows('land_use',['class','geometry']) if x['class'] in('vineyard','orchard')]
    for x,g in zip(lu,local([x['geometry'] for x in lu])):
        for p in shapely.get_parts(g):
            if p.geom_type=='Polygon': dr.polygon([((a-X0)/CC,(b-Z0)/CC) for a,b in p.exterior.coords],fill=11 if x['class']=='vineyard' else 12)
    return np.asarray(im)

def region():
    d=rows('division_area'); prov=next(x for x in d if x['subtype']=='county' and names(x)[1]=='Bozen'); P=local([prov['geometry']])[0]
    shapely.prepare(P); L=[x for x in d if x['subtype']=='locality' and x['region']=='IT-32']; G=local([x['geometry'] for x in L])
    T=[]
    for x,g in zip(L,G):
        n,de,it=names(x)
        if g.area>1.2e6 and de and P.contains(g.representative_point()): T.append(dict(id=slug(de),de=de,it=it or n,g=g))
    T=[t for t in T if not any(o is not t and o['g'].buffer(50).contains(t['g']) for o in T)]
    print('municipalities',len(T)); return P,sorted(T,key=lambda t:t['de'])

BASE={'motorway':(0,11),'trunk':(1,10),'primary':(2,8.5),'secondary':(3,7.5),'tertiary':(4,6.5),'unclassified':(5,5),'residential':(6,5.5),'living_street':(6,5)}
TOWN={'service':(7,4),'pedestrian':(8,5),'footway':(9,2),'cycleway':(10,3)}
RAIL=11; RIVER=12; RW={'Etsch':46,'Eisack':34,'Talfer':32,'Rienz':26,'Ahr':18,'Passer':22}
def resample(c,step=20.):
    d=np.r_[0,np.cumsum(np.hypot(*np.diff(c,axis=0).T))]
    out=[0.]
    for a,b in zip(d[:-1],d[1:]):
        if b-a>1e-6: out+=list(np.linspace(a,b,int(math.ceil((b-a)/step))+1)[1:])
    s=np.array(out); return np.c_[np.interp(s,d,c[:,0]),np.interp(s,d,c[:,1])],s
def roads(hs,area,kinds,rail=False):
    """Split segments into surface and bridge pieces (tunnels are left out) and give them heights."""
    want=[x for x in rows('segment',['geometry','names','subtype','class','road_flags','rail_flags']) if (x['subtype']=='road' and x['class'] in kinds) or (rail and x['subtype']=='rail' and x['class'] in('standard_gauge','narrow_gauge'))]
    G=local([x['geometry'] for x in want]); shapely.prepare(area); ok=shapely.intersects(area,G); P=[]
    for x,g,o in zip(want,G,ok):
        if not o: continue
        L=g.length
        if L<1: continue
        iv=[]
        for r in (x['road_flags'] or [])+(x['rail_flags'] or []):
            v=r['values']; k=2 if 'is_tunnel' in v else 1 if 'is_bridge' in v else 3 if('is_abandoned' in v or 'is_under_construction' in v or 'is_indoor' in v) else 0
            if k: a,b=r['between'] or (0,1); iv.append((a or 0,1 if b is None else b,k))
        cuts=sorted({0.,1.,*[a for a,_,_ in iv],*[b for _,b,_ in iv]})
        if x['subtype']=='rail': cls,w=RAIL,(3.6 if x['class']=='standard_gauge' else 2.8)
        else:
            cls,w=kinds[x['class']]
            if any('is_link' in r['values'] for r in x['road_flags'] or []): w=min(w,6)
        n,de,it=names(x); nm=n if ' - ' in n or not(de and it and de!=it) else f'{de} - {it}'
        for a,b in zip(cuts,cuts[1:]):
            if (b-a)*L<.5: continue
            m=(a+b)/2; k=max([q for p,r,q in iv if p<=m<=r],default=0)
            if k>=2: continue
            s=shapely.ops.substring(g,a,b,normalized=True)
            if s.geom_type!='LineString': continue
            c,d=resample(np.asarray(s.coords)); P.append([cls,w,nm,k,c,d,hs(c[:,0],c[:,1])])
    # a bridge spans between its fixed ends; joints between two bridges relax to a smooth line
    key=lambda p:(round(p[0]),round(p[1])); fixed={}; br=[p for p in P if p[3]==1]; adj=collections.defaultdict(list)
    for p in P:
        if p[3]==0:
            for i in(0,-1): fixed[key(p[4][i])]=p[6][i]
    for p in br:
        a,b=key(p[4][0]),key(p[4][-1]); w=1/max(1,p[5][-1]); adj[a].append((b,w)); adj[b].append((a,w))
    hh={k:fixed.get(k) for k in adj}
    for p in br:
        for i in(0,-1):
            k=key(p[4][i])
            if hh[k] is None or len(adj[k])==1 and k not in fixed: hh[k]=p[6][i]
    free=[k for k in adj if k not in fixed and len(adj[k])>1]
    for _ in range(150):
        for k in free: hh[k]=sum(hh[o]*w for o,w in adj[k])/sum(w for _,w in adj[k])
    for p in br:
        a,b=hh[key(p[4][0])],hh[key(p[4][-1])]; p[6]=a+(b-a)*p[5]/p[5][-1]
    return P
def rivers(hs,area):
    W=[x for x in rows('water',['geometry','names','class']) if x['class']=='river']; P=[]
    for x,g in zip(W,local([x['geometry'] for x in W])):
        if g.geom_type!='LineString' or not area.intersects(g): continue
        n,de,it=names(x); full=n+' '+de; w=next((v for k,v in RW.items() if re.search(r'\b'+k+r'\b',full)),12)
        c,s=resample(np.asarray(g.coords),25); y=nd.minimum_filter1d(hs(c[:,0],c[:,1]),5)-2.2
        P.append([RIVER,w,n,0,c,s,nd.uniform_filter1d(y,5,mode='nearest')])
    return P
def pack_roads(P):
    N={}; R=[]
    for cls,w,nm,k,c,s,y in P:
        q=np.round(np.c_[c[:,0],y,c[:,1]]*10).astype(int); q=np.r_[q[:1],np.diff(q,axis=0)]
        R.append([cls,k,N.setdefault(nm,len(N)),round(w*10),*q.ravel().tolist()])
    return dict(names=list(N),roads=R)
def split_blocks(P):
    B=collections.defaultdict(list)
    for p in P:
        c=p[4]; mid=(c[:-1]+c[1:])/2; b=np.floor((mid-[X0,Z0])/BLOCK).astype(int); i=0
        while i<len(b):
            j=i
            while j<len(b) and (b[j]==b[i]).all(): j+=1
            B[tuple(b[i].tolist())].append(p[:4]+[c[i:j+1],p[5][i:j+1],p[6][i:j+1]]); i=j
    return B

def build_base(H,hs,P,T):
    C=landcover(H); area=P.buffer(1500); R=roads(hs,area,BASE,True); RV=rivers(hs,area); B=split_blocks(R+RV); size=0
    print('road+rail km',round(sum(p[5][-1] for p in R)/1000),'river km',round(sum(p[5][-1] for p in RV)/1000))
    lakes=[(x,g) for x in [0] for g in []]; Lk=[x for x in rows('water',['geometry','names','class']) if x['class'] in('lake','reservoir')]; LB=collections.defaultdict(list)
    for x,g in zip(Lk,local([x['geometry'] for x in Lk])):
        for p in shapely.get_parts(g):
            if p.geom_type=='Polygon' and p.area>4000 and area.intersects(p):
                p=p.simplify(3); c=np.asarray(p.exterior.coords)[:-1]; y=float(np.percentile(hs(c[:,0],c[:,1]),25)); q=p.centroid
                LB[(int((q.x-X0)//BLOCK),int((q.y-Z0)//BLOCK))].append([round(y,1),*np.round(c).astype(int).ravel().tolist()])
    os.makedirs(OUT+'/base',exist_ok=True); nb=BLOCK//CELL; nc=BLOCK//CC; blocks=[]
    for bx in range((X1-X0)//BLOCK):
        for bz in range((Z1-Z0)//BLOCK):
            box=shapely.box(X0+bx*BLOCK,Z0+bz*BLOCK,X0+(bx+1)*BLOCK,Z0+(bz+1)*BLOCK)
            if not P.buffer(9000).intersects(box): continue
            h=np.round(H[bz*nb:(bz+1)*nb+1,bx*nb:(bx+1)*nb+1]*10).astype(int); im=np.zeros(h.shape+(3,),np.uint8); im[...,0]=h>>8; im[...,1]=h&255
            f=f'{OUT}/base/h_{bx}_{bz}.png'; Image.fromarray(im).save(f,optimize=True); size+=os.path.getsize(f)
            f=f'{OUT}/base/c_{bx}_{bz}.png'; Image.fromarray(C[bz*nc:(bz+1)*nc,bx*nc:(bx+1)*nc]).save(f,optimize=True); size+=os.path.getsize(f)
            o=pack_roads(B.get((bx,bz),[])); o['lakes']=LB.get((bx,bz),[]); size+=dump(f'{OUT}/base/r_{bx}_{bz}.json',o); blocks.append([bx,bz])
    # menu map: painted relief of the province
    st=3; h=nd.zoom(H[::st,::st],1); gy,gx=np.gradient(h,CELL*st); sh=np.clip(.62+(-gx*.75-gy*.75)*.62,.18,1.35)
    pal=np.array([[120,130,110],[44,92,66],[98,120,74],[128,154,88],[158,164,96],[196,176,150],[158,150,142],[240,244,248],[74,142,178],[96,132,96],[132,138,104],[150,160,66],[116,160,72]],float)
    k=C[::st*CELL//CC,::st*CELL//CC][:h.shape[0],:h.shape[1]]; h=h[:k.shape[0],:k.shape[1]]; sh=sh[:k.shape[0],:k.shape[1]]
    rgb=np.stack([nd.gaussian_filter(pal[k][...,i],.8) for i in range(3)],-1); s=np.clip((h-2500)/500,0,1)[...,None]; rgb=rgb*(1-s*.8)+np.array([236,240,246])*s*.8
    rgb=np.clip(rgb*sh[...,None],0,255); m=Image.new('L',(k.shape[1],k.shape[0]),0)
    for p in shapely.get_parts(P): ImageDraw.Draw(m).polygon([((a-X0)/CELL/st,(b-Z0)/CELL/st) for a,b in p.exterior.coords],fill=255)
    im=Image.fromarray(np.dstack([rgb.astype(np.uint8),np.asarray(m)])); bx=m.getbbox(); im.crop(bx).save(OUT+'/map.webp',quality=86)
    ext=[X0+bx[0]*CELL*st,Z0+bx[1]*CELL*st,X0+bx[2]*CELL*st,Z0+bx[3]*CELL*st]
    # every municipality gets a start point on a road next to its densest cluster of buildings
    b=rows('building',['geometry']); g=shapely.centroid(local([x['geometry'] for x in b])); bc=np.c_[shapely.get_x(g),shapely.get_y(g)]
    big=[p for p in R if p[0] in(2,3,4,5,6) and p[3]==0 and len(p[4])>3]; rp=np.concatenate([p[4][:-1] for p in big]); rd=np.concatenate([np.diff(p[4],axis=0) for p in big]); tree=cKDTree(rp); out=[]
    for t in T:
        shapely.prepare(t['g']); i=bc[shapely.contains_xy(t['g'],bc[:,0],bc[:,1])]
        c=collections.Counter(map(tuple,np.floor(i/300).astype(int).tolist())); q=np.array(c.most_common(1)[0][0])*300+150; j=tree.query(q)[1]
        s=t['g'].simplify(60); polys=[np.round(np.asarray(p.exterior.coords)[:-1]).astype(int).ravel().tolist() for p in shapely.get_parts(s) if p.area>2e5]
        out.append(dict(id=t['id'],de=t['de'],it=t['it'],start=[round(float(rp[j,0]),1),round(float(rp[j,1]),1),round(math.atan2(rd[j,0],rd[j,1]),3)],buildings=len(i),shape=polys))
    dump(OUT+'/region.json',dict(origin=[X0,Z0],block=BLOCK,cell=CELL,cover=CC,blocks=blocks,mapExtent=ext,baseBytes=size,towns=out)); print('base pack MB',round(size/1e6,1),'blocks',len(blocks))

HGT={'hut':3,'shed':2.6,'garage':2.8,'farm_auxiliary':5,'barn':7,'house':7.5,'detached':7.5,'semidetached_house':7.5,'farm':8.5,'residential':9,'apartments':14,'hotel':13,'industrial':9,'retail':6,'commercial':10,'school':11,'church':13,'cathedral':18,'chapel':6,'roof':4,'greenhouse':3.5,'office':14,'hospital':18,'terrace':8,'service':3,'cabin':4}
KIND={**{k:1 for k in('industrial','warehouse','retail','commercial','office','supermarket','greenhouse','roof','hospital','parking')},**{k:2 for k in('church','cathedral','chapel','monastery')},**{k:3 for k in('hut','shed','garage','garages','farm_auxiliary','barn','cabin','service','stable')}}
def build_towns(hs,T,sel):
    b=rows('building',['geometry','class','height','num_floors','roof_shape','is_underground']); G=local([x['geometry'] for x in b]); cen=shapely.centroid(G); cx,cz=shapely.get_x(cen),shapely.get_y(cen); packs=[]
    for conf in sel:
        t=next(t for t in T if t['id']==conf['id']); shapely.prepare(t['g']); idx=np.where(shapely.contains_xy(t['g'],cx,cz))[0]
        known=[i for i in idx if b[i]['height']]; tree=cKDTree(np.c_[cx[known],cz[known]]) if len(known)>20 else None; hk=np.array([b[i]['height'] for i in known]); B=[]
        for i in idx:
            x=b[i]
            if x['is_underground']: continue
            for p in shapely.get_parts(G[i]):
                if p.geom_type!='Polygon' or p.area<9: continue
                p=shapely.geometry.polygon.orient(p.simplify(.35),1); c=np.asarray(p.exterior.coords)[:-1]; A=p.area; k=KIND.get(x['class'],0)
                h=x['height'] or (x['num_floors'] and x['num_floors']*3.1+1.5) or HGT.get(x['class'])
                if not h:
                    if A<45: h,k=3,3
                    elif tree is not None:
                        d,j=tree.query([p.centroid.x,p.centroid.y],4); h=float(np.median(hk[j])) if d[0]<150 else 8
                    else: h=8 if A<400 else 11
                y=hs(c[:,0],c[:,1]); r=p.minimum_rotated_rectangle; rc=np.asarray(r.exterior.coords); e=np.diff(rc,axis=0)[:2]; l=np.hypot(*e.T); a=e[int(l[1]>l[0])]
                fit=A/max(r.area,1); roof=x['roof_shape']; gable=0
                if roof!='flat' and fit>.8 and k!=1 and A<900 and min(l)>2.5: gable=1
                elif roof!='flat' and k in(0,2) and h<22 and A<2500: gable=2
                m=r.centroid; B.append([k,gable,round(float(h),1),round(float(np.mean(y)),1),round(float(y.min()),1),round(m.x,1),round(m.y,1),round(math.atan2(a[1],a[0]),3),round(float(max(l)),1),round(float(min(l)),1),*np.round(c*10).astype(int).ravel().tolist()])
        R=[p for p in roads(hs,t['g'],TOWN) if t['g'].contains(shapely.Point(p[4][len(p[4])//2])) and p[5][-1]>6]; o=pack_roads(R)
        rng=np.random.default_rng(7); trees=[]
        lu=[x for x in rows('land_use',['class','geometry']) if x['class'] in('park','garden','cemetery','playground')]
        fp=shapely.STRtree(G[idx])
        for g in local([x['geometry'] for x in lu]):
            if not t['g'].intersects(g) or g.area<300: continue
            g=g.buffer(0); x0,z0,x1,z1=g.bounds; n=min(1500,int((x1-x0)*(z1-z0)/170)); q=rng.uniform([x0,z0],[x1,z1],(n,2)); q=q[shapely.contains_xy(g,q[:,0],q[:,1])]
            if len(q): hit=np.unique(fp.query(shapely.points(q),predicate='dwithin',distance=3)[0]); trees.append(np.delete(q,hit,0))
        tr=np.concatenate(trees) if trees else np.zeros((0,2)); q=np.c_[tr,hs(tr[:,0],tr[:,1])]
        o.update(id=t['id'],version=conf['version'],buildings=B,trees=np.round(q).astype(int).ravel().tolist()); f=f"packs/{t['id']}.json"; n=dump(f'{OUT}/{f}',o)
        packs.append(dict(id=t['id'],version=conf['version'],file=f,bytes=n,buildings=len(B),streetKm=round(sum(p[5][-1] for p in R)/1000),trees=len(tr))); print(packs[-1])
    dump(OUT+'/packs.json',packs)

if __name__=='__main__':
    t=time.time(); H=heights(); hs=sampler(H); P,T=region(); sel=json.load(open(HERE+'/towns.json'))
    if '--towns' not in sys.argv: build_base(H,hs,P,T); print(f'{time.time()-t:.0f}s')
    build_towns(hs,T,sel); print(f'done {time.time()-t:.0f}s')
