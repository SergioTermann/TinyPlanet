# The cartoon head for make_human.py (TP_STYLE=toon): the face is smoothed into the simple form animation draws
# (no eye sockets, lips or nostrils, just a small pointed nose), the eyes, brows and mouth are drawn on it, the
# hair is modelled as solid, pointed locks over a scalp cap, and the face's shading normals are rounded.
# Everything is measured off the generated body, so it follows the head whatever the shape targets did to it.

import math
import random

import bmesh
import bpy
import numpy as np
from mathutils import Vector
from mathutils.bvhtree import BVHTree

CM = 0.01


def _smooth(a, b, x):
    t = min(max((x - a) / (b - a), 0.0), 1.0)
    return t * t * (3 - 2 * t)


def _lerp(a, b, t):
    return a + (b - a) * t


def _piecewise(x, pts):
    for (x0, y0), (x1, y1) in zip(pts, pts[1:]):
        if x <= x1:
            return _lerp(y0, y1, _smooth(x0, x1, x))
    return pts[-1][1]


class Head:
    """The head's own frame (centre, front, left, up) and its surface, to place things on it by angle."""

    def __init__(self, body):
        dg = bpy.context.evaluated_depsgraph_get()
        ev = body.evaluated_get(dg)
        me = ev.to_mesh()
        mw = body.matrix_world
        verts = [mw @ v.co for v in me.vertices]
        self.bvh = BVHTree.FromPolygons(verts, [tuple(p.vertices) for p in me.polygons])
        ev.to_mesh_clear()
        ep = _group_points(body, "helper-l-eye") + _group_points(body, "helper-r-eye")
        ec = sum(ep, Vector()) / len(ep)
        gi = body.vertex_groups["head"].index
        hv = [mw @ v.co for v in body.data.vertices if any(g.group == gi and g.weight > 0.5 for g in v.groups)]
        top = max(v.z for v in hv)
        skull = [v for v in hv if v.z > ec.z]
        ymid = (min(v.y for v in skull) + max(v.y for v in skull)) * 0.5
        self.eye = ec
        self.top = top
        self.c = Vector((0.0, ymid, ec.z + 2.0 * CM))
        self.front = Vector((0.0, -1.0 if ec.y < ymid else 1.0, 0.0))
        self.up = Vector((0, 0, 1))
        self.left = self.up.cross(self.front)
        self.chin = min(v.z for v in hv)
        print("TP: head centre", tuple(round(x, 3) for x in self.c), "eyes", tuple(round(x, 3) for x in ec), "top", round(top, 3), "front", tuple(self.front))

    def dir(self, theta, phi):
        """theta: degrees down from straight up; phi: degrees round from the front (positive = the head's left)."""
        t, p = math.radians(theta), math.radians(phi)
        return (self.up * math.cos(t) + (self.front * math.cos(p) + self.left * math.sin(p)) * math.sin(t)).normalized()

    def surface(self, theta, phi):
        d = self.dir(theta, phi)
        hit = self.bvh.ray_cast(self.c + d * 0.6, -d)
        if hit[0] is None:
            return self.c + d * 0.1, d
        return hit[0], d

    @staticmethod
    def hairline(phi):
        """How far down (theta) the hair grows at each angle round the head: forehead, temple, over the ear, nape."""
        return _piecewise(abs(phi), [(0, 60), (30, 62), (55, 80), (95, 102), (140, 118), (180, 124)])


