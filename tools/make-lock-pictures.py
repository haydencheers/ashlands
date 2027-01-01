# Makes the pictures of the lock one works at (Ashlands/Plugins/AshImport/Resources/Lock): modelled here, dressed in photographed steel and wood, and lit.
#   blender -b -P tools/make-lock-pictures.py -- <folder of photographs> <folder to write into> [samples] [only these, by comma]
# The photographs are CC0, from Poly Haven: metal_plate_02 and rough_wood, each a folder with Diffuse, Rough (or arm) and Displacement.
# One unit is the plate's radius. Plate, core and trap: a square of 2.5 units about the middle. Tools: 0.5 wide, 2 long, the middle of the lock at the
# bottom's middle, pointing up. AshPick.cpp draws them so.
import bpy, math, os, sys
from mathutils import Vector

args = sys.argv[sys.argv.index("--") + 1:]
photos, out = args[0], args[1]
samples = int(args[2]) if len(args) > 2 else 128
only = args[3].split(",") if len(args) > 3 else None
os.makedirs(out, exist_ok=True)


def clear():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    s = bpy.context.scene
    s.render.engine = "CYCLES"
    s.cycles.device = "CPU"
    s.cycles.samples = samples
    s.cycles.use_denoising = True
    s.render.threads_mode = "FIXED"
    s.render.threads = 12
    s.render.film_transparent = True
    s.render.image_settings.file_format = "PNG"
    s.render.image_settings.color_mode = "RGBA"
    s.view_settings.view_transform = "AgX"
    s.view_settings.look = "AgX - Medium High Contrast"
    w = bpy.data.worlds.new("w")
    s.world = w
    w.use_nodes = True
    n, l = w.node_tree.nodes, w.node_tree.links
    # What the metal mirrors: a dim room, a bright window above, a warm glow below.
    co, sep, ramp = n.new("ShaderNodeTexCoord"), n.new("ShaderNodeSeparateXYZ"), n.new("ShaderNodeValToRGB")
    l.new(co.outputs["Generated"], sep.inputs[0])
    l.new(sep.outputs["Y"], ramp.inputs[0])
    e = ramp.color_ramp.elements
    e[0].position, e[0].color = 0.0, (0.10, 0.05, 0.02, 1)
    e[1].position, e[1].color = 1.0, (0.55, 0.6, 0.7, 1)
    m = e.new(0.45)
    m.color = (0.03, 0.03, 0.035, 1)
    l.new(ramp.outputs[0], n["Background"].inputs[0])
    n["Background"].inputs[1].default_value = 0.9
    return s


def lamp(at, size, power, color):
    d = bpy.data.lights.new("l", "AREA")
    d.size, d.energy, d.color = size, power, color
    o = bpy.data.objects.new("l", d)
    o.location = at
    o.rotation_euler = (-Vector(at)).to_track_quat("-Z", "Y").to_euler()
    bpy.context.scene.collection.objects.link(o)


def image(folder, names, color):
    for name in names:
        p = os.path.join(photos, folder, name)
        if os.path.exists(p):
            i = bpy.data.images.load(p, check_existing=True)
            i.colorspace_settings.name = "sRGB" if color else "Non-Color"
            return i
    raise SystemExit("no photograph in " + folder)


