# -*- coding: utf-8 -*-
"""夜の魔法の庭の控室。Blender の +Y が正面、Z が上、単位は m。
    blender -b -P tools/blender/make_lobby.py
    blender -b -P tools/blender/make_lobby.py -- --only arch,lantern,lantern_glow --preview
発光部品は本体と同じ原点。藤だけはつり下げる点が原点。
"""
import math
import os
import sys

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import bmesh
import bpy
import numpy as np
from mathutils import Vector
import make_models as mm

PREVIEW_DIR = os.path.join(mm.PROJECT_DIR, "captures", "lobby")
TAU = math.tau
STONE = (0.49, 0.45, 0.59)
LIGHT_STONE = (0.66, 0.62, 0.74)
WOOD = (0.28, 0.15, 0.23)
WOOD_EDGE = (0.46, 0.28, 0.34)
IRON = (0.19, 0.18, 0.27)
GOLD = (0.94, 0.71, 0.30)
PURPLE = (0.46, 0.20, 0.67)
CREAM = (0.91, 0.86, 0.81)
WHITE = (1.0, 1.0, 1.0)


def display_color(red, green, blue):
    """見せたい sRGB の色を、エンジンが受け取るリニア値へ直す。"""
    c = np.asarray([red, green, blue], dtype=np.float64)
    return np.where(c <= 0.04045, c / 12.92, ((c + 0.055) / 1.055) ** 2.4).astype(mm.FLOAT)


class Parts:
    """平面は頂点を分離し、丸い部品は頂点を共有してまとめる。"""
    def __init__(self, name):
        self.name, self.v, self.f, self.c, self.s = name, [], [], [], []

    def mesh(self, vertices, faces, color, smooth=False):
        mesh = bpy.data.meshes.new("part")
        mesh.from_pydata(np.asarray(vertices).tolist(), [], faces)
        mesh.update()
        work = bmesh.new()
        work.from_mesh(mesh)
        bmesh.ops.recalc_face_normals(work, faces=work.faces)
        work.to_mesh(mesh)
        work.free()
        positions = mm.get_positions(mesh)
        rgb = np.tile(display_color(*color), (len(positions), 1)) if not callable(color) else color(positions)
        if smooth:
            offset = len(self.v)
            self.v.extend(positions.tolist())
            self.c.extend(rgb.tolist())
            for face in mesh.polygons:
                self.f.append([offset + i for i in face.vertices])
                self.s.append(True)
        else:
            for face in mesh.polygons:
                ids = list(face.vertices)
                offset = len(self.v)
                self.v.extend(positions[ids].tolist())
                self.c.extend(rgb[ids].tolist())
                self.f.append(list(range(offset, offset + len(ids))))
                self.s.append(False)
        bpy.data.meshes.remove(mesh)

    def box(self, center, size, color, rotation=None):
        v = np.array([(x, y, z) for z in (-.5, .5) for y in (-.5, .5) for x in (-.5, .5)]) * size
        if rotation is not None:
            v = v @ rotation.T
        self.mesh(v + center, [(0, 2, 3, 1), (4, 5, 7, 6), (0, 1, 5, 4), (2, 6, 7, 3), (0, 4, 6, 2), (1, 3, 7, 5)], color)

    def lathe(self, center, profile, color, n=24, scale=(1, 1, 1), rotation=None):
        """断面を回転。半径ゼロの端は頂点一つにして退化面を避ける。"""
        v, rings, faces = [], [], []
        for radius, z in profile:
            ring = []
            for j in range(n if radius else 1):
                ring.append(len(v))
                v.append((radius * math.cos(TAU*j/n), radius * math.sin(TAU*j/n), z))
            rings.append(ring)
        for a, b in zip(rings, rings[1:]):
            for j in range(n):
                k = (j+1) % n
                if len(a) == 1:
                    faces.append((a[0], b[k], b[j]))
                elif len(b) == 1:
                    faces.append((a[j], a[k], b[0]))
                else:
                    faces.append((a[j], a[k], b[k], b[j]))
        v = np.asarray(v) * scale
        if rotation is not None:
            v = v @ rotation.T
        self.mesh(v + center, faces, color, True)

    def ball(self, center, radius, color, n=16, rings=8, rotation=None):
        profile = [(0, -1)] + [(math.sin(math.pi*i/rings), -math.cos(math.pi*i/rings)) for i in range(1, rings)] + [(0, 1)]
        self.lathe(center, profile, color, n, radius if hasattr(radius, "__len__") else (radius,)*3, rotation)

    def rod(self, a, b, r, color, n=10, r2=None):
        a, b = np.asarray(a), np.asarray(b)
        d = b-a
        matrix = np.array(Vector(d.tolist()).to_track_quat("Z", "Y").to_matrix())
        self.lathe(a, [(0, 0), (r, 0), (r if r2 is None else r2, np.linalg.norm(d)), (0, np.linalg.norm(d))], color, n, rotation=matrix)

    def path(self, points, radius, color, n=8):
        """線に沿う管。輪も同じ道具で作る。"""
        v, f = [], []
        points = np.asarray(points)
        for i, p in enumerate(points):
            d = points[min(i+1, len(points)-1)] - points[max(0, i-1)]
            d = d/np.linalg.norm(d)
            hint = np.array((0, 0, 1) if abs(d[2]) < .9 else (0, 1, 0))
            u = np.cross(d, hint); u /= np.linalg.norm(u)
            w = np.cross(d, u)
            for j in range(n):
                v.append(p + radius*(u*math.cos(TAU*j/n) + w*math.sin(TAU*j/n)))
        for i in range(len(points)-1):
            for j in range(n):
                k = (j+1)%n
                f.append((i*n+j, i*n+k, (i+1)*n+k, (i+1)*n+j))
        f.extend([tuple(range(n-1, -1, -1)), tuple((len(points)-1)*n+j for j in range(n))])
        self.mesh(v, f, color, True)

    def finish(self):
        mesh = bpy.data.meshes.new(self.name)
        mesh.from_pydata(self.v, [], self.f)
        mesh.update()
        for p, smooth in zip(mesh.polygons, self.s):
            p.use_smooth = smooth
        mm.set_colors(mesh, np.asarray(self.c, dtype=mm.FLOAT))
        obj = bpy.data.objects.new(self.name, mesh)
        bpy.context.scene.collection.objects.link(obj)
        return obj