def _lock(bm, head, uv, phi0, phi1, th0, th1, width, lift0, lift1, flick, segs=8, ridge=0.42):
    """One lock of hair: a ribbon with a raised ridge that follows the head from (th0, phi0) to (th1, phi1),
    lifting off it by lift0..lift1 (+ flick at the very tip) and tapering to a point."""
    pts, outs = [], []
    for k in range(segs + 1):
        t = k / segs
        th = _lerp(th0, th1, t)
        ph = _lerp(phi0, phi1, t * t * (3 - 2 * t))
        p, d = head.surface(th, ph)
        pts.append(p + d * (_lerp(lift0, lift1, t) + flick * t ** 3))
        outs.append(d)
    rings = []
    for k in range(segs + 1):
        t = k / segs
        tan = (pts[min(k + 1, segs)] - pts[max(k - 1, 0)]).normalized()
        side = tan.cross(outs[k]).normalized()
        up = side.cross(tan).normalized()
        w = width * (_lerp(0.6, 1.0, t / 0.28) if t < 0.28 else max(1.0 - ((t - 0.28) / 0.72) ** 1.7, 0.0))
        if k == segs:
            rings.append([bm.verts.new(pts[k])])
        else:
            h = w * ridge
            rings.append([bm.verts.new(pts[k] - side * w), bm.verts.new(pts[k] + up * h), bm.verts.new(pts[k] + side * w), bm.verts.new(pts[k] - up * h * 0.35)])
    for k in range(segs):
        a, b = rings[k], rings[k + 1]
        for i in range(4):
            j = (i + 1) % 4
            f = bm.faces.new((a[i], a[j], b[j], b[i]) if len(b) == 4 else (a[i], a[j], b[0]))
            f.smooth = True
            for loop in f.loops:
                loop[uv].uv = (0.5, 0.5)
    # the ridge and the two edges stay sharp, so each lock shades as two clean planes
    for k in range(segs):
        a, b = rings[k], rings[k + 1]
        for i in (0, 1, 2):
            e = bm.edges.get((a[i], b[i] if len(b) == 4 else b[0]))
            if e:
                e.smooth = False


def _group_points(body, name):
    gi = body.vertex_groups[name].index
    return [body.matrix_world @ v.co for v in body.data.vertices if any(g.group == gi and g.weight > 0.5 for g in v.groups)]


def shape_face(body, taper=0.24, lift=2.0 * CM, flat=1.4 * CM, nose=0.5):
    """The lower half of an animation face: it narrows steadily from the cheeks to a small chin, the chin sits
    higher (a short jaw), and the mouth lies flat on the face instead of standing forward on a muzzle."""
    me = body.data
    mw = body.matrix_world
    inv = mw.inverted_safe()
    eye = sum(_group_points(body, "helper-l-eye") + _group_points(body, "helper-r-eye"), Vector())
    eye /= len(_group_points(body, "helper-l-eye")) * 2
    lips = _group_points(body, "lips")
    mouth = sum(lips, Vector()) / len(lips)
    skin = _group_points(body, "body")
    chin = min(p.z for p in skin if abs(p.x) < 1.5 * CM and p.y < mouth.y + 3 * CM and p.z > mouth.z - 7 * CM)
    tip = min((p for p in skin if abs(p.x) < 1 * CM and mouth.z < p.z < eye.z), key=lambda p: p.y)
    base_y = tip.y + 1.7 * CM
    for v in me.vertices:
        p = mw @ v.co
        if p.z > eye.z or p.z < chin - 4 * CM:
            continue
        front = 1.0 - _smooth(eye.y + 4 * CM, eye.y + 12 * CM, p.y)     # the whole jaw comes along, back to the ears
        below = _smooth(chin - 4 * CM, chin - 0.5 * CM, p.z)
        k = front * below
        if k <= 0:
            continue
        t = 1.0 - _smooth(chin, eye.z - 1 * CM, p.z)        # 0 at the eyes .. 1 at the chin
        q = p.copy()
        q.x *= 1.0 - taper * t ** 1.6 * k                   # (slow at first: full cheeks, then in to the chin)
        q.z += lift * t * k
        d = math.hypot(p.x - mouth.x, p.z - mouth.z)
        q.y += flat * (1.0 - _smooth(1.5 * CM, 5.5 * CM, d)) * k * (1.0 - _smooth(mouth.y + 2 * CM, mouth.y + 4 * CM, p.y))
        dn = math.hypot(p.x - tip.x, p.z - tip.z)           # a button nose: it keeps half its depth
        if p.y < base_y and dn < 3.0 * CM:
            q.y += (base_y - p.y) * nose * (1.0 - _smooth(1.2 * CM, 3.0 * CM, dn))
        v.co = inv @ q
    me.update()
    print("TP: face shaped, eye", round(eye.z, 3), "mouth", tuple(round(x, 3) for x in mouth), "chin", round(chin, 3))