def material(name, folder, centre, scale, tint, gain, metal, rough, bump, axis="XY", worn=(0, 0, 0)):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    n, l = m.node_tree.nodes, m.node_tree.links
    p = n["Principled BSDF"]
    co, mp = n.new("ShaderNodeTexCoord"), n.new("ShaderNodeMapping")
    l.new(co.outputs["Object"], mp.inputs["Vector"])
    mp.inputs["Location"].default_value = (centre[0], centre[1], 0)
    mp.inputs["Scale"].default_value = (scale, scale, scale)
    if axis == "YX":
        mp.inputs["Rotation"].default_value = (0, 0, math.pi / 2)

    def tex(names, color):
        t = n.new("ShaderNodeTexImage")
        t.image = image(folder, names, color)
        l.new(mp.outputs[0], t.inputs[0])
        return t
    col = tex(["Diffuse.jpg", "Diffuse.png"], True)
    mul = n.new("ShaderNodeMix")
    mul.data_type, mul.blend_type = "RGBA", "MULTIPLY"
    mul.inputs["Factor"].default_value = 1.0
    l.new(col.outputs[0], mul.inputs["A"])
    mul.inputs["B"].default_value = (tint[0] * gain, tint[1] * gain, tint[2] * gain, 1)
    last = mul.outputs["Result"]
    # Edges are rubbed bright, hollows keep the dirt.
    geo, edge = n.new("ShaderNodeNewGeometry"), n.new("ShaderNodeMapRange")
    ao = n.new("ShaderNodeAmbientOcclusion")
    ao.inputs["Distance"].default_value = 0.12
    dirt = n.new("ShaderNodeMapRange")
    dirt.inputs["From Min"].default_value, dirt.inputs["From Max"].default_value = 0.35, 0.95
    dirt.inputs["To Min"].default_value = 0.18
    l.new(ao.outputs["AO"], dirt.inputs["Value"])
    dark = n.new("ShaderNodeVectorMath")
    dark.operation = "SCALE"
    l.new(last, dark.inputs[0])
    l.new(dirt.outputs[0], dark.inputs["Scale"])
    last = dark.outputs[0]
    bev = n.new("ShaderNodeBevel")
    bev.samples = 8
    bev.inputs["Radius"].default_value = 0.012
    if sum(worn) > 0:
        dot = n.new("ShaderNodeVectorMath")
        dot.operation = "DOT_PRODUCT"
        l.new(bev.outputs[0], dot.inputs[0])
        l.new(geo.outputs["Normal"], dot.inputs[1])
        edge.inputs["From Min"].default_value, edge.inputs["From Max"].default_value = 0.995, 0.86
        l.new(dot.outputs["Value"], edge.inputs["Value"])
        mix = n.new("ShaderNodeMix")
        mix.data_type = "RGBA"
        l.new(edge.outputs[0], mix.inputs["Factor"])
        l.new(last, mix.inputs["A"])
        mix.inputs["B"].default_value = (*worn, 1)
        last = mix.outputs["Result"]
    l.new(last, p.inputs["Base Color"])
    p.inputs["Metallic"].default_value = metal
    r = n.new("ShaderNodeMapRange")
    r.inputs["To Min"].default_value, r.inputs["To Max"].default_value = rough
    l.new(tex(["Rough.jpg", "arm.jpg"], False).outputs[0], r.inputs["Value"])
    l.new(r.outputs[0], p.inputs["Roughness"])
    b = n.new("ShaderNodeBump")
    b.inputs["Strength"].default_value, b.inputs["Distance"].default_value = bump
    l.new(col.outputs[0], b.inputs["Height"])
    l.new(bev.outputs[0], b.inputs["Normal"])
    l.new(b.outputs[0], p.inputs["Normal"])
    return m


def iron(): return material("iron", "metal_plate_02", (0.4217, 0.707), 0.078, (1.0, 0.93, 0.84), 2.6, 1.0, (0.28, 0.72), (0.5, 0.02), worn=(0.62, 0.57, 0.5))
def brass(gain=4.4): return material("brass", "metal_plate_02", (0.481, 0.415), 0.1, (1.0, 0.68, 0.3), gain, 1.0, (0.22, 0.6), (0.4, 0.015), worn=(0.95, 0.72, 0.36))
def steel(): return material("steel", "metal_plate_02", (0.44, 0.69), 0.09, (0.95, 1.0, 1.08), 2.3, 1.0, (0.2, 0.55), (0.35, 0.01), worn=(0.6, 0.62, 0.66))
def wood(): return material("wood", "rough_wood", (0.5, 0.5), 0.22, (0.75, 0.48, 0.3), 1.1, 0.0, (0.35, 0.65), (0.6, 0.02))
def black():
    m = bpy.data.materials.new("black")
    m.use_nodes = True
    p = m.node_tree.nodes["Principled BSDF"]
    p.inputs["Base Color"].default_value, p.inputs["Roughness"].default_value = (0.002, 0.0015, 0.001, 1), 1.0
    p.inputs["Specular IOR Level"].default_value = 0.0
    return m


def add(name, verts, faces, mat, smooth=True):
    me = bpy.data.meshes.new(name)
    me.from_pydata(verts, [], faces)
    me.update()
    o = bpy.data.objects.new(name, me)
    bpy.context.scene.collection.objects.link(o)
    o.data.materials.append(mat)
    if smooth:
        for f in me.polygons: f.use_smooth = True
        me.set_sharp_from_angle(angle=math.radians(28))
    return o


# A profile of (radius, height) turned about the axis that looks at us, or about the tool's length.
def turned(name, profile, mat, at=(0, 0), along=False, seg=192):
    v, f = [], []
    for r, z in profile:
        for i in range(seg):
            a = 2 * math.pi * i / seg
            c, s = r * math.cos(a), r * math.sin(a)
            v.append((c + at[0], z, s) if along else (c + at[0], s + at[1], z))
    for j in range(len(profile) - 1):
        for i in range(seg):
            k = (i + 1) % seg
            q = (j * seg + i, j * seg + k, (j + 1) * seg + k, (j + 1) * seg + i)
            f.append(q if along else q[::-1])
    f.append(tuple(range(seg)))
    f.append(tuple((len(profile) - 1) * seg + i for i in range(seg))[::-1])
    o = add(name, v, f, mat)
    bpy.context.view_layer.objects.active = o
    bpy.ops.object.mode_set(mode="EDIT")
    bpy.ops.mesh.select_all(action="SELECT")
    bpy.ops.mesh.normals_make_consistent(inside=False)
    bpy.ops.object.mode_set(mode="OBJECT")
    return o


