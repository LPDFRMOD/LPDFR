# The two cars of the website, built from curves: an original police sedan and a coupe (no game files).
# blender -b --factory-startup -P car.py -- car.glb     (see README.md; also saves car.blend next to it)
import bpy, bmesh, math, sys, numpy as np
from mathutils import Vector, Matrix
from mathutils.bvhtree import BVHTree
args = sys.argv[sys.argv.index('--')+1:]
bpy.ops.wm.read_factory_settings(use_empty=True)
scn = bpy.context.scene; COL = scn.collection
MATS = {}
def mat(name, color=(.8,.8,.8), metal=0., rough=.4, emit=None, alpha=1., coat=0.):
    if name in MATS: return MATS[name]
    m = bpy.data.materials.new(name); m.use_nodes = True; b = m.node_tree.nodes['Principled BSDF']
    b.inputs['Base Color'].default_value = (*color,1); b.inputs['Metallic'].default_value = metal; b.inputs['Roughness'].default_value = rough
    b.inputs['Coat Weight'].default_value = coat; b.inputs['Alpha'].default_value = alpha
    if alpha < 1: m.blend_method = 'BLEND'
    if emit: b.inputs['Emission Color'].default_value = (*emit,1); b.inputs['Emission Strength'].default_value = 1.
    MATS[name] = m; return m
mat('paint',(.82,.83,.82),0,.32,coat=1); mat('paint2',(.05,.42,.42),.2,.3,coat=1); mat('black',(.012,.013,.015),0,.5); mat('rubber',(.014,.014,.015),0,.85); mat('chrome',(.8,.82,.85),1,.16)
mat('steel',(.32,.33,.35),1,.38); mat('glass',(.01,.013,.016),0,.05,alpha=.42); mat('lamp',(.85,.88,.92),.0,.08); mat('tail',(.4,.012,.01),0,.18); mat('amber',(.8,.3,.02),0,.2); mat('reverse',(.7,.72,.74),0,.2); mat('cabin',(.02,.021,.024),0,.8)
mat('plate',(.95,.96,.93),0,.4); mat('screen',(0,0,0),0,.3); mat('barglass',(.05,.05,.06),0,.06,alpha=.3); mat('led',(.05,.05,.06),0,.3); mat('head',(.9,.92,.95),0,.1)
def obj(name, verts, faces, m, smooth=True, parent=None):
    me = bpy.data.meshes.new(name); me.from_pydata([tuple(v) for v in verts], [], faces); me.validate(); me.update()
    o = bpy.data.objects.new(name, me); COL.objects.link(o); me.materials.append(MATS[m])
    if smooth: me.polygons.foreach_set('use_smooth', [True]*len(me.polygons))
    if parent: o.parent = parent
    return o
def apply(o):
    dg = bpy.context.evaluated_depsgraph_get(); me = bpy.data.meshes.new_from_object(o.evaluated_get(dg)); old = o.data; o.modifiers.clear(); o.data = me; return o
def recalc(o):
    bm = bmesh.new(); bm.from_mesh(o.data); bmesh.ops.remove_doubles(bm, verts=bm.verts, dist=1e-5); bmesh.ops.recalc_face_normals(bm, faces=bm.faces); bm.to_mesh(o.data); bm.free(); return o
def sub(o, n): md = o.modifiers.new('s','SUBSURF'); md.levels = n; md.render_levels = n; return apply(o)
def bev(o, w, seg=3, ang=35): md = o.modifiers.new('b','BEVEL'); md.width = w; md.segments = seg; md.limit_method = 'ANGLE'; md.angle_limit = math.radians(ang); return apply(o)
def cut(o, c, op='DIFFERENCE', keep=False):
    md = o.modifiers.new('c','BOOLEAN'); md.object = c; md.operation = op; md.solver = 'EXACT'; apply(o)
    if not keep: bpy.data.objects.remove(c, do_unlink=True)
    return o
def autosmooth(o, ang=32):
    o.data.use_auto_smooth = True; o.data.auto_smooth_angle = math.radians(ang); o.data.polygons.foreach_set('use_smooth',[True]*len(o.data.polygons)); return o
def box(name, c, s, m, b=0., seg=3, parent=None, rot=None):
    v = [(sx*s[0]/2, sy*s[1]/2, sz*s[2]/2) for sx in (-1,1) for sy in (-1,1) for sz in (-1,1)]
    f = [(0,1,3,2),(4,6,7,5),(0,4,5,1),(2,3,7,6),(0,2,6,4),(1,5,7,3)]
    o = recalc(obj(name, v, f, m, True, parent))
    if b: bev(o, b, seg)
    if rot: o.data.transform(Matrix.Rotation(rot[1],4,rot[0]))
    o.data.transform(Matrix.Translation(c)); return autosmooth(o)
def cyl(name, c, r, d, m, axis='Y', n=48, parent=None, r2=None):
    bm = bmesh.new(); bmesh.ops.create_cone(bm, cap_ends=True, segments=n, radius1=r, radius2=r if r2 is None else r2, depth=d); me = bpy.data.meshes.new(name); bm.to_mesh(me); bm.free()
    o = bpy.data.objects.new(name, me); COL.objects.link(o); me.materials.append(MATS[m]); o.parent = parent
    R = {'Y':Matrix.Rotation(math.pi/2,4,'X'),'X':Matrix.Rotation(math.pi/2,4,'Y'),'Z':Matrix.Identity(4)}[axis]
    me.transform(Matrix.Translation(c) @ R); return autosmooth(o)