class FaceField:
    """The front of the face as a height map: how far forward the skin is at each point, seen from straight ahead
    (the face looks down -Y). `raw` is the real face with its small pits closed; `y` is the smooth cartoon face."""

    STEP = 0.2 * CM

    def __init__(self, body, eye, chin, tip):
        dg = bpy.context.evaluated_depsgraph_get()
        ev = body.evaluated_get(dg)
        me = ev.to_mesh()
        mw = body.matrix_world
        bvh = BVHTree.FromPolygons([mw @ v.co for v in me.vertices], [tuple(p.vertices) for p in me.polygons])
        ev.to_mesh_clear()
        self.x0, self.z0 = -9 * CM, chin - 3 * CM
        nx, nz = int(18 * CM / self.STEP) + 1, int((eye.z + 9 * CM - self.z0) / self.STEP) + 1
        far = eye.y + 0.3
        Y = np.full((nz, nx), far, np.float32)
        for iz in range(nz):
            for ix in range(nx):
                hit = bvh.ray_cast(Vector((self.x0 + ix * self.STEP, eye.y - 0.4, self.z0 + iz * self.STEP)), Vector((0, 1, 0)))
                if hit[0] is not None:
                    Y[iz, ix] = hit[0].y

        def window(a, r, fn):
            p = np.pad(a, r, mode="edge")
            out = a.copy()
            for dz in range(-r, r + 1):
                for dx in range(-r, r + 1):
                    if dz * dz + dx * dx <= r * r:
                        out = fn(out, p[r + dz:r + dz + a.shape[0], r + dx:r + dx + a.shape[1]])
            return out

        # close what is narrower than 1.6 cm and deeper than its surroundings: the eye openings, nostrils, the lip line
        raw = window(window(Y, 4, np.minimum), 4, np.maximum)

        def blur(a, sigma, sd):      # smooths along the surface but not across the jaw line (the neck is far behind it)
            r = int(sigma * 2.5)
            p = np.pad(a, r, mode="edge")
            acc, wsum = np.zeros_like(a), np.zeros_like(a)
            for dz in range(-r, r + 1):
                for dx in range(-r, r + 1):
                    n = p[r + dz:r + dz + a.shape[0], r + dx:r + dx + a.shape[1]]
                    w = math.exp(-(dz * dz + dx * dx) / (2 * sigma * sigma)) * np.exp(-((n - a) ** 2) / (2 * sd * sd))
                    acc += n * w
                    wsum += w
            return acc / wsum

        y = blur(blur(raw, 6.0, 1.2 * CM), 4.0, 1.2 * CM)
        # the one feature that stays in the form: a small pointed nose, steeper underneath than above
        zz = (self.z0 + np.arange(nz) * self.STEP)[:, None] - (tip.z + 0.2 * CM)
        xx = (self.x0 + np.arange(nx) * self.STEP)[None, :]
        y -= 0.75 * CM * np.exp(-(xx / (0.5 * CM)) ** 2 - np.where(zz > 0, (zz / (1.5 * CM)) ** 2, (zz / (0.45 * CM)) ** 2))
        self.raw, self.y, self.far = raw, y, far
        gz, gx = np.gradient(y, self.STEP)
        self.gx, self.gz = gx, gz
        front = float(y[(np.abs(xx) < 2 * CM)[0][None, :] & (np.abs(zz) < 4 * CM)].min())
        valid = (y < far - 0.1).astype(np.float32)
        top = 1.0 - np.clip((self.z0 + np.arange(nz) * self.STEP - (eye.z + 4.5 * CM)) / (2.5 * CM), 0, 1)[:, None]
        deep = 1.0 - np.clip((y - front - 3.5 * CM) / (2.0 * CM), 0, 1)
        self.w = valid * top * deep
        print("TP: face field", (nz, nx), "front", round(front, 3))

    def _at(self, grid, x, z):
        fx = min(max((x - self.x0) / self.STEP, 0.0), grid.shape[1] - 1.001)
        fz = min(max((z - self.z0) / self.STEP, 0.0), grid.shape[0] - 1.001)
        ix, iz = int(fx), int(fz)
        tx, tz = fx - ix, fz - iz
        return float((grid[iz, ix] * (1 - tx) + grid[iz, ix + 1] * tx) * (1 - tz) + (grid[iz + 1, ix] * (1 - tx) + grid[iz + 1, ix + 1] * tx) * tz)

    def depth(self, x, z):
        return self._at(self.y, x, z)

    def weight(self, x, z):
        return self._at(self.w, x, z)

    def normal(self, x, z):
        return Vector((self._at(self.gx, x, z), -1.0, self._at(self.gz, x, z))).normalized()


