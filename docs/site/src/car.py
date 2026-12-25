# blender -b -P car.py -- out.glb   A police SUV and a coupe of our own, built from curves.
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
        a,b,c=[Vector((*poly[(i+d)%k],0)) for d in (-1,0,1)]; p=b+(a-b).normalized()*min(r,(a-b).length*.45); q=b+(c-b).normalized()*min(r,(c-b).length*.45)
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

def quad(name,c,w,h,root):
    o=obj(name,[(c[0],c[1]+w/2,c[2]-h/2),(c[0],c[1]-w/2,c[2]-h/2),(c[0],c[1]-w/2,c[2]+h/2),(c[0],c[1]+w/2,c[2]+h/2)],[(0,1,2,3)],'screen',False,root); uv=o.data.uv_layers.new(name='UVMap')
    for li,c2 in zip(o.data.polygons[0].loop_indices,((0,0),(1,0),(1,1),(0,1))): uv.data[li].uv=c2
    return o
def tag(P,N,root,T,c):
    w,h=.36,.178; x=min(T.ray_cast(Vector((-4,0,c[1]+d)),Vector((1,0,0)))[0].x for d in (-h/2,0,h/2))-.014; z=c[1]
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

# ---------------------------------------------------------------- the patrol car: a big seven seat SUV
def lerp(T,x): # a table [(x,value),...], smooth between its points
    if x<=T[0][0]: return T[0][1]
    for (a,p),(b,q) in zip(T,T[1:]):
        if x<=b: t=(x-a)/(b-a); return p+(q-p)*t
    return T[-1][1]
def smooth(a,b,x): t=max(0,min(1,(x-a)/(b-a))); return t*t*(3-2*t)
def resample(p,n):
    d=[0]
    for a,b in zip(p,p[1:]): d.append(d[-1]+math.dist(a,b))
    out=[]; j=0
    for i in range(n):
        s=d[-1]*i/(n-1)
        while j<len(d)-2 and d[j+1]<s: j+=1
        t=(s-d[j])/max(1e-9,d[j+1]-d[j]); out.append(tuple(p[j][k]+(p[j+1][k]-p[j][k])*t for k in range(2)))
    return out
def plan(xf,xr,w,df,dr,n=3.0,na=20,ns=84,nr=18,bow=0.): # half an outline seen from above, from the middle of the front to the middle of the back
    q=[k/60 for k in range(61)]
    f=[(xf-df*(1-(1-t**n)**(1/n)),w*t) for t in [math.sin(a*math.pi/2) for a in q]]; r=[(xr+dr*(1-(1-t**n)**(1/n))+bow*t*t*(t<1),w*t) for t in [math.sin(a*math.pi/2) for a in reversed(q)]]
    f=resample(f,na); r=resample(r,nr); s=[(f[-1][0]+(r[0][0]-f[-1][0])*k/ns,w) for k in range(1,ns)]
    return f+s+r
def shell(name,rows,m,parent,capz=None,capn=9,floor=False): # rows of half outlines [(x,y,z)...], mirrored; closed on top by rungs from side to side
    k=len(rows[0]); V=[]; F=[]
    for r in rows: V+=[tuple(p) for p in r]+[(p[0],-p[1],p[2]) for p in r]
    W=2*k
    for i in range(len(rows)-1):
        for j in range(k-1):
            a=i*W+j; F.append((a,a+1,a+1+W,a+W)); b=a+k; F.append((b+1,b,b+W,b+1+W))
    if capz:
        t=(len(rows)-1)*W; grid=[]
        for j in range(k):
            x,y,z=rows[-1][j]; line=[t+j]
            for c in range(1,capn): v=1-2*c/capn; V.append((x,y*v,z+capz(x,y*v,y))); line.append(len(V)-1)
            line.append(t+k+j); grid.append(line)
        for g,h in zip(grid,grid[1:]):
            for c in range(capn): F.append((g[c],g[c+1],h[c+1],h[c]))
    if floor:
        for j in range(k-1): F.append((j,k+j,k+j+1,j+1))
    o=obj(name,V,F,m,True,parent); bm=bmesh.new(); bm.from_mesh(o.data); bmesh.ops.remove_doubles(bm,verts=bm.verts,dist=2e-4); bmesh.ops.dissolve_degenerate(bm,edges=bm.edges,dist=1e-5); bmesh.ops.recalc_face_normals(bm,faces=bm.faces)
    t=max(bm.faces,key=lambda f:f.calc_center_median().z)
    if t.normal.z<0: bmesh.ops.reverse_faces(bm,faces=bm.faces)
    bm.to_mesh(o.data); bm.free(); return o