def lathe(name, prof, m, n=64, parent=None, closed=False): # (r, y) about the Y axis
    k = len(prof); v = [(r*math.cos(2*math.pi*i/n), y, r*math.sin(2*math.pi*i/n)) for i in range(n) for r,y in prof]
    f = [(i*k+j, i*k+(j+1)%k, ((i+1)%n)*k+(j+1)%k, ((i+1)%n)*k+j) for i in range(n) for j in range(k if closed else k-1)]
    return autosmooth(recalc(obj(name, v, f, m, True, parent)), 40)
def tube(name, pts, r, m, parent=None, n=12, res=6):
    cu = bpy.data.curves.new(name,'CURVE'); cu.dimensions='3D'; cu.bevel_depth=r; cu.bevel_resolution=n//4; sp = cu.splines.new('POLY'); sp.points.add(len(pts)-1); cu.use_fill_caps=True
    for p,q in zip(sp.points, pts): p.co = (*q,1)
    o = bpy.data.objects.new(name,cu); COL.objects.link(o); dg = bpy.context.evaluated_depsgraph_get(); me = bpy.data.meshes.new_from_object(o.evaluated_get(dg)); bpy.data.objects.remove(o); o = bpy.data.objects.new(name,me); COL.objects.link(o); me.materials.clear(); me.materials.append(MATS[m]); o.parent = parent; return autosmooth(o,50)
def roundpath(pts, r=.06, n=5):
    out=[Vector(pts[0])]
    for a,b,c in zip(pts,pts[1:],pts[2:]):
        a,b,c=Vector(a),Vector(b),Vector(c); p=b+(a-b).normalized()*r; q=b+(c-b).normalized()*r
        for i in range(n+1): t=i/n; out.append((1-t)**2*p+2*t*(1-t)*b+t*t*q)
    return out+[Vector(pts[-1])]