def smooth_face(body):
    """Moves the skin of the face onto the smooth cartoon face. What lies just under it is laid flat right behind
    it, and the vertices of the eye sockets, nostrils and mouth are noted as `inside` for close_face to remove.
    Returns the field and, for each vertex it moved, the shading normal the face should have there."""
    me = body.data
    mw = body.matrix_world
    inv = mw.inverted_safe()
    eyes = [sum(_group_points(body, "helper-%s-eye" % s), Vector()) / len(_group_points(body, "helper-%s-eye" % s)) for s in "lr"]
    eye = (eyes[0] + eyes[1]) * 0.5
    lips = _group_points(body, "lips")
    mouth = sum(lips, Vector()) / len(lips)
    skin = _group_points(body, "body")
    chin = min(p.z for p in skin if abs(p.x) < 1.5 * CM and p.y < mouth.y + 3 * CM and p.z > mouth.z - 7 * CM)
    tip = min((p for p in skin if abs(p.x) < 1 * CM and mouth.z < p.z < eye.z), key=lambda p: p.y)
    field = FaceField(body, eye, chin, tip)
    gi = body.vertex_groups["body"].index
    normals = {}
    inside = set()
    for v in me.vertices:
        if not any(g.group == gi and g.weight > 0.5 for g in v.groups):
            continue
        p = mw @ v.co
        if abs(p.x) > 8.8 * CM or p.z < chin - 2.8 * CM or p.z > eye.z + 8.8 * CM:
            continue
        w = field.weight(p.x, p.z)
        if w <= 0:
            continue
        target = field.depth(p.x, p.z)
        d = p.y - field._at(field.raw, p.x, p.z)
        pocket = d < 6 * CM and (any(math.hypot(p.x - e.x, p.z - e.z) < 2.8 * CM for e in eyes) or math.hypot(p.x - tip.x, p.z - tip.z) < 2.2 * CM
                                 or (abs(p.x) < 3.3 * CM and abs(p.z - mouth.z) < 1.6 * CM and d < 5 * CM))
        if abs(d) < 0.8 * CM:
            p.y += (target - p.y) * w
        elif (pocket or p.y < target + 0.1 * CM) and d < 8 * CM:
            p.y += (target + 0.1 * CM - p.y) * w
            if pocket:
                inside.add(v.index)
        else:
            continue
        v.co = inv @ p
        normals[v.index] = (field.normal(p.x, p.z), w)
    me.update()
    print("TP: face smoothed,", len(normals), "vertices; eye", round(eye.z, 3), "mouth", round(mouth.z, 3), "nose", round(tip.z, 3), "chin", round(chin, 3))
    return {"field": field, "normals": normals, "inside": inside, "eye": eye, "mouth": mouth, "tip": tip, "chin": chin}