def box(name, x0, x1, y0, y1, z0, z1, mat, turn=0.0):
    c = ((x0 + x1) / 2, (y0 + y1) / 2)
    v = []
    for z in (z0, z1):
        for x, y in ((x0, y0), (x1, y0), (x1, y1), (x0, y1)):
            v.append((x, y, z))
    return add(name, v, [(3, 2, 1, 0), (4, 5, 6, 7), (0, 1, 5, 4), (1, 2, 6, 5), (2, 3, 7, 6), (3, 0, 4, 7)], mat, False)


def cut(o, *by):
    for b in by:
        m = o.modifiers.new("cut", "BOOLEAN")
        m.operation, m.object, m.solver = "DIFFERENCE", b, "EXACT"
        b.hide_render = True
        b.display_type = "WIRE"


def rod(name, points, mat, flat=None):
    c = bpy.data.curves.new(name, "CURVE")
    c.dimensions, c.resolution_u, c.use_fill_caps = "3D", 24, True
    s = c.splines.new("BEZIER")
    s.bezier_points.add(len(points) - 1)
    for p, (x, y, z, r) in zip(s.bezier_points, points):
        p.co, p.radius = (x, y, z), r
        p.handle_left_type = p.handle_right_type = "AUTO"
    c.bevel_depth, c.bevel_resolution = 1.0, 6
    o = bpy.data.objects.new(name, c)
    if flat: o.scale = (1, 1, flat)
    o.data.materials.append(mat)
    bpy.context.scene.collection.objects.link(o)
    return o


def shoot(name, wide, high, centre, size):
    if only and name not in only: return
    s = bpy.context.scene
    cam = bpy.data.cameras.new("c")
    cam.type, cam.ortho_scale = "ORTHO", max(wide, high)
    o = bpy.data.objects.new("c", cam)
    o.location = (centre[0], centre[1], 8)
    s.collection.objects.link(o)
    s.camera = o
    s.render.resolution_x, s.render.resolution_y = size
    s.render.filepath = os.path.join(out, name + ".png")
    bpy.ops.render.render(write_still=True)


def lights_still():
    lamp((-2.6, 3.4, 3.4), 1.6, 260, (1.0, 0.9, 0.76))
    lamp((3.2, -1.2, 2.6), 2.2, 45, (0.62, 0.74, 1.0))


# For what turns: the light stands nearly before it, or it would be seen to turn along.
def lights_turning():
    lamp((-0.7, 1.4, 5.0), 2.4, 240, (1.0, 0.92, 0.8))
    lamp((1.8, 0.3, 3.5), 1.5, 40, (0.7, 0.8, 1.0))


def rivets(mat, r, angles):
    for a in angles:
        at = (r * math.sin(math.radians(a)), r * math.cos(math.radians(a)))
        turned("rivet", [(0.066, 0.05), (0.066, 0.085), (0.055, 0.112), (0.036, 0.13), (0.014, 0.138), (0.001, 0.139)], mat, at, seg=48)


RIM = [(1.0, -0.06), (1.0, 0.03), (0.985, 0.055), (0.955, 0.07), (0.93, 0.07), (0.905, 0.05), (0.885, 0.05)]

# The plate on the door: a turned rim, a hammered field, a collar of brass about the barrel.
clear()
lights_still()
i, b = iron(), brass()
plate = turned("plate", RIM + [(0.70, 0.05), (0.69, 0.05), (0.69, -0.06)], i)
turned("collar", [(0.735, 0.0), (0.735, 0.085), (0.722, 0.104), (0.69, 0.112), (0.66, 0.1), (0.645, 0.075), (0.645, -0.3)], b)
turned("well", [(0.66, -0.2), (0.66, -0.19), (0.001, -0.19)], black(), seg=96)
rivets(b, 0.815, (45, 135, 225, 315))
grooves = []
for a in range(0, 360, 6):
    if min(abs((a - q + 180) % 360 - 180) for q in (45, 135, 225, 315)) < 9: continue
    g = box("groove", -0.006, 0.006, 0.775, 0.855, 0.035, 0.2, i)
    g.rotation_euler = (0, 0, -math.radians(a))
    grooves.append(g)
bpy.ops.object.select_all(action="DESELECT")
for g in grooves: g.select_set(True)
bpy.context.view_layer.objects.active = grooves[0]
bpy.ops.object.join()
cut(plate, grooves[0])
shoot("plate", 2.5, 2.5, (0, 0), (1024, 1024))