def closed(o,what):
    bm=bmesh.new(); bm.from_mesh(o.data); bad=[e for e in bm.edges if not e.is_manifold]; v=bm.calc_volume(signed=True); bm.free(); print(what,'open edges',len(bad),'volume',round(v,3))
def around(name,tree,c,poly,m,off=.004,thick=0.,nu=16,nv=6,parent=None): # like decal, but thrown from all round: poly corners are (angle in degrees, z), angles from the front to the left, seen from c
    vs=[]
    for j in range(nv+1):
        for i in range(nu+1):
            u,v=i/nu,j/nv; a,z=[(1-v)*((1-u)*poly[0][k]+u*poly[1][k])+v*((1-u)*poly[3][k]+u*poly[2][k]) for k in (0,1)]
            d=Vector((math.cos(math.radians(a)),math.sin(math.radians(a)),0)); hit,no,_,_=tree.ray_cast(Vector((c[0],c[1],z))+d*4,-d)
            if hit is None: print('around: off the surface',name); hit=Vector((c[0],c[1],z))+d; no=d
            if no.dot(d)<0: no=-no
            vs.append(hit+no*off)
    W=nu+1; f=[(j*W+i,j*W+i+1,(j+1)*W+i+1,(j+1)*W+i) for j in range(nv) for i in range(nu)]; o=obj(name,vs,f,m,True,parent); d=o.data.polygons[len(f)//2]
    if d.normal.dot(d.center-Vector((c[0],c[1],d.center.z)))<0: o.data.flip_normals()
    if thick: md=o.modifiers.new('t','SOLIDIFY'); md.thickness=thick; md.offset=1; apply(o); bev(o,min(.008,thick*.45),2,50); autosmooth(o,40)
    return o
def ring(name,tree,ax,poly,r,m,parent,off=.0): # a seal round an opening
    s=1 if ax[0]=='+' else -1; i='XYZ'.index(ax[1]); pts=[]
    P=poly+poly[:1]
    for a,b in zip(P,P[1:]):
        k=max(1,int(math.dist(a,b)/.07))
        for t in range(k): pts.append((a[0]+(b[0]-a[0])*t/k,a[1]+(b[1]-a[1])*t/k))
    out=[]
    for a,b in pts+pts[:1]:
        o=Vector((s*4,a,b)) if i==0 else Vector((a,s*4,b)); d=Vector((-s,0,0)) if i==0 else Vector((0,-s,0)); hit,no,_,_=tree.ray_cast(o,d)
        if hit: out.append(hit-d*off)
    return tube(name,out,r,m,parent,8)

WX,WR,TR=1.48,.385,.845
SIDE=[(.27,.880),(.33,.905),(.40,.930),(.48,.950),(.56,.966),(.64,.978),(.70,.984),(.725,.974),(.78,.962),(.86,.964),(.94,.970),(1.02,.975),(1.06,.973),(1.10,.962),(1.15,.944),(1.19,.920),(1.215,.892),(1.23,.86)]
NOSE=[(.27,2.33),(.32,2.40),(.42,2.425),(.50,2.40),(.62,2.392),(.74,2.405),(.80,2.385),(.92,2.375),(1.0,2.345),(1.06,2.315),(1.10,2.285),(1.14,2.235),(1.17,2.17),(1.20,2.08),(1.23,1.98)]
TAIL=[(.27,-2.60),(.36,-2.68),(.46,-2.745),(.62,-2.755),(.68,-2.740),(.705,-2.690),(.80,-2.678),(.95,-2.668),(1.10,-2.640),(1.17,-2.625),(1.215,-2.61),(1.23,-2.60)]
HOOD=[(-3,1.23),(.85,1.23),(1.05,1.232),(1.3,1.222),(1.6,1.205),(1.9,1.180),(2.1,1.150),(2.25,1.115),(2.42,1.07)]
def suv(N,paint):
    root=bpy.data.objects.new(N,None); COL.objects.link(root)
    # --- the lower body ---
    H=[k/34 for k in range(35)]; Z=[.27+(1.23-.27)*(t if t<.8 else .8+(t-.8)*1.0) for t in H]; rows=[]
    for z in Z:
        o=plan(lerp(NOSE,z),lerp(TAIL,z),lerp(SIDE,z),.70,.58,bow=.0); r=[]
        for x,y in o:
            zt=lerp(HOOD,x); zz=.27+(z-.27)*(zt-.27)/.96; w=1.0
            # the wheel arches stand out, and the hips behind the back door
            for wx,k in ((WX,.026),(-WX,.034)):
                d=math.hypot(x-wx,zz-.39); w+=k*smooth(.74,.52,d)*smooth(.10,.45,zz)*(y>.6)
            # a hollow along the doors, under the shoulder line
            w-=.010*smooth(.95,.6,x)*smooth(-1.25,-.8,x)*math.exp(-((zz-.80)/.055)**2)*(y>.9)
            r.append((x,y*w,zz))
        rows.append(r)
    def crown(x,y,w):
        c=.030*(1-(y/max(w,.01))**2) if x>.9 else .010*(1-(y/max(w,.01))**2)
        if x>1.0: e=smooth(2.36,2.0,x); c+=e*(.016*smooth(.47,.40,abs(y))-.007*smooth(.21,.16,abs(y))+.020*smooth(.62,.80,abs(y))*smooth(.93,.84,abs(y)))
        return c
    body=shell(N+'_body',rows,paint,root,crown,22,True); T=bvh(body); closed(body,'body')
    for wx in (WX,-WX):
        for s in (1,-1): cut(body,cyl('c',(wx,s*.92,WR+.012),.452,.62,'black','Y',72))
    body.data.materials.clear(); body.data.materials.append(MATS[paint]); c=box('c',(-.55,0,1.02),(3.30,1.62,1.0),'black'); cut(body,c); body.data.materials.clear(); body.data.materials.append(MATS[paint]); body.data.materials.append(MATS['cabin'])
    for p in body.data.polygons: q=p.center; p.material_index=1 if (-2.202<q.x<1.102 and abs(q.y)<.812 and .515<q.z<1.21) else 0
    autosmooth(body,34)
    # --- glass, pillars and roof ---
    G=[(1.205,1.245,-2.628,.892),(1.235,1.215,-2.606,.880),(1.30,1.119,-2.552,.856),(1.38,.99,-2.468,.829),(1.46,.862,-2.384,.800),(1.54,.722,-2.296,.770),(1.61,.592,-2.215,.744),(1.665,.480,-2.150,.722),(1.705,.385,-2.10,.700),(1.732,.30,-2.055,.670),(1.750,.20,-2.00,.622)]
    rows=[[(x,y,z) for x,y in plan(xf,xr,w,.40,.27,3.2,bow=.03)] for z,xf,xr,w in G]
    gh=shell(N+'_top',rows,paint,root,lambda x,y,w: .022*(1-(y/max(w,.01))**2)*smooth(.35,-.2,x)*smooth(-2.1,-1.4,x)+.004*(1-(y/max(w,.01))**2),14); GT=bvh(gh)
    md=gh.modifiers.new('t','SOLIDIFY'); md.thickness=.045; md.offset=-1; gh.data.materials.append(MATS['cabin']); md.material_offset=1; md.use_rim=True; apply(gh); closed(gh,'top')
    WIN=[[(.655,1.250),(-.205,1.240),(-.228,1.645),(.150,1.638)],[(-.352,1.240),(-1.205,1.255),(-1.030,1.600),(-.975,1.647),(-.372,1.647)],[(-1.690,1.240),(-2.330,1.240),(-2.030,1.622),(-1.400,1.622),(-1.385,1.575)]]
    for i,poly in enumerate(WIN):
        r=rounded(poly,.045 if i<2 else .07,5); cut(gh,prism('c',r,'Y',-2,2))
        xs=[p[0] for p in poly]; big=[(max(xs)+.03,1.225),(min(xs)-.03,1.225),(min(xs)-.03,1.66),(max(xs)+.03,1.66)]
        for s,ax in ((1,'+Y'),(-1,'-Y')):
            # the glass, in the shape of the opening
            g=decal(f'{N}_glass{i}{ax[0]}',GT,ax,big,'glass',-.010,0,18,8,root); bm=bmesh.new(); bm.from_mesh(g.data)
            for a,b in zip(r,r[1:]+r[:1]):
                n=Vector((b[1]-a[1],0,-(b[0]-a[0]))); mid=Vector((sum(p[0] for p in r)/len(r)-a[0],0,sum(p[1] for p in r)/len(r)-a[1]))
                if n.dot(mid)>0: n=-n
                if n.length>1e-6: bmesh.ops.bisect_plane(bm,geom=bm.verts[:]+bm.edges[:]+bm.faces[:],plane_co=Vector((a[0],0,a[1]))+n.normalized()*.012,plane_no=n,clear_outer=True)
            bm.to_mesh(g.data); bm.free(); ring(f'{N}_seal{i}{ax[0]}',GT,ax,r,.009,'black',root,.001)
    for s,ax in ((1,'+Y'),(-1,'-Y')):
        decal(f'{N}_bpillar{s}',GT,ax,[(-.200,1.236),(-.357,1.236),(-.378,1.650),(-.224,1.650)],'black',.003,.004,4,8,root); decal(f'{N}_divider{s}',GT,ax,[(-.985,1.245),(-1.012,1.245),(-1.012,1.640),(-.985,1.640)],'black',-.003,.006,2,8,root)
        decal(f'{N}_belt{s}',GT,ax,[(.70,1.222),(-2.36,1.222),(-2.36,1.238),(.68,1.238)],'black',.004,.005,60,1,root)
    for k,ax,(w0,w1,z0,z1),lim in (('f','+X',(.735,.600,1.262,1.668),(-.2,3)),('r','-X',(.700,.575,1.285,1.622),(-3,-1.7))):
        poly=[(-w0,z0),(w0,z0),(w1,z1),(-w1,z1)]; r=rounded(poly,.06); cut(gh,prism('c',r,'X',*lim)); decal(f'{N}_glass_{k}',GT,ax,poly,'glass',-.012,0,20,9,root); ring(f'{N}_sealx{k}',GT,ax,r,.009,'black',root,.001)
    autosmooth(gh,30)
    # the spoiler over the back window, and the roof's ribs
    v=[]; f=[]; n=17
    for i in range(n):
        y=-.66+1.32*i/(n-1); b=.055*(y/.66)**2
        v+=[(-1.98,y,1.752-.028*(y/.66)**2),(-2.17+b,y,1.742-.030*(y/.66)**2),(-2.262+b,y,1.722-.030*(y/.66)**2),(-2.255+b,y,1.703-.030*(y/.66)**2),(-2.06+b,y,1.690-.03*(y/.66)**2)]
    f=[(i*5+j,i*5+(j+1)%5,(i+1)*5+(j+1)%5,(i+1)*5+j) for i in range(n-1) for j in range(5)]+[tuple(range(5)),tuple((n-1)*5+j for j in range(5))]
    autosmooth(recalc(obj(N+'_spoiler',v,f,paint,True,root)),40); box(N+'_stoplamp',(-2.252,0,1.712),(.018,.34,.014),'tail',.003,2,root)
    for y in (.20,.40,.58):
        for s in (1,-1): box(f'{N}_rib{s}{y}',(-.98,s*y,1.7705-.050*(y/.72)**2.2),(1.90,.016,.012),paint,.004,2,root)
    # --- wheels: black steel, a chrome cap ---
    tw=.122
    for i,(wx,s) in enumerate([(WX,1),(WX,-1),(-WX,1),(-WX,-1)]):
        e=bpy.data.objects.new(f'{N}_wheel{i}',None); COL.objects.link(e); e.parent=root; e.location=(wx,s*TR,WR); o=s
        lathe(f'{N}_tire{i}',[(.236,-tw+.01),(.315,-tw),(WR-.030,-tw+.008),(WR-.006,-tw+.026),(WR,-tw+.05),(WR,-.052),(WR-.007,-.048),(WR-.007,-.040),(WR,-.036),(WR,-.004),(WR-.007,0),(WR-.007,.008),(WR,.012),(WR,.046),(WR-.007,.050),(WR-.007,.058),(WR,.062),(WR,tw-.05),(WR-.006,tw-.026),(WR-.030,tw-.008),(.315,tw),(.236,tw-.01)],'rubber',84,e)
        lathe(f'{N}_rim{i}',[(.243,o*(tw+.001)),(.232,o*(tw+.003)),(.224,o*(tw-.006)),(.216,o*(tw-.034)),(.206,o*(tw-.060)),(.182,o*(tw-.064)),(.155,o*(tw-.040)),(.118,o*(tw-.026)),(.090,o*(tw-.030)),(.072,o*(tw-.030))],'black',84,e)
        lathe(f'{N}_cap{i}',[(.072,o*(tw-.030)),(.066,o*(tw-.006)),(.050,o*(tw+.004)),(.026,o*(tw+.010)),(0,o*(tw+.012))],'chrome',40,e)
        for h in range(16): a=2*math.pi*h/16; q=box(f'{N}_slot{i}_{h}',(0,0,0),(.030,.022,.046),'cabin',.008,2,e); q.data.transform(Matrix.Translation((.170*math.cos(a),o*(tw-.054),.170*math.sin(a)))@Matrix.Rotation(-a,4,'Y'))
        for h in range(5): a=2*math.pi*h/5+.3; cyl(f'{N}_nut{i}_{h}',(.098*math.cos(a),o*(tw-.020),.098*math.sin(a)),.011,.022,'chrome','Y',8,e)
        cyl(f'{N}_drum{i}',(0,-o*.02,0),.215,.10,'black','Y',32,e)
        well=cyl(f'{N}_well{i}',(wx,s*(TR-.115),WR+.012),.455,.46,'black','Y',56,root); bm=bmesh.new(); bm.from_mesh(well.data); outer=[f for f in bm.faces if abs(f.normal.y)>.9 and f.calc_center_median().y*s>(TR-.115)]; bmesh.ops.delete(bm,geom=outer,context='FACES'); bmesh.ops.bisect_plane(bm,geom=bm.verts[:]+bm.edges[:]+bm.faces[:],plane_co=(0,0,.30),plane_no=(0,0,-1),clear_outer=True); bmesh.ops.reverse_faces(bm,faces=bm.faces); bm.to_mesh(well.data); bm.free()
        A=[]
        for k in range(41):
            a=math.radians(-14+208*k/40); px=wx+.455*math.cos(a); pz=WR+.012+.455*math.sin(a); hit,no,_,_=T.ray_cast(Vector((px,s*4,pz)),Vector((0,-s,0)))
            if hit: A.append((px,hit.y-s*.006,pz))
        tube(f'{N}_lip{i}',A,.013,paint,root)
    # --- the face ---
    decal(N+'_grille',T,'+X',[(-.445,.775),(.445,.775),(.495,1.035),(-.495,1.035)],'black',.003,.010,20,8,root)
    for k in range(4): z=.812+.062*k; w=.452+.05*(z-.775)/.26; decal(f'{N}_bar{k}',T,'+X',[(-w,z),(w,z),(w+.003,z+.017),(-w-.003,z+.017)],'steel' if k in (1,2) else 'black',.016,.012,20,1,root)
    ring(N+'_grillering',T,'+X',rounded([(-.455,.765),(.455,.765),(.508,1.045),(-.508,1.045)],.03),.010,'steel',root,.006)
    decal(N+'_low',T,'+X',[(-.625,.462),(.625,.462),(.555,.655),(-.555,.655)],'black',.003,.010,22,6,root)
    for k in range(3): z=.505+.046*k; w=.600-.35*(z-.462); decal(f'{N}_lowbar{k}',T,'+X',[(-w,z),(w,z),(w-.004,z+.013),(-w+.004,z+.013)],'steel',.013,.008,20,1,root)
    for s in (1,-1):
        A=lambda y,x=2.3: math.degrees(math.atan2(y,x-1.75))
        c=(1.75,0)
        around(f'{N}_lampbed{s}',T,c,[(s*42,.905),(s*82,.985),(s*86,1.070),(s*40,1.045)],'black',.003,.008,18,6,root)
        around(f'{N}_head{s}',T,c,[(s*43.5,.921),(s*60,.940),(s*60.5,1.040),(s*42,1.032)],'head',.010,.008,12,6,root)
        around(f'{N}_headin{s}',T,c,[(s*61.5,.945),(s*70,.965),(s*71,1.045),(s*62,1.041)],'reverse',.010,.006,8,5,root)
        around(f'{N}_front_amber{s}',T,c,[(s*71.5,.968),(s*80.5,.990),(s*83,1.052),(s*72.5,1.046)],'amber',.010,.006,8,5,root)
        a,b=sorted((s*.655,s*.850)); lo=(.585,.640) if s>0 else (.640,.585)
        decal(f'{N}_fogbed{s}',T,'+X',[(a,lo[0]),(b,lo[1]),(b,.770),(a,.775)],'black',.003,.008,8,6,root); a,b=sorted((s*.675,s*.830)); decal(f'{N}_drl{s}',T,'+X',[(a,.735),(b,.735),(b,.757),(a,.757)],'reverse',.010,.008,8,2,root); cyl(f'{N}_fog{s}',(2.300,s*.735,.675),.034,.03,'lamp','X',24,root)
        # --- the back ---
        c2=(-2.05,0)
        around(f'{N}_tailbed{s}',T,c2,[(s*126.2,.900),(s*115,.925),(s*102.5,1.188),(s*127.6,1.188)],'black',.003,.010,16,8,root)
        around(f'{N}_tail{s}',T,c2,[(s*125,.918),(s*116.6,.942),(s*104.6,1.174),(s*126.3,1.174)],'tail',.012,.010,14,8,root)
        around(f'{N}_reverse{s}',T,c2,[(s*124.4,1.020),(s*114.5,1.020),(s*113,1.055),(s*124.6,1.055)],'reverse',.024,.005,8,2,root)
        around(f'{N}_rear_amber{s}',T,c2,[(s*124.4,1.064),(s*113.5,1.064),(s*112,1.100),(s*124.6,1.100)],'amber',.024,.005,8,2,root)
        a,b=sorted((s*.60,s*.80)); decal(f'{N}_reflector{s}',T,'-X',[(a,.585),(b,.585),(b,.612),(a,.612)],'tail',.004,.006,6,1,root); cyl(f'{N}_pipe{s}',(-2.655,s*.58,.375),.042,.16,'chrome','X',24,root); cyl(f'{N}_pipein{s}',(-2.738,s*.58,.375),.034,.004,'black','X',24,root)
        # --- the sides ---
        ax='+Y' if s>0 else '-Y'
        for k,x in enumerate((-.045,-1.185)):
            decal(f'{N}_cup{s}{k}',T,ax,[(x-.055,1.082),(x+.055,1.082),(x+.055,1.138),(x-.055,1.138)],'cabin',.0015,0,6,4,root)
            hy=T.ray_cast(Vector((x,s*4,1.11)),Vector((0,-s,0)))[0].y; tube(f'{N}_handle{s}{k}',roundpath([(x-.108,hy-s*.002,1.108),(x-.095,hy+s*.024,1.110),(x+.090,hy+s*.024,1.114),(x+.105,hy-s*.002,1.114)],.012),.0125,paint,root)
        decal(f'{N}_clad{s}',T,ax,[(-.985,.275),(.99,.275),(.965,.385),(-.985,.385)],'black',.004,.010,44,3,root)
        decal(f'{N}_trim{s}',T,ax,[(-.93,.425),(.86,.425),(.86,.462),(-.93,.462)],'black',.004,.010,40,2,root)
        m=box(f'{N}_mirror{s}',(.755,s*1.075,1.285),(.13,.215,.150),paint,.045,5,root); box(f'{N}_mirrorglass{s}',(.690,s*1.075,1.285),(.006,.170,.108),'chrome',.002,1,root); box(f'{N}_mirrorarm{s}',(.77,s*.945,1.235),(.08,.14,.045),'black',.014,2,root)
        # spotlights at the windscreen's feet
        cyl(f'{N}_spot{s}',(.93,s*.880,1.385),.068,.115,'chrome','X',30,root,.052); cyl(f'{N}_spotlens{s}',(.991,s*.880,1.385),.058,.006,'lamp','X',30,root); tube(f'{N}_spotarm{s}',[(.885,s*.875,1.35),(.86,s*.835,1.30)],.013,'chrome',root)
        # the push bar
        tube(f'{N}_push{s}',roundpath([(2.40,s*.30,.40),(2.60,s*.30,.42),(2.615,s*.30,1.00),(2.52,s*.29,1.055)],.05),.030,'black',root); box(f'{N}_pad{s}',(2.650,s*.30,.71),(.032,.080,.50),'rubber',.012,2,root)
        tube(f'{N}_wing{s}',roundpath([(2.60,s*.30,.90),(2.565,s*.62,.90),(2.36,s*.86,.875),(2.355,s*.865,.60),(2.545,s*.62,.56),(2.60,s*.30,.56)],.08),.020,'black',root)
        box(f'{N}_ledP{0 if s<0 else 1}',(2.655,s*.13,.985),(.022,.115,.034),'led',.006,2,root)
    for z in (.47,.985): tube(f'{N}_pushbar{z}',[(2.605,-.30,z),(2.605,.30,z)],.024,'black',root)
    decal(N+'_lip',T,'+X',[(-.80,.300),(.80,.300),(.80,.352),(-.80,.352)],'black',.004,.022,24,2,root)
    decal(N+'_diffuser',T,'-X',[(-.86,.285),(.86,.285),(.86,.440),(-.86,.440)],'black',.004,.008,24,3,root); decal(N+'_step',T,'-X',[(-.66,.548),(.66,.548),(.66,.600),(-.66,.600)],'black',.003,.006,20,2,root)
    decal(N+'_platebed',T,'-X',[(-.40,.895),(.40,.895),(.44,1.105),(-.44,1.105)],'black',.001,.004,12,5,root); decal(N+'_hatchbar',T,'-X',[(-.45,1.110),(.45,1.110),(.45,1.138),(-.45,1.138)],'black',.004,.016,16,2,root); decal(N+'_hatchhandle',T,'-X',[(-.10,.775),(.10,.775),(.085,.825),(-.085,.825)],'cabin',.002,0,6,3,root)
    tube(N+'_wiper',[(-2.605,.02,1.262),(-2.540,-.10,1.292),(-2.520,-.36,1.300)],.007,'black',root)
    for s in (1,-1): tube(f'{N}_wiperf{s}',[(1.235,s*.12-.10,1.243),(1.175,s*.30-.10,1.275),(1.12,s*.42+.16,1.300)],.007,'black',root)
    for y,x,h in ((.30,-1.62,.42),(-.34,-1.85,.30),(0,-1.30,.10)): tube(f'{N}_ant{y}',[(x,y,1.76),(x-.03*h,y,1.76+h)],.0045,'black',root); cyl(f'{N}_antb{y}',(x,y,1.774),.024,.03,'black','Z',16,root)
    # --- the light bar ---
    bx,bz=-.06,1.858
    box(N+'_barbase',(bx,0,bz-.026),(.30,1.20,.034),'black',.013,3,root)
    for s in (1,-1): box(f'{N}_barfoot{s}',(bx,s*.50,bz-.070),(.15,.055,.080),'black',.01,2,root)
    box(N+'_barcover',(bx,0,bz+.018),(.285,1.18,.058),'barglass',.024,4,root)
    for i in range(8):
        y=(i-3.5)*.143
        for fr,dx in (('F',.112),('R',-.112)): box(f'{N}_led{fr}{i}',(bx+dx,-y,bz+.016),(.022,.124,.036),'led',.006,2,root)
    for s in (1,-1): box(f'{N}_ledS{0 if s<0 else 1}',(bx,s*.572,bz+.016),(.15,.020,.036),'led',.006,2,root)
    # --- the cabin ---
    old=set(COL.objects)
    box(N+'_dash',(.80,0,.90),(.62,1.56,.26),'cabin',.09,4,root); box(N+'_hoodcluster',(.52,.40,1.02),(.20,.38,.10),'cabin',.04,3,root); quad(N+'_gauges',(.412,.40,1.012),.25,.066,root)
    for s in (1,-1): box(f'{N}_seat{s}',(-.20,s*.40,.62),(.52,.50,.18),'cabin',.07,4,root); box(f'{N}_back{s}',(-.48,s*.40,.94),(.16,.48,.62),'cabin',.07,4,root); box(f'{N}_rest{s}',(-.51,s*.40,1.27),(.10,.24,.15),'cabin',.045,4,root)
    box(N+'_rearseat',(-1.30,0,.72),(.30,1.40,.60),'cabin',.08,4,root)
    for k in range(9): y=(k-4)*.158; tube(f'{N}_cage{k}',[(-.74,y,.60),(-.74,y,1.46)],.006,'black',root)
    for z in (1.02,1.44): tube(f'{N}_cageh{z}',[(-.74,-.66,z),(-.74,.66,z)],.012,'black',root)
    st=lathe(N+'_wheel_rim',[(.180+.013*math.cos(a*math.pi/6),.013*math.sin(a*math.pi/6)) for a in range(12)],'cabin',48,root,True); R=Matrix.Translation((.26,.40,.98))@Matrix.Rotation(math.radians(-66),4,'Y')@Matrix.Rotation(math.pi/2,4,'X'); st.data.transform(R)
    hub=cyl(N+'_wheel_hub',(0,0,0),.055,.03,'cabin','Y',24,root); hub.data.transform(R)
    for a in (0,140,220): sp=box(f'{N}_spoke{a}',(.088,0,0),(.17,.016,.034),'cabin',.005,2,root); sp.data.transform(R@Matrix.Rotation(math.radians(a),4,'Y'))
    tube(N+'_column',[(.28,.40,.97),(.58,.40,.86)],.03,'cabin',root)
    LM=Matrix.Translation((.24,-.02,.93))@Matrix.Rotation(math.radians(-24),4,'Z')
    a=box(N+'_lapbase',(-.02,0,0),(.24,.34,.022),'black',.006,2,root); a.data.transform(LM); a=box(N+'_keys',(-.045,0,.0125),(.13,.29,.004),'cabin',.002,1,root); a.data.transform(LM)
    TL=LM@Matrix.Translation((.105,0,.012))@Matrix.Rotation(math.radians(14),4,'Y'); a=box(N+'_laplid',(.006,0,.115),(.014,.34,.23),'black',.006,2,root); a.data.transform(TL)
    w,h=.312,.176; sc=obj(N+'_mdt',[(-.0025,w/2,.118-h/2),(-.0025,-w/2,.118-h/2),(-.0025,-w/2,.118+h/2),(-.0025,w/2,.118+h/2)],[(0,1,2,3)],'screen',False,root); uv=sc.data.uv_layers.new(name='UVMap')
    for li,c2 in zip(sc.data.polygons[0].loop_indices,((0,0),(1,0),(1,1),(0,1))): uv.data[li].uv=c2
    sc.data.transform(TL)
    if sc.data.polygons[0].normal.x>0: print('mdt faces the wrong way')
    tube(N+'_laparm',[(.26,-.03,.92),(.28,-.05,.55)],.022,'black',root); box(N+'_radio',(.44,-.05,.80),(.05,.19,.07),'black',.008,2,root); box(N+'_radiolcd',(.4135,-.05,.812),(.002,.11,.022),'screen',0,1,root)
    for o in set(COL.objects)-old: o.data.transform(Matrix.Translation((.06,0,.215)))
    box(N+'_floor',(-.55,0,.50),(3.2,1.60,.05),'cabin',0,1,root)
    tag(dict(name=N),N,root,T,(0,1.000))
    # --- where the paint is on its picture (2048 x 2560, 382 dots a metre): left side, right side, top, then back and front ---
    U,VH=2048/5.36,2560
    for o in [o for o in COL.objects if o.parent==root and o.type=='MESH' and any(m and m.name==paint for m in o.data.materials)]:
        me=o.data; uv=me.uv_layers.new(name='UVMap') if not me.uv_layers else me.uv_layers[0]
        for p in me.polygons:
            c=p.center; n=p.normal; back=n.x<-.62 and c.x<-1.95; front=n.x>.62 and c.x>1.7; up=n.z>.70 and c.z>.95
            for li in p.loop_indices:
                x,y,z=me.vertices[me.loops[li].vertex_index].co; a=(2.54-x)*U
                if back: q=(382-y*U,1986+(1.70-z)*U)
                elif front: q=(1146+y*U,1986+(1.70-z)*U)
                elif up: q=(a,1604+y*U)
                elif c.y>=0: q=(a,(1.80-z)*U)
                else: q=(2048-a,611+(1.80-z)*U)
                uv.data[li].uv=(q[0]/2048,1-q[1]/VH)
    return root

COUPE=dict(name='coupe',well=.30,paint='paint2',extra=coupe,section=SEC,crease={4:.75,7:.6,2:.3},wheels=(-1.32,1.36),wr=.330,arch=.392,track=.835,rim='chrome',holes=5,holer=.036,cabin=(-1.10,.55,.77),
 stations=[(-2.34,.80,.36,.80,0),(-2.33,.90,.31,.87,.008),(-2.27,.945,.28,.918,.014),(-2.0,.965,.25,.930,.02),(-1.3,.980,.23,.925,.022),(-.5,.980,.22,.900,.022),(.3,.975,.22,.872,.022),(.8,.97,.22,.845,.03),(1.4,.96,.23,.79,.035),(1.95,.94,.24,.705,.03),(2.25,.90,.27,.64,.02),(2.38,.84,.31,.59,.01),(2.41,.72,.36,.545,0)],
 green=[(.85,.98,-1.90,.86,.16),(.91,.84,-1.72,.835,.16),(1.00,.58,-1.50,.790,.15),(1.09,.32,-1.26,.738,.15),(1.17,.06,-1.03,.680,.15),(1.215,-.10,-.88,.630,.15),(1.238,-.20,-.78,.57,.16),(1.252,-.32,-.66,.44,.15),(1.257,-.42,-.56,.24,.06)],
 side=[[(.50,.925),(-.62,.925),(-.56,1.165),(.00,1.165)],[(-.70,.925),(-1.22,.925),(-.92,1.165),(-.64,1.165)]],
 screen=[(.715,.555,.905,1.205),(.69,.54,.935,1.195)])
a=suv('police','paint'); b=car(COUPE)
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