def close_face(body, face):
    """Removes the faces of the eye sockets, nostrils and mouth and closes the openings they leave with skin, so
    the cartoon face is one unbroken surface. (Faces only: the vertices stay, so nothing that goes by vertex
    number - weights, the fitting of the clothes - is disturbed.)"""
    me = body.data
    bm = bmesh.new()
    bm.from_mesh(me)
    uv = bm.loops.layers.uv.active
    inside, moved = face["inside"], face["normals"]
    doomed = [f for f in bm.faces if any(v.index in inside for v in f.verts)]
    # ... and what smoothing folded over onto the face: the inner sides of the lips and lids, which now lie in
    # the same plane as the skin in front of them, facing the wrong way
    for f in bm.faces:
        if all(v.index in moved and moved[v.index][1] > 0.9 and abs(v.co.x) < 5.5 * CM for v in f.verts):
            f.normal_update()
            if f.normal.y > -0.15 and f not in doomed:
                doomed.append(f)
    bmesh.ops.delete(bm, geom=doomed, context="FACES_ONLY")
    edges = [e for e in bm.edges if e.is_boundary and e.verts[0].index in moved and e.verts[1].index in moved]
    new = bmesh.ops.holes_fill(bm, edges=edges, sides=0)["faces"]
    for f in new:
        f.normal_update()
        if f.normal.y > 0:               # the face looks down -Y
            f.normal_flip()
        f.smooth = True
        for loop in f.loops:             # material and texture position from the skin next to it
            near = next((l for l in loop.vert.link_loops if l.face not in new), None)
            if near:
                f.material_index = near.face.material_index
                if uv:
                    loop[uv].uv = near[uv].uv
    bmesh.ops.triangulate(bm, faces=new)
    bm.to_mesh(me)
    bm.free()
    me.update()
    print("TP: face closed:", len(doomed), "faces removed,", len(new), "openings filled")


def _egg(head, p):
    return Vector(((p.x - head.c.x), (p.y - head.c.y), (p.z - head.c.z) * 0.75)).normalized()


def build_features(body, rig, head, face, texture, eye_scale=1.0):
    """The drawn part of the face: eyes, brows and mouth as small patches lying on the skin, all on one texture
    sheet (toon_textures.py: the eyes in the top half, the brows under them, then the mouth and the nose's shadow)."""
    field = face["field"]
    eye, mouth = face["eye"], face["mouth"]
    ex = 3.75 * CM
    ez = eye.z - 0.8 * CM
    es = 4.4 * CM * eye_scale
    tip = face["tip"]
    patches = [   # centre x, centre z, width, height, uv rect (u0, v0, u1, v1) with v measured from the top of the sheet
        (-ex, ez, es, es, (0.0, 0.0, 0.5, 0.5)), (ex, ez, es, es, (0.5, 0.0, 1.0, 0.5)),
        (-ex, ez + es * 0.53, es * 0.92, es * 0.23, (0.0, 0.5, 0.5, 0.625)), (ex, ez + es * 0.53, es * 0.92, es * 0.23, (0.5, 0.5, 1.0, 0.625)),
        (0.0, mouth.z + 0.8 * CM, 3.2 * CM, 0.8 * CM, (0.0, 0.625, 0.5, 0.75)),
        (0.0, tip.z - 0.25 * CM, 2.4 * CM, 0.6 * CM, (0.5, 0.625, 1.0, 0.75)),
    ]
    bm = bmesh.new()
    uv = bm.loops.layers.uv.new("UVMap")
    NX, NZ = 10, 8
    normals = []
    for cx, cz, w, h, (u0, v0, u1, v1) in patches:
        grid = []
        for j in range(NZ + 1):
            row = []
            for i in range(NX + 1):
                x, z = cx + (i / NX - 0.5) * w, cz + (j / NZ - 0.5) * h
                p = Vector((x, field.depth(x, z) - 0.15 * CM, z))
                row.append((bm.verts.new(p), (_lerp(u0, u1, i / NX), 1.0 - _lerp(v1, v0, j / NZ))))
                normals.append((field.normal(x, z) * 0.4 + _egg(head, p) * 0.6).normalized())
            grid.append(row)
        for j in range(NZ):
            for i in range(NX):
                quad = (grid[j][i], grid[j][i + 1], grid[j + 1][i + 1], grid[j + 1][i])
                f = bm.faces.new([q[0] for q in quad])
                f.smooth = True
                for loop, q in zip(f.loops, quad):
                    loop[uv].uv = q[1]
    me = bpy.data.meshes.new("FaceToon")
    bm.normal_update()
    bm.to_mesh(me)
    bm.free()
    me.normals_split_custom_set_from_vertices(normals)
    obj = bpy.data.objects.new("Face_toon", me)
    bpy.context.scene.collection.objects.link(obj)
    mat = bpy.data.materials.new("Face")
    mat.use_nodes = True
    nodes = mat.node_tree.nodes
    tex = nodes.new("ShaderNodeTexImage")
    tex.image = bpy.data.images.load(texture)
    bsdf = next(n for n in nodes if n.type == "BSDF_PRINCIPLED")
    mat.node_tree.links.new(tex.outputs["Color"], bsdf.inputs["Base Color"])
    mat.node_tree.links.new(tex.outputs["Alpha"], bsdf.inputs["Alpha"])
    me.materials.append(mat)
    g = obj.vertex_groups.new(name="head")
    g.add(list(range(len(me.vertices))), 1.0, "REPLACE")
    obj.parent = rig
    mod = obj.modifiers.new("Armature", "ARMATURE")
    mod.object = rig
    print("TP: face features", len(me.vertices), "verts")