# 最初の一周は簡素な形でも全ファイルを揃える。各関数はあとから詳しくしても単独で実行できる。
LIMITS = dict(arch=8000, lantern=3600, lantern_glow=600, fountain=5000, crystal=400,
              bookshelf=4000, bottles_glow=600, table=3000, orb_stand=2500, cushions=6000,
              mushroom=1500, mushroom_glow=1500, banner=3000, chest=1500,
              weapon_rack=3500, balustrade=2500, tree=6000, wisteria=900, cat_statue=3000)


def build_simple(name):
    p = Parts("lobby_" + name)
    if name == "arch":
        for x in (-1.6, 1.6):
            p.box((x, 0, 1.6), (.8, .8, 3.2), STONE)
        p.box((0, 0, 3.6), (4.4, .8, .8), STONE)
    elif name in ("lantern", "lantern_glow"):
        if name == "lantern":
            p.box((0, 0, .45), (.45, .45, .9), STONE)
            p.ball((0, 0, 1.2), (.3, .3, .3), IRON)
        else:
            for a in range(4):
                t = TAU*a/4
                p.ball((.29*math.cos(t), .29*math.sin(t), 1.2), (.10, .10, .15), (1,.72,.28), 8, 4)
    elif name == "crystal":
        p.lathe((0, 0, 0), [(0, 0), (.45, 0), (.45, 1.25), (0, 1.7)], (.78,.61,1), 6)
    elif name == "fountain":
        p.lathe((0,0,0), [(0,0),(1.3,0),(1.3,.7),(1.05,.7),(.95,.5),(0,.5)], STONE)
    elif name in ("mushroom", "mushroom_glow"):
        for x,y,h,r in ((0,0,.9,.35),(-.35,.1,.5,.23),(.33,.15,.6,.22)):
            if name == "mushroom":
                p.rod((x,y,0),(x,y,h-.18),.08,CREAM)
            else:
                p.ball((x,y,h-.18),(r,r,.18),(.68,.7,1),16,6)
    elif name == "bottles_glow":
        for i in range(6):
            p.ball((-.7+(i%3)*.7,.08,.55+(i//3)*.8), .1, (.77,.47,1),8,4)
    elif name == "wisteria":
        p.lathe((0,0,0),[(0,-1.4),(.225,-.3),(0,0)],(.7,.4,.9),12)
    else:
        sizes = dict(bookshelf=(2.4,.6,2.6),table=(2.2,.9,.9),orb_stand=(.5,.5,.9),
                     cushions=(3,3,.8),banner=(1.3,.3,3.4),chest=(1,.65,.7),
                     weapon_rack=(1.8,.5,1.6),balustrade=(2,.3,.9),tree=(1.2,1.2,6.5),cat_statue=(.5,.5,.8))
        x,y,z = sizes[name]
        p.box((0,0,z/2),(x,y,z),WHITE if name in ("orb_stand","cat_statue") else WOOD)
    return p.finish()


def append_parts(dst, src, center=(0,0,0), scale=(1,1,1), rotation=None):
    """顔などの小部品を配置。頂点色と平らな面を保つ。"""
    v = np.asarray(src.v)*scale
    if rotation is not None:
        v = v @ rotation.T
    offset = len(dst.v)
    dst.v.extend((v+center).tolist())
    dst.c.extend(src.c)
    dst.f.extend([[offset+i for i in face] for face in src.f])
    dst.s.extend(src.s)


def sdf_part(p, function, low, high, voxel, budget, color, white=False):
    """丸い有機形状は距離の式→surface nets→くぼみの陰→頂点色。"""
    obj = mm.build_object("organic", function, low, high, voxel, budget, smooth_iterations=2)
    pos = mm.get_positions(obj.data)
    normal = mm.get_vertex_normals(obj.data)
    ao = mm.compute_occlusion(function, pos, normal, (voxel*2, voxel*5, voxel*10))
    rgb = np.tile(display_color(*color), (len(pos),1))
    if not white:
        rgb *= (.65+.35*ao)[:,None]
    offset = len(p.v)
    p.v.extend(pos.tolist()); p.c.extend(rgb.tolist())
    for face in obj.data.polygons:
        p.f.append([offset+i for i in face.vertices]); p.s.append(True)
    mesh = obj.data
    bpy.data.objects.remove(obj, do_unlink=True)
    bpy.data.meshes.remove(mesh)


def cat_face(p, center, scale, color, eye_color=IRON, rotation=None):
    """丸い頭、三角の耳、閉じた目。浅い浮き彫りにも使う。"""
    q = Parts("face")
    q.ball((0,0,0),(.72,.36,.54),color,24,12)
    for side in (-1,1):
        vertices = [(side*.31,y,.32) for y in (-.16,.16)] + [(side*.67,y,.27) for y in (-.16,.16)] + [(side*.60,y,.91) for y in (-.06,.06)]
        q.mesh(vertices,[(0,4,2),(1,3,5),(0,1,5,4),(2,4,5,3),(0,2,3,1)],color)
        q.path([(side*.29+.15*t,.345+.018*(1-t*t),.08-.065*(1-t*t)) for t in np.linspace(-1,1,9)],.024,eye_color,6)
    q.ball((0,.365,-.09),(.065,.032,.045),eye_color,8,4)
    for side in (-1,1):
        q.path([(0,.357,-.12),(side*.07,.35,-.17),(side*.13,.33,-.13)],.014,eye_color,6)
    append_parts(p,q,center,scale,rotation)


def build_arch():
    p = Parts("lobby_arch")
    for side in (-1,1):
        x = side*1.65
        p.box((x,0,.14),(1.1,.8,.28),STONE)
        p.box((x,0,.33),(.94,.76,.10),LIGHT_STONE)
        for j in range(4):
            p.box((x,0,.62+j*.39),(.90,.70,.375),tuple(v*(.95+.025*j) for v in STONE))
        p.box((x,0,1.96),(.96,.78,.12),LIGHT_STONE)
        # 正面の彫り込みと、上からも見える柱頭の縁。
        p.box((x,.356,1.08),(.14,.012,1.12),(.36,.32,.46))
        p.ball((x,.38,1.18),(.115,.045,.18),LIGHT_STONE,12,6)
    # 開口部は半径1.2、円の中心は高さ2.0。内側頂点が高さ3.2。
    for j in range(15):
        a, b = math.pi*j/15+.006, math.pi*(j+1)/15-.006
        vertices = [(r*math.cos(t),y,2+r*math.sin(t)) for y in (-.35,.35) for r,t in ((1.2,a),(1.2,b),(1.85,b),(1.85,a))]
        p.mesh(vertices,[(0,3,2,1),(4,5,6,7),(0,1,5,4),(1,2,6,5),(2,3,7,6),(3,0,4,7)],tuple(v*(.96+.08*(j%3)/2) for v in STONE))
    for j in range(3):
        # 下段ほど手前へ伸びる。奥端は柱の正面に合わせる。
        depth = 1.6-j*.45
        p.box((0,.4+depth/2,.075+j*.15),(3.18-j*.12,depth,.15),tuple(v*(.86+j*.065) for v in LIGHT_STONE))
    cat_face(p,(0,0,4.10),(.88,.95,.77),LIGHT_STONE,(.34,.29,.43))
    # 頭を支える石の首輪。装飾の下がアーチに埋まるようにつなぐ。
    p.box((0,0,3.74),(1.12,.72,.18),STONE)
    return p.finish()


def ring(p, center, radius, thickness, color, rotation=None, n=36):
    points = np.array([(radius*math.cos(t),radius*math.sin(t),0) for t in np.linspace(0,TAU,n+1)])
    if rotation is not None:
        points = points @ rotation.T
    p.path(points+center, thickness, color,6)


def build_lantern(glow=False):
    p = Parts("lobby_lantern_glow" if glow else "lobby_lantern")
    if glow:
        for a in range(4):
            rot = mm.rotation(0,0,a*90)
            # 窓は小さな厚みを持つ丸い面。四方の鉄枠と同じ位置。
            p.ball(np.array((0,.241,1.185)) @ rot.T,(.195,.012,.195),(1,.74,.32),12,6,rot)
        return p.finish()
    p.lathe((0,0,0),[(0,0),(.31,0),(.31,.10),(.25,.15),(.20,.22),(.19,.74),(.25,.80),(.28,.85),(.28,.90),(0,.90)],STONE,24)
    ring(p,(0,0,.11),.28,.023,LIGHT_STONE)
    # 球全体で窓をふさがず、四つの窓の縁と角の骨組みで猫の頭を表す。
    for a in range(4):
        rot = mm.rotation(0,0,a*90)
        center = np.array((0,.25,1.185)) @ rot.T
        ring(p,center,.211,.022,IRON,mm.rotation(90,0,a*90),24)
        q = Parts("eye")
        for side in (-1,1):
            q.path([(side*.075+.05*t,.269,1.22-.023*(1-t*t)) for t in np.linspace(-1,1,6)],.012,IRON,5)
        q.ball((0,.270,1.155),(.022,.012,.018),IRON,8,4)
        append_parts(p,q,rotation=rot)
    p.ball((0,0,.955),(.25,.25,.045),IRON,20,6)
    p.ball((0,0,1.405),(.255,.255,.045),IRON,20,6)
    for s in (-1,1):
        p.mesh([(s*.11,-.13,1.38),(s*.29,-.12,1.36),(s*.27,-.05,1.50),
                (s*.11,.13,1.38),(s*.29,.12,1.36),(s*.27,.05,1.50)],
               [(0,2,1),(3,4,5),(0,3,5,2),(1,2,5,4),(0,1,4,3)],IRON)
    return p.finish()


def build_crystal():
    p = Parts("lobby_crystal")
    crystals = [(0,0,.31,1.70,0,0)]
    for j in range(6):
        a = TAU*j/6
        crystals.append((.48*math.cos(a),.48*math.sin(a),.21,.82+.22*(j%3)/2,.11*math.cos(a),.11*math.sin(a)))
    palette = [(.77,.57,1),(.62,.65,1),(.86,.72,1),(.65,.46,.94),(.73,.79,1),(.84,.62,1)]
    for x,y,r,h,tx,ty in crystals:
        vertices = [(x+r*math.cos(a),y+r*math.sin(a),0) for a in np.linspace(0,TAU,7)[:-1]]
        vertices += [(x+tx+r*math.cos(a),y+ty+r*math.sin(a),h*.72) for a in np.linspace(0,TAU,7)[:-1]]
        vertices += [(x+tx*1.4,y+ty*1.4,h)]
        # 面ごとに頂点を分けて、先端も柱もカット面の色を一定にする。
        for j in range(6):
            k = (j+1)%6
            p.mesh([vertices[i] for i in (j,k,k+6,j+6)],[(0,1,2,3)],palette[j])
            p.mesh([vertices[i] for i in (j+6,k+6,12)],[(0,1,2)],palette[(j+2)%6])
        p.mesh(vertices[:6],[tuple(range(5,-1,-1))],palette[3])
    return p.finish()


def build_fountain():
    p = Parts("lobby_fountain")
    profile = [(0,0),(1.19,0),(1.3,.07),(1.3,.16),(1.19,.22),(1.14,.48),(1.26,.57),(1.3,.65),(1.26,.70),(1.04,.70),(.96,.57),(.90,.49),(0,.49)]
    def colors(pos):
        radius = np.linalg.norm(pos[:,:2],axis=1)
        shade = np.where((radius<1.02)&(pos[:,2]>.4),.66,1.0)
        shade *= .91+.09*np.clip(pos[:,2]/.7,0,1)
        return display_color(*STONE)[None,:]*shade[:,None]
    p.lathe((0,0,0),profile,colors,48)
    ring(p,(0,0,.64),1.27,.025,LIGHT_STONE, n=48)
    for a in range(4):
        rot = mm.rotation(0,0,a*90)
        cat_face(p,np.array((0,1.10,.37))@rot.T,(.28,.30,.27),LIGHT_STONE,(.32,.28,.41),rot)
    return p.finish()


def build_balustrade():
    p = Parts("lobby_balustrade")
    for z,sy,h,c in ((.07,.3,.14,STONE),(.19,.25,.10,LIGHT_STONE),(.77,.24,.10,STONE),(.86,.30,.08,LIGHT_STONE)):
        p.box((0,0,z),(2,sy,h),c)
    for x in np.linspace(-.8,.8,5):
        p.lathe((x,0,0),[(0,.23),(.105,.23),(.105,.29),(.075,.33),(.055,.40),(.075,.48),(.085,.57),(.06,.64),(.105,.70),(.105,.72),(0,.72)],STONE,14)
    return p.finish()


MUSHROOMS = [(0,-.05,.90,.34),(-.32,.23,.53,.23),(.34,.22,.62,.22)]


def build_mushroom(glow=False):
    p = Parts("lobby_mushroom_glow" if glow else "lobby_mushroom")
    for index,(x,y,h,r) in enumerate(MUSHROOMS):
        bottom = h-r*.61
        if glow:
            # 白い斑点を頂点色へ焼く。上から読める大きな水玉にする。
            dots = [(r*.58*math.cos(a),r*.58*math.sin(a)) for a in np.linspace(0,TAU,6)[:-1]]+[(0,0)]
            def colors(pos):
                local = pos-np.array((x,y,0))
                t = np.clip((pos[:,2]-bottom)/(h-bottom),0,1)
                a = display_color(.58,.48,.92) if index != 1 else display_color(.42,.73,.92)
                b = display_color(.80,.74,1) if index != 1 else display_color(.69,.96,1)
                rgb = a[None,:]*(1-t[:,None])+b[None,:]*t[:,None]
                d = np.min([np.hypot(local[:,0]-dx,local[:,1]-dy) for dx,dy in dots],axis=0)
                mask = np.clip((r*.19-d)/(r*.055),0,1)
                rgb = rgb*(1-mask[:,None])+display_color(.98,.96,1)*mask[:,None]
                return rgb
            p.lathe((x,y,0),[(0,bottom),(r*.92,bottom),(r,bottom+r*.12),(r*.91,bottom+r*.32),(r*.69,bottom+r*.49),(r*.36,h-r*.025),(0,h)],colors,28)
        else:
            p.lathe((x,y,0),[(0,0),(.10,0),(.115,.05),(.085,bottom*.4),(.065,bottom*.83),(.12,bottom),(0,bottom)],CREAM,14)
            p.lathe((x,y,0),[(0,bottom-.055),(r*.65,bottom-.03),(r*.93,bottom),(0,bottom)],(.57,.47,.67),24)
            for a in np.linspace(0,TAU,13)[:-1]:
                p.rod((x+.10*math.cos(a),y+.10*math.sin(a),bottom-.044),
                      (x+r*.84*math.cos(a),y+r*.84*math.sin(a),bottom-.009),.007,CREAM,4)
    return p.finish()


def build_banner():
    p = Parts("lobby_banner")
    p.lathe((-.56,0,0),[(0,0),(.23,0),(.23,.09),(.15,.14),(.075,.25),(.043,3.26),(0,3.26)],IRON,16)
    p.ball((-.56,0,3.31),(.065,.065,.09),GOLD,12,6)
    p.rod((-.62,0,3.14),(.62,0,3.14),.035,IRON,12)
    for x in (-.36,.32):
        ring(p,(x,0,3.08),.07,.012,GOLD,mm.rotation(90,0,0),12)
    # 両面を別の頂点で作る。三日月の内側を抜く判定を頂点色で行う。
    nx,nz = 20,29
    for side in (-1,1):
        vertices, faces = [],[]
        for j in range(nz+1):
            t = j/nz
            for i in range(nx+1):
                x = -.45+.9*i/nx
                bottom = 1.28+.24*abs(x)/.45
                z = 3.08*(1-t)+bottom*t
                y = .055*math.sin(x*8+t*4)*math.sin(t*math.pi/2)+side*.008
                vertices.append((x,y,z))
        for j in range(nz):
            for i in range(nx):
                a=j*(nx+1)+i
                face=(a,a+1,a+nx+2,a+nx+1)
                faces.append(face if side<0 else face[::-1])
        def colors(pos):
            x,z=pos[:,0],pos[:,2]-2.24
            outer=np.hypot(x,z)<.31
            inner=np.hypot(x-.115,z+.035)<.265
            rgb=np.tile(display_color(*PURPLE),(len(pos),1))
            # 裾と両脇の金の縁も、紋章と同じ頂点色で入れる。
            edge=(abs(x)>.417)|(pos[:,2] < 1.34+.24*abs(x)/.45)
            rgb[(outer&~inner)|edge]=display_color(*GOLD)
            return rgb
        # 表裏の向きを確実に保つため、開いた旗は再計算法線を使わずに足す。
        offset=len(p.v)
        p.v.extend(vertices); p.c.extend(colors(np.array(vertices)).tolist())
        p.f.extend([[offset+k for k in f] for f in faces]); p.s.extend([True]*len(faces))
    return p.finish()


# ---------- ここから下の小物は、角ばった形と丸い部品の組み合わせで作る ----------

# 本棚に置く薬びんの場所（中身の球の中心。左右, 前後, 高さ）と色。本棚の本体と、光る中身（bottles_glow）の両方で使う
BOTTLES = [
    (-0.78, 0.06, 0.26, (0.72, 0.42, 1.00)), (0.86, 0.06, 0.26, (0.45, 0.85, 1.00)),
    (0.10, 0.06, 1.08, (1.00, 0.55, 0.85)), (-0.92, 0.06, 1.08, (0.45, 0.85, 1.00)),
    (0.62, 0.06, 1.90, (0.72, 0.42, 1.00)), (-0.30, 0.06, 1.90, (1.00, 0.55, 0.85)),
]
BOTTLE_RADIUS = 0.13
BOOK_COLORS = [(0.42, 0.20, 0.62), (0.16, 0.20, 0.48), (0.52, 0.14, 0.24), (0.30, 0.14, 0.42),
               (0.20, 0.36, 0.48), (0.66, 0.50, 0.22), (0.36, 0.22, 0.52)]


def build_bookshelf():
    """木の本棚（幅 2.4・高さ 2.6・奥行き 0.6）。3段に、色とりどりの本と、薬びんが並ぶ。"""
    p = Parts("lobby_bookshelf")
    for x in (-1.14, 1.14):
        p.box((x, 0, 1.3), (0.12, 0.6, 2.6), WOOD)
    p.box((0, -0.27, 1.3), (2.4, 0.06, 2.6), (0.20, 0.11, 0.17))
    shelf_tops = (0.10, 0.92, 1.74)
    for z in (0.05, 0.87, 1.69, 2.55):
        p.box((0, 0, z), (2.4, 0.6, 0.10), WOOD_EDGE)

    rng = np.random.default_rng(5)
    for shelf_top in shelf_tops:
        # びんを置く場所は空けておく
        gaps = [bottle[0] for bottle in BOTTLES if abs(bottle[2] - (shelf_top + 0.16)) < 0.05]
        x = -1.04
        while x < 1.0:
            width = float(rng.uniform(0.07, 0.13))
            height = float(rng.uniform(0.42, 0.66))
            if any(abs(x + width / 2 - gap) < 0.22 for gap in gaps):
                x += width
                continue
            color = BOOK_COLORS[int(rng.integers(len(BOOK_COLORS)))]
            p.box((x + width / 2, 0.02, shelf_top + height / 2), (width - 0.012, 0.36, height), color)
            # 背表紙の金の帯
            p.box((x + width / 2, 0.205, shelf_top + height * 0.72), (width - 0.012, 0.012, 0.04), GOLD)
            x += width

    # びんの口（首と、コルクの栓）。光る中身は別のファイル
    for x, y, z, _ in BOTTLES:
        p.rod((x, y, z + BOTTLE_RADIUS - 0.02), (x, y, z + BOTTLE_RADIUS + 0.07), 0.04, (0.62, 0.66, 0.78), 8)
        p.rod((x, y, z + BOTTLE_RADIUS + 0.07), (x, y, z + BOTTLE_RADIUS + 0.11), 0.045, (0.55, 0.40, 0.28), 8)
    return p.finish()


def build_bottles_glow():
    """本棚の薬びんの、光る中身。"""
    p = Parts("lobby_bottles_glow")
    for x, y, z, color in BOTTLES:
        p.ball((x, y, z), BOTTLE_RADIUS, color, 10, 6)
    return p.finish()


def build_table():
    """木の机（幅 2.2・奥行き 0.9・高さ 0.9）。真ん中に、金のふちの紫の布が掛かっている。"""
    p = Parts("lobby_table")
    for x in (-1.0, 1.0):
        for y in (-0.36, 0.36):
            p.box((x, y, 0.41), (0.10, 0.10, 0.82), WOOD)
    p.box((0, 0, 0.86), (2.2, 0.9, 0.08), WOOD_EDGE)

    # 布：机の上を横切って、前と後ろへ垂れる。すその近くに金の帯
    p.box((0, 0, 0.91), (0.90, 0.94, 0.02), PURPLE)
    for side in (-1, 1):
        p.box((0, side * 0.46, 0.70), (0.90, 0.02, 0.42), PURPLE)
        p.box((0, side * 0.474, 0.56), (0.90, 0.012, 0.05), GOLD)

    # 布の上に、本が2冊と、インクつぼと羽ペン
    p.box((0.10, -0.05, 0.955), (0.36, 0.27, 0.07), BOOK_COLORS[1], mm.rotation(0, 0, 12))
    p.box((0.12, -0.04, 1.02), (0.30, 0.23, 0.06), BOOK_COLORS[2], mm.rotation(0, 0, -8))
    p.lathe((-0.20, 0.22, 0.92), [(0, 0), (0.06, 0), (0.07, 0.05), (0.04, 0.09), (0, 0.09)], IRON, 10)
    p.rod((-0.20, 0.22, 0.99), (-0.06, 0.30, 1.32), 0.008, CREAM, 5)
    p.box((-0.08, 0.29, 1.27), (0.10, 0.012, 0.22), CREAM, mm.rotation(0, 24, 30))
    return p.finish()


def build_orb_stand():
    """金の台と、玉を囲む輪（天球儀のような形）。玉はエンジンが置く（中心の高さ 0.55・半径 0.2）。"""
    p = Parts("lobby_orb_stand")
    p.lathe((0, 0, 0), [(0, 0), (0.20, 0), (0.20, 0.04), (0.12, 0.08), (0.05, 0.13), (0.04, 0.22), (0.09, 0.26), (0, 0.26)], WHITE, 20)
    center = (0, 0, 0.55)
    ring(p, center, 0.27, 0.018, WHITE)
    ring(p, center, 0.30, 0.018, WHITE, mm.rotation(90, 0, 0))
    ring(p, center, 0.30, 0.018, WHITE, mm.rotation(90, 0, 90))
    p.ball((0, 0, 0.87), 0.035, WHITE, 8, 4)
    return p.finish()


def build_cushions():
    """丸い敷物（半径 1.5）の上に、クッションの山。猫の顔が2つ、星、かぼちゃ形。"""
    p = Parts("lobby_cushions")

    def rug_colors(positions):
        # 外側から、クリーム色のふち・金の輪・紫
        radius = np.hypot(positions[:, 0], positions[:, 1])
        rgb = np.tile(display_color(0.36, 0.20, 0.56), (len(positions), 1))
        rgb[radius > 1.215] = display_color(*GOLD)
        rgb[radius > 1.355] = display_color(*CREAM)
        rgb[radius < 0.62] = display_color(0.46, 0.28, 0.66)
        return rgb
    p.lathe((0, 0, 0), [(0, 0), (1.5, 0), (1.5, 0.03), (1.36, 0.032), (1.35, 0.032), (1.22, 0.032), (1.21, 0.032),
                        (0.63, 0.032), (0.61, 0.032), (0, 0.032)], rug_colors, 44)

    # 猫の顔のクッション（黒っぽいのと、白っぽいの）。後ろへ寝かせて、上から顔が見えるようにする
    cat_face(p, (-0.50, 0.20, 0.36), (0.62, 0.78, 0.60), (0.20, 0.17, 0.26), (0.80, 0.70, 0.95), mm.rotation(-42, 0, 18))
    cat_face(p, (0.42, -0.25, 0.32), (0.52, 0.72, 0.52), CREAM, IRON, mm.rotation(-48, 0, -22))

    # 星のクッション：とがった角が5つの、ふくらんだ星
    star = []
    for index in range(10):
        angle = TAU * index / 10
        reach = 0.36 if index % 2 == 0 else 0.16
        star.append((reach * math.cos(angle), reach * math.sin(angle), 0.0))
    star += [(0, 0, 0.11), (0, 0, -0.11)]
    faces = [(10, index, (index + 1) % 10) for index in range(10)] + [(11, (index + 1) % 10, index) for index in range(10)]
    vertices = np.asarray(star) @ mm.rotation(28, 0, 20).T + np.array((0.82, 0.55, 0.22))
    p.mesh(vertices, faces, (0.96, 0.80, 0.30))

    # かぼちゃ形の丸いクッションと、小さな丸いクッション
    p.ball((-0.15, -0.80, 0.24), (0.36, 0.36, 0.22), (0.56, 0.36, 0.76), 20, 8)
    p.ball((-0.15, -0.80, 0.46), (0.05, 0.05, 0.03), GOLD, 8, 4)
    p.ball((0.95, -0.55, 0.17), (0.28, 0.28, 0.15), (0.72, 0.62, 0.90), 16, 6)
    p.ball((-1.00, -0.35, 0.16), (0.26, 0.30, 0.14), (0.30, 0.22, 0.52), 16, 6)
    return p.finish()


def build_chest():
    """宝箱（幅 1.0・奥行き 0.65・高さ 0.7）。ふたは丸い。暗い木に、鉄の帯と金の錠。"""
    p = Parts("lobby_chest")
    dark_wood = (0.24, 0.13, 0.18)
    p.box((0, 0, 0.21), (1.0, 0.65, 0.42), dark_wood)

    def half_hoop(x_low, x_high, radius_y, radius_z, color):
        # かまぼこ形（半分の筒）。下の面もふさいで、閉じた形にする
        steps = 10
        vertices = []
        for x in (x_low, x_high):
            for index in range(steps + 1):
                angle = math.pi * index / steps
                vertices.append((x, radius_y * math.cos(angle), 0.42 + radius_z * math.sin(angle)))
        count = steps + 1
        faces = [(index, index + 1, count + index + 1, count + index) for index in range(steps)]
        faces += [tuple(range(count)), tuple(range(2 * count - 1, count - 1, -1)), (0, count, 2 * count - 1, count - 1)]
        p.mesh(vertices, faces, color)

    half_hoop(-0.5, 0.5, 0.325, 0.28, dark_wood)
    for x in (-0.34, 0.34):
        half_hoop(x - 0.045, x + 0.045, 0.337, 0.292, IRON)
        p.box((x, 0, 0.21), (0.09, 0.674, 0.424), IRON)
    p.box((0, 0, 0.415), (1.012, 0.662, 0.03), IRON)
    p.box((0, 0.335, 0.40), (0.15, 0.04, 0.19), GOLD)
    p.ball((0, 0.362, 0.37), (0.022, 0.012, 0.035), IRON, 8, 4)
    return p.finish()


def build_weapon_rack():
    """木の武器立て（幅 1.8・高さ 1.6）。剣が2本と、肉球の紋章の盾が立てかけてある。"""
    p = Parts("lobby_weapon_rack")
    for x in (-0.85, 0.85):
        p.box((x, 0, 0.8), (0.10, 0.10, 1.6), WOOD)
        p.box((x, 0, 0.04), (0.10, 0.60, 0.08), WOOD_EDGE)
    for z in (0.50, 1.35):
        p.box((0, 0, z), (1.8, 0.08, 0.10), WOOD_EDGE)

    # 剣：刃を下にして立てかける。つばに紫のリボン
    steel = (0.80, 0.82, 0.92)
    for x, lean in ((-0.55, 5.0), (-0.20, -4.0)):
        tilt = mm.rotation(0, lean, 0)
        base = np.array((x, 0.09, 0.0))
        p.box(base + np.array((0, 0, 0.60)) @ tilt.T, (0.075, 0.02, 1.00), steel, tilt)
        p.box(base + np.array((0, 0, 1.12)) @ tilt.T, (0.30, 0.05, 0.05), GOLD, tilt)
        p.rod(base + np.array((0, 0, 1.14)) @ tilt.T, base + np.array((0, 0, 1.38)) @ tilt.T, 0.025, IRON, 8)
        p.ball(base + np.array((0, 0, 1.41)) @ tilt.T, 0.045, GOLD, 8, 4)
        for side in (-1, 1):
            p.box(base + np.array((side * 0.07, 0.035, 1.05)) @ tilt.T, (0.10, 0.012, 0.16), PURPLE, mm.rotation(0, lean + side * 28, 0))

    # 盾：丸い盾を、表を前へ向けて立てる。ふちは金、真ん中に肉球の紋章
    def shield_colors(positions):
        radius = np.hypot(positions[:, 0], positions[:, 1])
        rgb = np.tile(display_color(0.40, 0.22, 0.62), (len(positions), 1))
        rgb[radius > 0.335] = display_color(*GOLD)
        return rgb
    face_front = mm.rotation(-90, 0, 0)
    shield_center = np.array((0.42, 0.10, 0.62))
    p.lathe(shield_center, [(0, 0), (0.40, 0), (0.42, 0.03), (0.34, 0.06), (0.33, 0.06), (0, 0.10)], shield_colors, 28, rotation=face_front)
    paw_center = shield_center + np.array((0, 0.095, -0.05))
    p.ball(paw_center, (0.11, 0.02, 0.09), CREAM, 12, 4)
    for dx, dz in ((-0.12, 0.10), (-0.045, 0.17), (0.045, 0.17), (0.12, 0.10)):
        p.ball(paw_center + np.array((dx, -0.01, dz)), (0.042, 0.018, 0.048), CREAM, 8, 4)
    return p.finish()


def build_tree():
    """ねじれた太い幹と、頭上へ伸びる太い枝（葉は付けない）。高さ 約 6.5。前（+Y）と左右へ枝を張る。"""
    p = Parts("lobby_tree")
    bark = (0.24, 0.16, 0.18)

    def limb(points, radii):
        # 先へ行くほど細くなる筒をつなぐ。つなぎ目は球で埋める
        for index in range(len(points) - 1):
            shade = 0.92 + 0.16 * (index % 2)
            color = tuple(value * shade for value in bark)
            p.rod(points[index], points[index + 1], radii[index], color, 10, radii[index + 1])
            p.ball(points[index + 1], radii[index + 1], color, 10, 5)

    limb([(0, 0, 0), (0.16, 0.10, 1.4), (-0.12, 0.22, 2.8), (0.10, 0.05, 4.0)], [0.60, 0.46, 0.38, 0.30])
    # 根
    for index in range(6):
        angle = TAU * index / 6 + 0.3
        limb([(0.25 * math.cos(angle), 0.25 * math.sin(angle), 0.55), (0.75 * math.cos(angle), 0.75 * math.sin(angle), 0.14),
              (1.15 * math.cos(angle), 1.15 * math.sin(angle), 0.02)], [0.26, 0.17, 0.07])
    # 枝：幹のてっぺんから、外へ・上へ伸びて、先が少し垂れる
    top = np.array((0.10, 0.05, 3.9))
    for angle_deg, reach, rise in ((80, 1.0, 1.0), (20, 0.9, 1.2), (150, 0.95, 0.9), (-60, 0.7, 1.3)):
        angle = math.radians(angle_deg)
        outward = np.array((math.cos(angle), math.sin(angle), 0.0))
        up = np.array((0.0, 0.0, 1.0))
        first = top + outward * 1.5 * reach + up * 1.2 * rise
        second = first + outward * 1.9 * reach + up * 0.7 * rise
        third = second + outward * 1.3 * reach - up * 0.15
        limb([top, first, second, third], [0.26, 0.19, 0.11, 0.045])
        # 途中から、小枝を1本
        side = np.array((-outward[1], outward[0], 0.0))
        limb([first, first + side * 0.9 + up * 0.7, first + side * 1.7 + up * 0.9], [0.12, 0.08, 0.035])
    return p.finish()


def build_wisteria():
    """垂れ下がる藤の花の房1本。原点 = いちばん上（つり下げる点）。小さな花の粒を、らせん状に下へ並べる。"""
    p = Parts("lobby_wisteria")
    p.rod((0, 0, 0), (0, 0, -0.22), 0.014, (0.26, 0.34, 0.24), 5)
    # 上に、葉を3枚（薄いひし形の板）
    for index in range(3):
        angle = 120.0 * index + 20.0
        offset = np.array((0.16, 0, -0.06)) @ mm.rotation(0, 0, angle).T
        p.box(offset, (0.30, 0.11, 0.012), (0.26, 0.44, 0.30), mm.rotation(0, 22, angle))

    count = 26
    top_color = np.array((0.82, 0.70, 0.96))
    bottom_color = np.array((0.50, 0.26, 0.76))
    for index in range(count):
        along = index / (count - 1)
        angle = index * 2.4          # 1粒ごとに約 137 度ずつ回すと、かたよりなく並ぶ
        spread = 0.17 * (1.0 - along) ** 0.7 + 0.015
        size = 0.085 * (1.0 - 0.55 * along) + 0.012
        color = tuple(top_color * (1.0 - along) + bottom_color * along)
        p.ball((spread * math.cos(angle), spread * math.sin(angle), -0.16 - 1.22 * along), (size, size, size * 1.15), color, 6, 3)
    return p.finish()


def build_cat_statue():
    """お座りした猫の像（高さ 0.8）。首にリボン。色はエンジンが金にするので、白で作る（目だけ少し暗くして、顔が分かるようにする）。"""
    p = Parts("lobby_cat_statue")
    shade = (0.55, 0.55, 0.55)
    p.lathe((0, 0, 0), [(0, 0), (0.30, 0), (0.30, 0.04), (0.27, 0.06), (0, 0.06)], WHITE, 24)
    # 胴（下が太い）・おしり・前足
    p.ball((0, -0.03, 0.30), (0.19, 0.22, 0.26), WHITE, 18, 9)
    for side in (-1, 1):
        p.ball((side * 0.14, -0.07, 0.17), (0.12, 0.17, 0.12), WHITE, 14, 6)
        p.rod((side * 0.08, 0.13, 0.36), (side * 0.085, 0.17, 0.06), 0.055, WHITE, 10, 0.05)
        p.ball((side * 0.085, 0.19, 0.085), (0.06, 0.075, 0.04), WHITE, 10, 4)
    # 頭（耳と、閉じた目つき）
    cat_face(p, (0, 0.05, 0.63), (0.30, 0.42, 0.30), WHITE, shade)
    # しっぽ：体の横から前へ、くるりと回す
    tail = [(0.17 * math.cos(angle) + 0.02, 0.24 * math.sin(angle) - 0.03, 0.09 + 0.02 * math.sin(angle * 2)) for angle in np.linspace(-1.9, 1.3, 12)]
    p.path(tail, 0.04, WHITE, 8)
    # 首のリボン
    ring(p, (0, 0.01, 0.47), 0.135, 0.022, shade, n=20)
    for side in (-1, 1):
        p.ball((side * 0.06, 0.15, 0.46), (0.055, 0.02, 0.04), shade, 8, 4)
    return p.finish()


BUILDERS = dict(arch=build_arch, lantern=build_lantern, lantern_glow=lambda:build_lantern(True),
                crystal=build_crystal, fountain=build_fountain, balustrade=build_balustrade,
                banner=build_banner, mushroom=build_mushroom, mushroom_glow=lambda:build_mushroom(True),
                bookshelf=build_bookshelf, bottles_glow=build_bottles_glow, table=build_table,
                orb_stand=build_orb_stand, cushions=build_cushions, chest=build_chest,
                weapon_rack=build_weapon_rack, tree=build_tree, wisteria=build_wisteria, cat_statue=build_cat_statue)


def render_views(objects, camera, prefix):
    """正面と仰角50度。原点を動かさず、本体と発光部品を重ねて確認する。"""
    scene = bpy.context.scene
    for o in scene.objects:
        if o.type == "MESH":
            o.hide_render = o not in objects
    positions = np.vstack([mm.get_world_positions(o) for o in objects])
    for name, direction in (("front", (0,1,.10)), ("top50", (.28*math.cos(math.radians(50)), .96*math.cos(math.radians(50)), math.sin(math.radians(50))))):
        offset = Vector(direction).normalized()
        orientation = (-offset).to_track_quat("-Z", "Y")
        camera.rotation_euler = orientation.to_euler()
        right = np.array(orientation @ Vector((1,0,0)))
        up = np.array(orientation @ Vector((0,1,0)))
        across, height = positions @ right, positions @ up
        center = right*(across.min()+across.max())/2 + up*(height.min()+height.max())/2
        camera.location = Vector(center.tolist()) + offset*30
        camera.data.ortho_scale = float(max(np.ptp(across),np.ptp(height)))*1.16
        scene.render.filepath = os.path.join(PREVIEW_DIR, prefix+"_"+name+".png")
        bpy.ops.render.render(write_still=True)


def main():
    only, preview = mm.parse_arguments()
    if only is not None:
        only = {n.removeprefix("lobby_").removesuffix(".sfm") for n in only}
        unknown = only - LIMITS.keys()
        if unknown:
            raise ValueError("Unknown model: " + ",".join(sorted(unknown)))
    bpy.ops.object.select_all(action="SELECT")
    bpy.ops.object.delete(use_global=False)
    built = {}
    for name, limit in LIMITS.items():
        if only is not None and name not in only:
            continue
        obj = BUILDERS[name]() if name in BUILDERS else build_simple(name)
        obj.data.calc_loop_triangles()
        count = len(obj.data.loop_triangles)
        if count > limit:
            # 目安を少し超えただけなら、知らせるだけにして先へ進む（エンジンの上限は export_sfm が調べる）
            print(f"[warn] {name}: {count} triangles (target {limit})")
        mm.export_sfm(obj.data, os.path.join(mm.MODEL_DIR, "lobby_"+name+".sfm"))
        print(f"[build] lobby_{name}: {count} triangles")
        built[name] = obj
    if preview:
        os.makedirs(PREVIEW_DIR, exist_ok=True)
        camera = mm.setup_preview_scene()
        bpy.context.scene.render.resolution_x = 720
        bpy.context.scene.render.resolution_y = 720
        pairs = {"lantern":"lantern_glow", "bookshelf":"bottles_glow", "mushroom":"mushroom_glow"}
        for name, obj in built.items():
            objects = [obj]
            if name in pairs and pairs[name] in built:
                objects.append(built[pairs[name]])
            render_views(objects, camera, "lobby_"+name)
    print(f"[done] exported {len(built)} lobby models")


if __name__ == "__main__":
    main()