# The barrel with the keyhole.
clear()
lights_turning()
b = brass(2.3)
core = turned("core", [(0.63, -0.3), (0.63, 0.06), (0.615, 0.085), (0.585, 0.095), (0.56, 0.085), (0.545, 0.065), (0.30, 0.065), (0.285, 0.08), (0.26, 0.088), (0.001, 0.088)], b)
round_ = turned("round", [(0.135, -0.24), (0.135, 0.3)], b, (0, 0.06), seg=96)
slot = box("slot", -0.062, 0.062, -0.44, 0.06, -0.24, 0.3, b)
cut(core, round_, slot)
turned("dark", [(0.5, -0.20), (0.5, -0.19), (0.001, -0.19)], black(), seg=64)
shoot("core", 2.5, 2.5, (0, 0), (1024, 1024))

# A trap: a dial with marks to both sides of the top, and no barrel.
clear()
lights_still()
i, b = iron(), brass()
trap = turned("trap", RIM + [(0.87, 0.05), (0.86, 0.03), (0.855, 0.0), (0.30, 0.0), (0.29, 0.03), (0.20, 0.035), (0.001, 0.035)], i)
marks = []
for a in range(-90, 91, 10):
    long_ = a % 30 == 0
    g = box("mark", -0.011 if long_ else -0.006, 0.011 if long_ else 0.006, 0.60 if long_ else 0.66, 0.72, -0.03, 0.2, i)
    g.rotation_euler = (0, 0, -math.radians(a))
    marks.append(g)
bpy.ops.object.select_all(action="DESELECT")
for g in marks: g.select_set(True)
bpy.context.view_layer.objects.active = marks[0]
bpy.ops.object.join()
cut(trap, marks[0])
turned("ring", [(0.60, -0.02), (0.60, 0.02), (0.592, 0.028), (0.575, 0.028), (0.567, 0.02), (0.567, -0.02)], b)
# The spring: a flat coil about the middle.
pts = [(0.0 + (0.30 + 0.19 * t / 60) * math.cos(t / 60 * 5 * math.pi + 2.2), (0.30 + 0.19 * t / 60) * math.sin(t / 60 * 5 * math.pi + 2.2), 0.045, 0.014) for t in range(61)]
rod("spring", pts, steel())
rivets(b, 0.80, (135, 180, 225))
shoot("trap", 2.5, 2.5, (0, 0), (1024, 1024))

# The boss on which the needle turns.
clear()
lights_turning()
turned("boss", [(0.16, 0.0), (0.16, 0.06), (0.148, 0.085), (0.12, 0.095), (0.085, 0.092), (0.078, 0.08), (0.07, 0.08), (0.06, 0.1), (0.03, 0.112), (0.001, 0.113)], brass(), seg=96)
shoot("boss", 0.5, 0.5, (0, 0), (256, 256))

HANDLE = [(0.03, 1.14), (0.052, 1.15), (0.056, 1.2), (0.05, 1.235), (0.058, 1.26), (0.074, 1.33), (0.084, 1.44), (0.08, 1.56), (0.07, 1.68), (0.068, 1.76), (0.077, 1.84), (0.072, 1.9), (0.045, 1.935), (0.001, 1.94)]

# The pick: a thin hooked blade in a turned handle.
clear()
lights_turning()
st, br, wo = steel(), brass(), wood()
rod("blade", [(0.05, 0.0, 0, 0.012), (0.02, 0.022, 0, 0.018), (0.0, 0.10, 0, 0.022), (0.0, 0.5, 0, 0.026), (0.0, 1.2, 0, 0.034)], st, 0.6)
turned("ferrule", HANDLE[:5], br, along=True, seg=64)
turned("handle", HANDLE[4:], wo, along=True, seg=64)
turned("band", [(0.0705, 1.735), (0.076, 1.74), (0.076, 1.775), (0.0705, 1.78)], br, along=True, seg=64)
shoot("pick", 0.5, 2.0, (0, 1.0), (256, 1024))

# The probe for traps: a straight needle in the same handle.
clear()
lights_turning()
st, br, wo = steel(), brass(), wood()
rod("needle", [(0.0, 0.0, 0, 0.03), (0.0, 0.4, 0, 0.026), (0.0, 0.7, 0, 0.018), (0.0, 0.83, 0, 0.004)], st, 0.7)
shoot("needle", 0.5, 2.0, (0, 1.0), (256, 1024))

# The bar that turns the barrel: flat steel, its end bent aside.
clear()
lights_turning()
rod("bar", [(0.0, 0.16, 0, 0.034), (0.0, 0.5, 0, 0.036), (0.0, 1.15, 0, 0.038), (0.015, 1.30, 0, 0.039), (0.075, 1.385, 0, 0.04), (0.19, 1.41, 0, 0.041)], steel(), 0.5)
shoot("wrench", 0.5, 2.0, (0, 1.0), (256, 1024))