def build_hair(body, rig, head, seed=7):
    rnd = random.Random(seed)
    bm = bmesh.new()
    uv = bm.loops.layers.uv.new("UVMap")

    # --- scalp cap: hides the skin between the locks
    NP, NT = 56, 12
    rows = []
    for j in range(NT + 1):
        row = []
        for i in range(NP):
            phi = -180.0 + 360.0 * i / NP
            th = (Head.hairline(phi) - 2.0) * j / NT
            p, d = head.surface(th, phi)
            row.append(bm.verts.new(p + d * 0.5 * CM))
        rows.append(row)
    for j in range(NT):
        for i in range(NP):
            i2 = (i + 1) % NP
            f = bm.faces.new((rows[j][i], rows[j + 1][i], rows[j + 1][i2], rows[j][i2]))
            f.smooth = True
            for loop in f.loops:
                loop[uv].uv = (0.5, 0.5)

    j = lambda a, b: rnd.uniform(a, b)
    # --- back and sides, two rows: the upper one comes off the crown, the lower one hangs past the hairline
    NB = 20
    for i in range(NB):
        phi = 48.0 + (i + 0.5) * (264.0 / NB) + j(-3, 3)
        phi = phi if phi <= 180 else phi - 360
        hl = Head.hairline(phi)
        _lock(bm, head, uv, phi + j(-4, 4), phi + j(-9, 9), j(4, 10), hl * j(0.62, 0.72), j(2.6, 3.3) * CM, 0.9 * CM, j(1.5, 2.1) * CM, j(0.2, 0.8) * CM)
    for i in range(NB):
        phi = 48.0 + i * (264.0 / NB) + j(-3, 3)
        phi = phi if phi <= 180 else phi - 360
        hl = Head.hairline(phi)
        back = _smooth(95, 150, abs(phi))
        _lock(bm, head, uv, phi + j(-3, 3), phi + j(-8, 8), hl * j(0.36, 0.44), hl + _lerp(j(3, 9), j(8, 16), back), j(2.3, 3.0) * CM, 0.8 * CM, j(1.2, 1.7) * CM, j(0.6, 1.5) * CM)
    # --- fringe: swept a little to one side, longer towards the temples, each lock ending in its own point
    NF = 9
    for i in range(NF):
        u = i / (NF - 1) * 2 - 1                       # -1 .. 1 across the forehead
        phi0 = u * 46 + j(-3, 3)
        phi1 = u * 60 + 9 + j(-5, 5)                    # fans out and leans to the head's left
        th1 = _lerp(80, 93, abs(u) ** 1.5) + j(-3, 3) - (5 if i == NF // 2 else 0)
        _lock(bm, head, uv, phi0, phi1, j(6, 12), th1, j(1.9, 2.5) * CM, 1.0 * CM, j(1.7, 2.3) * CM, j(0.2, 0.6) * CM, ridge=0.36)
    for i in range(6):                                  # a second, shorter row behind it for body
        u = (i + 0.5) / 6 * 2 - 1
        _lock(bm, head, uv, u * 50 + j(-4, 4), u * 64 + 4 + j(-6, 6), j(3, 8), j(62, 72), j(2.4, 3.0) * CM, 1.3 * CM, j(2.2, 2.8) * CM, j(0.3, 0.9) * CM)
    for sgn in (1, -1):                                 # sideburns, in front of the ears
        _lock(bm, head, uv, sgn * 60, sgn * 70, 38, j(104, 110), j(1.8, 2.2) * CM, 0.7 * CM, 0.9 * CM, 0.2 * CM)
        _lock(bm, head, uv, sgn * 72, sgn * 79, 42, j(96, 102), j(1.8, 2.2) * CM, 0.7 * CM, 1.0 * CM, 0.3 * CM)
    # --- a few locks standing off the crown, so the outline of the head is not a smooth ball
    for i in range(7):
        phi = j(-180, 180)
        _lock(bm, head, uv, phi, phi + j(-25, 25), j(2, 8), j(30, 46), j(2.0, 2.6) * CM, 1.4 * CM, j(2.6, 3.6) * CM, j(0.8, 1.8) * CM, segs=6)

    me = bpy.data.meshes.new("HairToon")
    bm.normal_update()
    bm.to_mesh(me)
    bm.free()
    hair = bpy.data.objects.new("Hair_toon", me)
    bpy.context.scene.collection.objects.link(hair)
    mat = bpy.data.materials.new("Hair")
    mat.diffuse_color = (0.035, 0.04, 0.07, 1)
    me.materials.append(mat)
    g = hair.vertex_groups.new(name="head")
    g.add(list(range(len(me.vertices))), 1.0, "REPLACE")
    hair.parent = rig
    mod = hair.modifiers.new("Armature", "ARMATURE")
    mod.object = rig
    print("TP: hair", len(me.vertices), "verts", len(me.polygons), "faces")


def round_face_normals(body, head, face, amount=0.8):
    """Blends the head's shading normals towards those of an egg around its centre, so cel shading draws the face
    as one rounded form with a single clean shadow edge. On the smoothed face the normals come from the smooth
    form itself (the squashed geometry under it has none worth using)."""
    me = body.data
    mw = body.matrix_world
    inv = mw.to_3x3().inverted_safe()
    gi = body.vertex_groups["head"].index
    normals = []
    n_changed = 0
    for v in me.vertices:
        n = v.normal.copy()
        w = max((g.weight for g in v.groups if g.group == gi), default=0.0)
        if w > 0.3:
            p = mw @ v.co
            egg = (inv @ _egg(head, p)).normalized()
            k = amount * _smooth(0.3, 0.8, w) * _smooth(head.chin + 1.0 * CM, head.chin + 5.0 * CM, p.z)
            if k > 0:
                n = (n * (1 - k) + egg * k).normalized()
                n_changed += 1
            if v.index in face["normals"]:
                fn, fw = face["normals"][v.index]
                n = (n * (1 - fw) + ((inv @ fn).normalized() * 0.4 + egg * 0.6).normalized() * fw).normalized()
        normals.append(n)
    me.normals_split_custom_set_from_vertices(normals)
    print("TP: rounded normals on", n_changed, "head vertices")


def build(body, rig, face, texture, eye_scale=1.0):
    close_face(body, face)
    head = Head(body)
    build_hair(body, rig, head)
    build_features(body, rig, head, face, texture, eye_scale)
    round_face_normals(body, head, face)