def bvh(o): dg = bpy.context.evaluated_depsgraph_get(); return BVHTree.FromObject(o, dg)
def decal(name, tree, axis, poly, m, off=.004, thick=.0, nu=14, nv=6, parent=None, far=4): # poly: 4 corners (a,b), projected along axis onto the surface
    # axis '+X': seen from the front (a=y,b=z), '-X': from behind, '+Y'/'-Y': from the sides (a=x,b=z), '+Z': from above (a=x,b=y)
    s = 1 if axis[0]=='+' else -1; ax = 'XYZ'.index(axis[1]); d = [0,0,0]; d[ax] = -s; d = Vector(d); vs=[]; ok=True
    for j in range(nv+1):
        for i in range(nu+1):
            u,v=i/nu,j/nv; a=[(1-v)*((1-u)*poly[0][k]+u*poly[1][k])+v*((1-u)*poly[3][k]+u*poly[2][k]) for k in (0,1)]
            o = {0:Vector((s*far,a[0],a[1])),1:Vector((a[0],s*far,a[1])),2:Vector((a[0],a[1],far))}[ax]
            hit,no,_,_ = tree.ray_cast(o,d)
            if hit is None: ok=False; hit=Vector(vs[-1]) if vs else o; no=-d
            if no.dot(d)>0: no=-no
            vs.append(hit+no*off)
    if not ok: print('decal off the surface', name)
    W=nu+1; f=[(j*W+i,j*W+i+1,(j+1)*W+i+1,(j+1)*W+i) for j in range(nv) for i in range(nu)]
    ob=obj(name,vs,f,m,True,parent); 
    # facing outwards
    n=ob.data.polygons[len(f)//2].normal
    if n.dot(d)>0: ob.data.flip_normals()
    if thick: md=ob.modifiers.new('t','SOLIDIFY'); md.thickness=thick; md.offset=1; apply(ob); bev(ob,min(.008,thick*.45),2,50); autosmooth(ob,40)
    return ob
def prism(name, poly, axis, lo, hi): # polygon in the plane across axis, from lo to hi: a cutter
    n=len(poly); P={'Y':lambda a,b,t:(a,t,b),'X':lambda a,b,t:(t,a,b),'Z':lambda a,b,t:(a,b,t)}[axis]
    v=[P(a,b,lo) for a,b in poly]+[P(a,b,hi) for a,b in poly]; f=[tuple(range(n)),tuple(range(2*n-1,n-1,-1))]+[(i,(i+1)%n,n+(i+1)%n,n+i) for i in range(n)]
    return recalc(obj(name,v,f,'black',False))
def rounded(poly, r, n=4):
    out=[]; k=len(poly)
    for i in range(k):
        a,b,c=[Vector((*poly[(i+d)%k],0)) for d in (-1,0,1)]; p=b+(a-b).normalized()*r; q=b+(c-b).normalized()*r
        for t in [j/n for j in range(n+1)]: w=(1-t)**2*p+2*t*(1-t)*b+t*t*q; out.append((w.x,w.y))
    return out

def car(P):
    N=P['name']; paint=P['paint']; root=bpy.data.objects.new(N,None); COL.objects.link(root)
    # --- lower body: sections along the length ---
    V=[]; F=[]; ST=P['stations']; prof=P['section']; K=len(prof)
    for x,w,zb,zt,cr in ST:
        for (fy,fz,fc) in prof: V.append((x, fy*w, zb+(zt-zb)*fz+cr*fc))
        for (fy,fz,fc) in prof[-2:0:-1]: V.append((x,-fy*w, zb+(zt-zb)*fz+cr*fc))
    R=2*K-2; n=len(ST)
    for i in range(n-1):
        for j in range(R): F.append((i*R+j,i*R+(j+1)%R,(i+1)*R+(j+1)%R,(i+1)*R+j))
    F.append(tuple(range(R-1,-1,-1))); F.append(tuple((n-1)*R+j for j in range(R)))
    body=recalc(obj(N+'_body',V,F,paint,True,root))
    cl=body.data.attributes.new('crease_edge','FLOAT','EDGE'); 
    for e in body.data.edges:
        a,b=e.vertices
        for idx,wt in P['crease'].items():
            if a%R in (idx,(R-idx)%R) and b%R==a%R: cl.data[e.index].value=wt
    sub(body,3); T=bvh(body)
    smoothbody=body.copy(); smoothbody.data=body.data.copy()
    # wheel arches, and the cabin
    for wx in P['wheels']:
        for s in (1,-1):
            c=cyl('c',(wx,s*.92,P['wr']+.005),P['arch'],.62,'black','Y',64); cut(body,c)
    body.data.materials.clear(); body.data.materials.append(MATS[paint])
    cz=P['cabin']; c=box('c',((cz[0]+cz[1])/2,0,1.02),(cz[1]-cz[0],2*cz[2],1.0),'black'); cut(body,c); body.data.materials.clear(); body.data.materials.append(MATS[paint]); body.data.materials.append(MATS['cabin'])
    for p in body.data.polygons: c0=p.center; p.material_index=1 if cz[0]-.002<c0.x<cz[1]+.002 and abs(c0.y)<cz[2]+.002 and .515<c0.z<1.2 and not (c0.z>.9 and p.normal.z>.6) else 0
    autosmooth(body,38)
    # --- greenhouse: outlines going up ---
    L=P['green']; M=48; gv=[]; 
    def outline(xf,xr,w,r):
        pts=[]; seg=M//4
        for cx,cy,a0 in ((xf-r,w-r,0),(xr+r,w-r,90),(xr+r,-w+r,180),(xf-r,-w+r,270)):
            for k in range(seg): a=math.radians(a0+90*k/(seg-1)); pts.append((cx+r*math.cos(a),cy+r*math.sin(a)*1.0))
        # bow the front and rear glass
        return [(x+(.10*(1-(y/w)**2) if x>(xf-r) else -.07*(1-(y/w)**2) if x<(xr+r) else 0),y) for x,y in pts]
    # points along the long flat ends, for the bow
    def dense(o):
        out=[]; 
        for i,(a,b) in enumerate(zip(o,o[1:]+o[:1])):
            out.append(a); d=math.hypot(a[0]-b[0],a[1]-b[1]); k=int(d/.16)
            for t in range(1,k): out.append((a[0]+(b[0]-a[0])*t/k,a[1]+(b[1]-a[1])*t/k))
        return out
    base=dense(outline(*L[0][1:])); tags=[]
    raw=[outline(*l[1:]) for l in L]
    rows=[]
    for l,o in zip(L,raw):
        # same number of points everywhere: subdivide by the base outline's pattern
        out=[]; b0=outline(*L[0][1:])
        for i in range(len(o)):
            a,b=o[i],o[(i+1)%len(o)]; p,q=b0[i],b0[(i+1)%len(o)]; k=max(1,int(math.hypot(p[0]-q[0],p[1]-q[1])/.16)); w=l[3]
            for t in range(k):
                x=a[0]+(b[0]-a[0])*t/k; y=a[1]+(b[1]-a[1])*t/k
                if t: # bow of the flat ends
                    if abs(a[0]-b[0])<.02: x+= (.10 if x>-.3 else -.07)*((1-(y/w)**2)-(1-(a[1]/w)**2))
                out.append((x,y,l[0]))
        rows.append(out)
    mM=len(rows[0]); gv=[p for r in rows for p in r]; gf=[(i*mM+j,i*mM+(j+1)%mM,(i+1)*mM+(j+1)%mM,(i+1)*mM+j) for i in range(len(rows)-1) for j in range(mM)]
    top=len(gv); xs=[p[0] for p in rows[-1]]; gv.append((sum(xs)/len(xs),0,rows[-1][0][2]+.012)); gf+=[((len(rows)-1)*mM+j,(len(rows)-1)*mM+(j+1)%mM,top) for j in range(mM)]
    gh=recalc(obj(N+'_top',gv,gf,paint,True,root)); GT=bvh(gh)
    gl=gh.data.copy()
    md=gh.modifiers.new('t','SOLIDIFY'); md.thickness=.045; md.offset=-1; gh.data.materials.append(MATS['cabin']); md.material_offset=1; apply(gh)
    # --- windows ---
    for i,poly in enumerate(P['side']):
        r=rounded(poly,.035); cut(gh,prism('c',r,'Y',-2,2))
        for s,ax in ((1,'+Y'),(-1,'-Y')): decal(f'{N}_glass_s{i}{ax[0]}',GT,ax,P['side'][i] if len(poly)==4 else poly[:4],'glass',-.012,0,10,6,root)
    zw=P['screen']; # windshield and rear window: (half width below, above, z below, z above)
    for k,ax,(w0,w1,z0,z1) in (('f','+X',zw[0]),('r','-X',zw[1])):
        poly=[(-w0,z0),(w0,z0),(w1,z1),(-w1,z1)]; lo,hi=(-.2,3) if k=='f' else (-3,-.7)
        cut(gh,prism('c',rounded(poly,.05),'X',lo,hi)); decal(f'{N}_glass_{k}',GT,ax,poly,'glass',-.012,0,18,8,root)
    autosmooth(gh,30)
    # black seal round the windows
    # --- wheels: one mesh, four times ---
    wr=P['wr']; tw=.115
    for i,(wx,s) in enumerate([(P['wheels'][1],1),(P['wheels'][1],-1),(P['wheels'][0],1),(P['wheels'][0],-1)]):
        e=bpy.data.objects.new(f'{N}_wheel{i}',None); COL.objects.link(e); e.parent=root; e.location=(wx,s*P['track'],wr)
        tire=lathe(f'{N}_tire{i}',[(.232,-tw+.01),(.30,-tw),(wr-.022,-tw+.012),(wr,-tw+.045),(wr,tw-.045),(wr-.022,tw-.012),(.30,tw),(.232,tw-.01)],'rubber',72,e)
        out=s
        rim=lathe(f'{N}_rim{i}',[(.236,out*(tw-.004)),(.222,out*(tw-.004)),(.205,out*(tw-.03)),(.195,out*(tw-.062)),(.15,out*(tw-.052)),(.10,out*(tw-.03)),(.072,out*(tw-.026)),(.066,out*(tw-.004)),(.04,out*(tw+.004)),(0,out*(tw+.006))],P['rim'],72,e)
        for h in range(P['holes']):
            a=2*math.pi*h/P['holes']; cyl(f'{N}_hole{i}_{h}',(.158*math.cos(a),out*(tw-.050),.158*math.sin(a)),P['holer'],.02,'black','Y',20,e)
        for h in range(5): a=2*math.pi*h/5+.3; cyl(f'{N}_nut{i}_{h}',(.088*math.cos(a),out*(tw-.022),.088*math.sin(a)),.009,.018,'chrome','Y',8,e)
        cyl(f'{N}_drum{i}',(0,-out*.02,0),.21,.10,'black','Y',32,e)
        well=cyl(f'{N}_well{i}',(wx,s*(P['track']-.10),wr+.005),P['arch']+.004,.42,'black','Y',48,root)
        # (a well: only its inside shows)
        bm=bmesh.new(); bm.from_mesh(well.data); outer=[f for f in bm.faces if abs(f.normal.y)>.9 and f.calc_center_median().y*s>(P['track']-.10)]; bmesh.ops.delete(bm,geom=outer,context='FACES'); low=bmesh.ops.bisect_plane(bm,geom=bm.verts[:]+bm.edges[:]+bm.faces[:],plane_co=(0,0,P['well']),plane_no=(0,0,-1),clear_outer=True); bmesh.ops.reverse_faces(bm,faces=bm.faces); bm.to_mesh(well.data); bm.free()
        # lip
        A=[]; 
        for k in range(33):
            a=math.radians(-12+204*k/32); px=wx+(P['arch']+.002)*math.cos(a); pz=wr+.005+(P['arch']+.002)*math.sin(a)
            hit,no,_,_=T.ray_cast(Vector((px,s*4,pz)),Vector((0,-s,0)))
            if hit: A.append((px,hit.y-s*.004,pz))
        tube(f'{N}_lip{i}',A,.011,paint,root)
    P['extra'](P,N,root,T,GT)
    bpy.data.objects.remove(smoothbody)
    # --- where the paint is on the texture: the two sides and the top ---
    for o in [o for o in COL.objects if o.parent==root and o.type=='MESH' and any(m and m.name==paint for m in o.data.materials)]:
        me=o.data; uv=me.uv_layers.new(name='UVMap') if not me.uv_layers else me.uv_layers[0]
        for p in me.polygons:
            c=p.center; up=abs(p.normal.z)>.80 and c.z>.72
            for li in p.loop_indices:
                x,y,z=me.vertices[me.loops[li].vertex_index].co; u=(2.8-x)/5.6
                if up: uv.data[li].uv=(u,.02+.44*(y+1.1)/2.2)
                elif c.y>=0: uv.data[li].uv=(u,.75+.25*(z-.2)/1.4)
                else: uv.data[li].uv=(1-u,.50+.25*(z-.2)/1.4)
    return root

SEC=[(0,0,0),(.78,0,0),(.95,.05,0),(1.0,.24,0),(1.0,.47,0),(.993,.56,0),(.972,.80,0),(.935,.955,0),(.84,1.0,.25),(.45,1.0,.8),(0,1.0,1.0)]
def plate_uv(o,ax,c,w,h,flip):
    uv=o.data.uv_layers.new(name='UVMap')
    for l in o.data.loops: v=o.data.vertices[l.vertex_index].co; uv.data[l.index].uv=((.5+flip*(v.y-c[1])/w),.5+(v.z-c[2])/h)

def police(P,N,root,T,GT):
    # front
    decal(N+'_grille',T,'+X',[(-.40,.555),(.40,.555),(.42,.715),(-.42,.715)],'black',.004,.012,16,5,root)
    for k in range(5): z=.575+.030*k; decal(f'{N}_bar{k}',T,'+X',[(-.40,z),(.40,z),(.402,z+.008),(-.402,z+.008)],'steel',.016,.008,16,1,root)
    for s in (1,-1):
        a,b=sorted((s*.47,s*.845)); decal(f'{N}_lampbed{s}',T,'+X',[(a,.55),(b,.55),(b,.71),(a,.715)],'black',.003,.01,12,5,root)
        a,b=sorted((s*.49,s*.70)); decal(f'{N}_head{s}',T,'+X',[(a,.565),(b,.565),(b,.698),(a,.700)],'head',.012,.014,10,5,root)
        a,b=sorted((s*.715,s*.83)); decal(f'{N}_front_amber{s}',T,'+X',[(a,.565),(b,.565),(b,.69),(a,.696)],'amber',.012,.012,6,4,root)
        # rear
        a,b=sorted((s*.52,s*.875)); decal(f'{N}_tailbed{s}',T,'-X',[(a,.635),(b,.635),(b,.86),(a,.86)],'black',.003,.012,10,6,root)
        a,b=sorted((s*.63,s*.86)); decal(f'{N}_tail{s}',T,'-X',[(a,.65),(b,.65),(b,.845),(a,.845)],'tail',.014,.014,8,6,root)
        a,b=sorted((s*.535,s*.615)); decal(f'{N}_reverse{s}',T,'-X',[(a,.65),(b,.65),(b,.74),(a,.74)],'reverse',.014,.012,4,3,root); decal(f'{N}_rear_amber{s}',T,'-X',[(a,.752),(b,.752),(b,.845),(a,.845)],'amber',.014,.012,4,3,root)
        ax='+Y' if s>0 else '-Y'
        for k,x in enumerate((-.02,-.98)): decal(f'{N}_handle{s}{k}',T,ax,[(x-.085,.845),(x+.085,.845),(x+.085,.875),(x-.085,.875)],P['paint'],.018,.014,6,2,root)
        decal(f'{N}_trim{s}a',T,ax,[(-1.0,.50),(1.10,.50),(1.10,.545),(-1.0,.545)],'black',.004,.012,30,2,root)
        decal(f'{N}_marker{s}',T,ax,[(2.18,.60),(2.36,.60),(2.36,.66),(2.18,.665)],'amber',.004,.008,4,2,root)
        # mirrors
        m=box(f'{N}_mirror{s}',(.60,s*1.01,1.045),(.10,.19,.125),P['paint'],.035,4,root); box(f'{N}_mirrorarm{s}',(.61,s*.90,1.0),(.06,.12,.035),'black',.01,2,root)
        # spotlight
        cyl(f'{N}_spot{s}',(.72,s*.86,1.13),.062,.11,'chrome','X',28,root); cyl(f'{N}_spotlens{s}',(.779,s*.86,1.13),.054,.006,'lamp','X',28,root)
        tube(f'{N}_spotarm{s}',[(.68,s*.86,1.10),(.66,s*.80,1.04)],.012,'chrome',root)
    # bumpers
    for nm,x0,sg in (('fb',2.50,1),('rb',-2.53,-1)):
        pts=[(x0-sg*.62,.985,.445),(x0-sg*.22,.975,.445),(x0+sg*.03,.90,.445),(x0+sg*.125,.70,.445),(x0+sg*.165,.35,.445),(x0+sg*.175,0,.445)]; pts=pts+[(x,-y,z) for x,y,z in pts[-2::-1]]
        # a rounded bar following the ends
        v=[]; f=[]; prof=[(-.035,-.115),(.012,-.105),(.022,-.05),(.022,.045),(.008,.085),(-.035,.09)]; path=roundpath(pts,.08,4); k=len(prof)
        for i,p in enumerate(path):
            d=(path[min(i+1,len(path)-1)]-path[max(i-1,0)]).normalized(); no=Vector((d.y,-d.x,0))*(1 if sg>0 else -1)
            if no.x*sg<-.2 or (abs(no.x)<.2 and no.y*p.y<0): no=-no
            v+=[tuple(p+no*a+Vector((0,0,b))) for a,b in prof]
        f=[(i*k+j,i*k+(j+1)%k,(i+1)*k+(j+1)%k,(i+1)*k+j) for i in range(len(path)-1) for j in range(k)]+[tuple(range(k)),tuple((len(path)-1)*k+j for j in range(k))]
        o=recalc(obj(f'{N}_{nm}',v,f,P['paint'],True,root)); autosmooth(o,50)
        box(f'{N}_{nm}strip',(x0+sg*.196,0,.455),(.012,1.25,.05),'black',.004,2,root)
    # push bumper
    for s in (1,-1):
        tube(f'{N}_push{s}',roundpath([(2.62,s*.36,.34),(2.80,s*.36,.36),(2.82,s*.36,.74),(2.74,s*.34,.80)],.05),.026,'black',root)
        box(f'{N}_pad{s}',(2.852,s*.36,.55),(.03,.075,.36),'rubber',.012,2,root)
        tube(f'{N}_wing{s}',roundpath([(2.81,s*.36,.70),(2.77,s*.72,.70),(2.60,s*.93,.68),(2.60,s*.93,.50),(2.77,s*.72,.48),(2.81,s*.36,.48)],.07),.018,'black',root)
    for z in (.42,.70): tube(f'{N}_pushbar{z}',[(2.81,-.36,z),(2.81,.36,z)],.022,'black',root)
    # rear plate, in its recess
    decal(N+'_platebed',T,'-X',[(-.23,.655),(.23,.655),(.23,.835),(-.23,.835)],'black',.002,.006,6,4,root)
    # exhaust, antennas
    cyl(N+'_pipe',(-2.62,-.55,.305),.032,.16,'chrome','X',20,root)
    for y,x,h in ((.18,-1.95,.62),(-.30,-2.05,.40),(0,-.72,.22)): z0=1.02 if x<-1.5 else 1.50; tube(f'{N}_ant{y}',[(x,y,z0),(x-.03*h,y,z0+h)],.004,'black',root); cyl(f'{N}_antb{y}',(x,y,z0+.012),.022,.03,'black','Z',16,root)
    # the light bar: a base, lamps in two rows facing front and back, a clear cover
    bx,bz=-.32,1.545
    box(N+'_barbase',(bx,0,bz-.022),(.30,1.24,.035),'black',.014,3,root); 
    for s in (1,-1): box(f'{N}_barfoot{s}',(bx,s*.50,bz-.055),(.16,.05,.055),'black',.01,2,root)
    c=box(N+'_barcover',(bx,0,bz+.030),(.285,1.22,.07),'barglass',.026,4,root)
    for i in range(8):
        y=(i-3.5)*.148
        for fr,dx in (('F',.112),('R',-.112)): box(f'{N}_led{fr}{i}',(bx+dx,-y,bz+.026),(.022,.128,.042),'led',.006,2,root)
    for s in (1,-1): box(f'{N}_ledS{0 if s<0 else 1}',(bx,s*.592,bz+.026),(.15,.02,.042),'led',.006,2,root)
    # cabin
    box(N+'_dash',(.60,0,.90),(.42,1.50,.26),'cabin',.09,4,root); box(N+'_floor',(-.3,0,.46),(2.2,1.5,.05),'cabin',0,1,root); box(N+'_hoodcluster',(.44,.38,1.02),(.20,.36,.10),'cabin',.04,3,root)
    quad(N+'_gauges',(.330,.38,1.012),.25,.066,root)
    for s in (1,-1):
        box(f'{N}_seat{s}',(-.22,s*.38,.62),(.52,.50,.18),'cabin',.07,4,root); box(f'{N}_back{s}',(-.50,s*.38,.94),(.16,.48,.62),'cabin',.07,4,root,None); box(f'{N}_rest{s}',(-.53,s*.38,1.29),(.10,.24,.15),'cabin',.045,4,root)
        box(f'{N}_doorin{s}',(-.3,s*.80,.78),(2.0,.05,.42),'cabin',.02,2,root)
    box(N+'_rearseat',(-1.12,0,.72),(.30,1.36,.50),'cabin',.08,4,root)
    for k in range(9): y=(k-4)*.155; tube(f'{N}_cage{k}',[(-.70,y,.60),(-.70,y,1.40)],.006,'black',root)
    for z in (1.02,1.38): tube(f'{N}_cageh{z}',[(-.70,-.64,z),(-.70,.64,z)],.012,'black',root)
    st=lathe(N+'_wheel_rim',[(.175+.013*math.cos(a*math.pi/6),.013*math.sin(a*math.pi/6)) for a in range(12)],'cabin',48,root,True); R=Matrix.Translation((.20,.38,.98))@Matrix.Rotation(math.radians(-66),4,'Y')@Matrix.Rotation(math.pi/2,4,'X'); st.data.transform(R)
    hub=cyl(N+'_wheel_hub',(0,0,0),.055,.03,'cabin','Y',24,root); hub.data.transform(R)
    for a in (0,140,220): sp=box(f'{N}_spoke{a}',(.088,0,0),(.17,.016,.034),'cabin',.005,2,root); sp.data.transform(R@Matrix.Rotation(math.radians(a),4,'Y'))
    tube(N+'_column',[(.22,.38,.97),(.50,.38,.86)],.03,'cabin',root)
    # the laptop, on its arm, turned to the driver
    LM=Matrix.Translation((.20,-.02,.93))@Matrix.Rotation(math.radians(-24),4,'Z')
    a=box(N+'_lapbase',(-.02,0,0),(.24,.34,.022),'black',.006,2,root); a.data.transform(LM)
    a=box(N+'_keys',(-.045,0,.0125),(.13,.29,.004),'cabin',.002,1,root); a.data.transform(LM)
    TL=LM@Matrix.Translation((.105,0,.012))@Matrix.Rotation(math.radians(14),4,'Y')
    a=box(N+'_laplid',(.006,0,.115),(.014,.34,.23),'black',.006,2,root); a.data.transform(TL)
    w,h=.312,.176; sc=obj(N+'_mdt',[(-.0025,w/2,.118-h/2),(-.0025,-w/2,.118-h/2),(-.0025,-w/2,.118+h/2),(-.0025,w/2,.118+h/2)],[(0,1,2,3)],'screen',False,root); uv=sc.data.uv_layers.new(name='UVMap')
    for li,c2 in zip(sc.data.polygons[0].loop_indices,((0,0),(1,0),(1,1),(0,1))): uv.data[li].uv=c2
    sc.data.transform(TL)
    if sc.data.polygons[0].normal.x>0: print('mdt faces the wrong way')
    tube(N+'_laparm',[(.22,-.03,.92),(.24,-.05,.55)],.022,'black',root)
    box(N+'_radio',(.36,-.05,.80),(.05,.19,.07),'black',.008,2,root); box(N+'_radiolcd',(.3335,-.05,.812),(.002,.11,.022),'screen',0,1,root)
    tag(P,N,root,T,(.0,.745))

def quad(name,c,w,h,root):
    o=obj(name,[(c[0],c[1]+w/2,c[2]-h/2),(c[0],c[1]-w/2,c[2]-h/2),(c[0],c[1]-w/2,c[2]+h/2),(c[0],c[1]+w/2,c[2]+h/2)],[(0,1,2,3)],'screen',False,root); uv=o.data.uv_layers.new(name='UVMap')
    for li,c2 in zip(o.data.polygons[0].loop_indices,((0,0),(1,0),(1,1),(0,1))): uv.data[li].uv=c2
    return o
def tag(P,N,root,T,c):
    w,h=.36,.178; hit,no,_,_=T.ray_cast(Vector((-4,0,c[1])),Vector((1,0,0))); x=hit.x-.014; z=c[1]
    sl=math.atan2(-no.z,-no.x) if False else 0
    o=obj(N+'_plate',[(x,w/2,z-h/2),(x,-w/2,z-h/2),(x,-w/2,z+h/2),(x,w/2,z+h/2)],[(0,1,2,3)],'plate',False,root); uv=o.data.uv_layers.new(name='UVMap')
    for li,c2 in zip(o.data.polygons[0].loop_indices,((0,0),(1,0),(1,1),(0,1))): uv.data[li].uv=c2
    if o.data.polygons[0].normal.x>0: print('plate faces the wrong way')
    box(N+'_plateframe',(x+.006,0,z),(.008,w+.022,h+.022),'black',.003,2,root)

def coupe(P,N,root,T,GT):
    for s in (1,-1):
        a,b=sorted((s*.46,s*.82)); decal(f'{N}_lampbed{s}',T,'+X',[(a,.50),(b,.50),(b,.60),(a,.605)],'black',.003,.01,12,4,root)
        a,b=sorted((s*.48,s*.80)); decal(f'{N}_head{s}',T,'+X',[(a,.512),(b,.512),(b,.59),(a,.594)],'head',.012,.012,12,4,root)
        # a wide band of lamps across the back, ribbed
        a,b=sorted((s*.27,s*.86)); decal(f'{N}_tailbed{s}',T,'-X',[(a,.60),(b,.60),(b,.79),(a,.79)],'black',.003,.012,16,6,root)
        a,b=sorted((s*.545,s*.845)); decal(f'{N}_tail{s}',T,'-X',[(a,.612),(b,.612),(b,.778),(a,.778)],'tail',.014,.010,10,6,root)
        a,b=sorted((s*.42,s*.535)); decal(f'{N}_rear_amber{s}',T,'-X',[(a,.612),(b,.612),(b,.778),(a,.778)],'amber',.014,.010,5,6,root)
        a,b=sorted((s*.29,s*.41)); decal(f'{N}_reverse{s}',T,'-X',[(a,.612),(b,.612),(b,.778),(a,.778)],'reverse',.014,.010,5,6,root)
        for k in range(5): z=.632+.030*k; a,b=sorted((s*.285,s*.855)); decal(f'{N}_rib{s}{k}',T,'-X',[(a,z),(b,z),(b,z+.007),(a,z+.007)],'black',.026,.006,16,1,root)
        ax='+Y' if s>0 else '-Y'
        decal(f'{N}_handle{s}',T,ax,[(-.62,.775),(-.46,.775),(-.46,.80),(-.62,.80)],'black',.006,.010,5,2,root)
        for k in range(4): decal(f'{N}_vent{s}{k}',T,ax,[(-1.02-.0*k,.50+.045*k),(-.62,.50+.045*k),(-.62,.515+.045*k),(-1.02,.515+.045*k)],'black',.003,.006,8,1,root)
        box(f'{N}_mirror{s}',(.45,s*.99,.96),(.11,.17,.10),P['paint'],.035,4,root); box(f'{N}_mirrorarm{s}',(.46,s*.89,.93),(.05,.12,.03),'black',.01,2,root)
        cyl(f'{N}_pipe{s}',(-2.36,s*.52,.29),.036,.16,'chrome','X',20,root)
    decal(N+'_lowblack',T,'-X',[(-.86,.335),(.86,.335),(.86,.43),(-.86,.43)],'black',.004,.01,20,3,root)
    decal(N+'_platebed',T,'-X',[(-.24,.60),(.24,.60),(.24,.79),(-.24,.79)],'black',.002,.006,6,4,root)
    decal(N+'_grille',T,'+X',[(-.42,.36),(.42,.36),(.42,.44),(-.42,.44)],'black',.004,.012,14,3,root)
    # a small wing
    box(N+'_wing',(-2.08,0,1.045),(.20,1.58,.028),P['paint'],.012,3,root)
    for s in (1,-1): box(f'{N}_wingfoot{s}',(-2.08,s*.66,.985),(.12,.035,.11),P['paint'],.01,2,root)
    box(N+'_dash',(.42,0,.80),(.36,1.40,.20),'cabin',.07,3,root); box(N+'_floor',(-.3,0,.42),(1.9,1.4,.05),'cabin',0,1,root)
    for s in (1,-1): box(f'{N}_seat{s}',(-.30,s*.36,.56),(.5,.48,.16),'cabin',.06,3,root); box(f'{N}_back{s}',(-.60,s*.36,.86),(.16,.46,.56),'cabin',.07,4,root); box(f'{N}_rest{s}',(-.63,s*.36,1.15),(.10,.22,.13),'cabin',.04,3,root)
    # someone at the wheel
    box(N+'_driver',(-.42,.36,.88),(.22,.42,.42),'cabin',.10,4,root); cyl(N+'_neck',(-.42,.36,1.08),.05,.10,'cabin','Z',16,root)
    bm=bmesh.new(); bmesh.ops.create_uvsphere(bm,u_segments=20,v_segments=14,radius=.105); me=bpy.data.meshes.new('h'); bm.to_mesh(me); bm.free(); h=bpy.data.objects.new(N+'_headtop',me); COL.objects.link(h); me.materials.append(MATS['cabin']); h.parent=root; me.transform(Matrix.Translation((-.42,.36,1.155))); autosmooth(h,80)
    tag(P,N,root,T,(0,.695))

SEDAN=dict(name='police',well=.33,paint='paint',extra=police,section=SEC,crease={4:.55,7:.45,2:.3},wheels=(-1.46,1.56),wr=.338,arch=.405,track=.835,rim='steel',holes=14,holer=.020,cabin=(-1.30,.72,.80),
 stations=[(-2.62,.74,.42,.84,0),(-2.61,.86,.36,.92,.01),(-2.55,.925,.32,.985,.02),(-2.38,.955,.30,1.012,.028),(-1.9,.970,.28,1.022,.032),(-1.2,.980,.27,1.015,.03),(-.4,.985,.27,1.00,.03),(.4,.985,.27,.985,.03),(.95,.98,.27,.965,.04),(1.5,.972,.28,.92,.05),(2.05,.955,.29,.862,.05),(2.40,.925,.32,.805,.04),(2.54,.875,.36,.76,.02),(2.57,.76,.42,.70,0)],
 green=[(.955,1.02,-1.78,.875,.16),(1.02,.93,-1.66,.850,.16),(1.12,.72,-1.52,.812,.15),(1.24,.46,-1.34,.762,.15),(1.36,.18,-1.13,.702,.15),(1.425,.02,-.99,.655,.15),(1.458,-.08,-.89,.60,.16),(1.478,-.20,-.77,.48,.17),(1.486,-.34,-.63,.28,.13)],
 side=[[(.665,1.045),(-.335,1.045),(-.335,1.375),(.105,1.375)],[(-.415,1.045),(-1.27,1.045),(-1.03,1.375),(-.415,1.375)]],
 screen=[(.735,.585,1.03,1.415),(.705,.56,1.045,1.40)])
COUPE=dict(name='coupe',well=.30,paint='paint2',extra=coupe,section=SEC,crease={4:.75,7:.6,2:.3},wheels=(-1.32,1.36),wr=.330,arch=.392,track=.835,rim='chrome',holes=5,holer=.036,cabin=(-1.10,.55,.77),
 stations=[(-2.34,.80,.36,.80,0),(-2.33,.90,.31,.87,.008),(-2.27,.945,.28,.918,.014),(-2.0,.965,.25,.930,.02),(-1.3,.980,.23,.925,.022),(-.5,.980,.22,.900,.022),(.3,.975,.22,.872,.022),(.8,.97,.22,.845,.03),(1.4,.96,.23,.79,.035),(1.95,.94,.24,.705,.03),(2.25,.90,.27,.64,.02),(2.38,.84,.31,.59,.01),(2.41,.72,.36,.545,0)],
 green=[(.85,.98,-1.90,.86,.16),(.91,.84,-1.72,.835,.16),(1.00,.58,-1.50,.790,.15),(1.09,.32,-1.26,.738,.15),(1.17,.06,-1.03,.680,.15),(1.215,-.10,-.88,.630,.15),(1.238,-.20,-.78,.57,.16),(1.252,-.32,-.66,.44,.15),(1.257,-.42,-.56,.24,.06)],
 side=[[(.50,.925),(-.62,.925),(-.56,1.165),(.00,1.165)],[(-.70,.925),(-1.22,.925),(-.92,1.165),(-.64,1.165)]],
 screen=[(.715,.555,.905,1.205),(.69,.54,.935,1.195)])
a=car(SEDAN); b=car(COUPE)
# wheels turn about their own middle: their parts hang on an empty there
polys=sum(len(o.data.polygons) for o in COL.objects if o.type=='MESH'); print('faces',polys)
def join(root,keep):
    by={}
    for o in [o for o in COL.objects if o.type=='MESH' and o.parent==root and not any(k in o.name for k in keep)]: by.setdefault(o.data.materials[0].name,[]).append(o)
    for m,l in by.items():
        if len(l)<2: l[0].name=f'{root.name}_{m}'; continue
        for o in l:
            if not o.data.uv_layers: o.data.uv_layers.new(name='UVMap')
        with bpy.context.temp_override(active_object=l[0],selected_editable_objects=l,selected_objects=l,object=l[0]): bpy.ops.object.join()
        l[0].name=f'{root.name}_{m}'
if '--parts' not in args:
    for r in (a,b): join(r,('_led','_plate','_mdt','_gauges','_radiolcd','_body','_top')) if False else join(r,('_led','_mdt','_gauges','_radiolcd','_plate'))
    for e in [o for o in COL.objects if o.type=='EMPTY' and 'wheel' in o.name]: join(e,())
bpy.context.view_layer.update()
for o in COL.objects:
    if o.type=='MESH': o.data.use_auto_smooth=True
bpy.ops.export_scene.gltf(filepath=args[0],export_format='GLB',export_yup=True,export_apply=True,export_materials='EXPORT',export_animations=False,export_normals=True,export_tangents=False)
import time; bpy.ops.wm.save_as_mainfile(filepath=args[0][:-4]+'.blend'); print('saved')
