"""Creates the materials and the PlanetMap level for TinyPlanet.

Run headless:
  UnrealEditor-Cmd TinyPlanet.uproject -run=pythonscript -script=<this file>
"""
import os

import unreal

AT = unreal.AssetToolsHelpers.get_asset_tools()
MEL = unreal.MaterialEditingLibrary
EAL = unreal.EditorAssetLibrary
MP = unreal.MaterialProperty

MAT_DIR = "/Game/Materials"


def new_material(name):
    path = f"{MAT_DIR}/{name}"
    if EAL.does_asset_exist(path):
        EAL.delete_asset(path)
    return AT.create_asset(name, MAT_DIR, unreal.Material, unreal.MaterialFactoryNew())


def expr(mat, cls, x, y):
    return MEL.create_material_expression(mat, cls, x, y)


def vparam(mat, name, default, x, y):
    e = expr(mat, unreal.MaterialExpressionVectorParameter, x, y)
    e.set_editor_property("parameter_name", name)
    e.set_editor_property("default_value", unreal.LinearColor(*default))
    return e


def sparam(mat, name, default, x, y):
    e = expr(mat, unreal.MaterialExpressionScalarParameter, x, y)
    e.set_editor_property("parameter_name", name)
    e.set_editor_property("default_value", default)
    return e


def finish(mat):
    for flag in ("used_with_instanced_static_meshes", "used_with_static_lighting"):
        try:
            mat.set_editor_property(flag, True)
        except Exception as e:  # noqa
            unreal.log_warning(f"cannot set {flag}: {e}")
    MEL.layout_material_expressions(mat)
    MEL.recompile_material(mat)
    EAL.save_loaded_asset(mat)
    unreal.log(f"[TinyPlanet] built {mat.get_path_name()}")


def noise(mat, scale, lo, hi, x, y, levels=3):
    n = expr(mat, unreal.MaterialExpressionNoise, x, y)
    n.set_editor_property("scale", scale)
    n.set_editor_property("levels", levels)
    n.set_editor_property("output_min", lo)
    n.set_editor_property("output_max", hi)
    return n


STYLE_PATH = f"{MAT_DIR}/MPC_Style"


def build_style():
    """One global switch every material can read: Toon = 1 for the cartoon look, 0 for the realistic one.
    Kept if it already exists, because materials refer to its parameters by id."""
    if EAL.does_asset_exist(STYLE_PATH):
        return unreal.load_asset(STYLE_PATH)
    mpc = AT.create_asset("MPC_Style", MAT_DIR, unreal.MaterialParameterCollection, unreal.MaterialParameterCollectionFactoryNew())
    p = unreal.CollectionScalarParameter()
    p.set_editor_property("parameter_name", "Toon")
    p.set_editor_property("default_value", 1.0)
    mpc.set_editor_property("scalar_parameters", [p])
    EAL.save_loaded_asset(mpc)
    unreal.log(f"[TinyPlanet] built {STYLE_PATH}")
    return mpc


def toon_switch(m, x, y):
    """The style switch as a material value (1 = cartoon)."""
    e = expr(m, unreal.MaterialExpressionCollectionParameter, x, y)
    e.set_editor_property("collection", build_style())
    e.set_editor_property("parameter_name", "Toon")
    return e


def by_style(m, real, toon, x, y):
    """A constant that differs between the two looks."""
    l = expr(m, unreal.MaterialExpressionLinearInterpolate, x, y)
    l.set_editor_property("const_a", real)
    l.set_editor_property("const_b", toon)
    MEL.connect_material_expressions(toon_switch(m, x - 250, y), "", l, "Alpha")
    return l


def calm(m, node, amount, x, y):
    """Fades a colour-variation factor towards 1 in the cartoon look: flat, clean colour instead of grain."""
    l = expr(m, unreal.MaterialExpressionLinearInterpolate, x, y)
    MEL.connect_material_expressions(node, "", l, "A")
    l.set_editor_property("const_b", 1.0)
    MEL.connect_material_expressions(by_style(m, 0.0, amount, x - 150, y + 120), "", l, "Alpha")
    return l


def _enum(cls, *wanted):
    """Finds an enum member by name whatever spelling this engine version's Python gives it."""
    names = {n.replace("_", "").upper(): n for n in dir(cls) if not n.startswith("_")}
    for w in wanted:
        k = w.replace("_", "").upper()
        if k in names:
            return getattr(cls, names[k])
    raise RuntimeError(f"{cls.__name__}: none of {wanted} in {sorted(names.values())}")


TOON_CODE = r"""
const float3 LW = float3(0.3, 0.59, 0.11);
float2 vuv = GetViewportUV(Parameters);
float4 vs = GetSceneTextureViewSize(PPI_PostProcessInput0);
float2 uvC = ViewportUVToSceneTextureUV(vuv, PPI_PostProcessInput0);
float2 uvG = ViewportUVToSceneTextureUV(vuv, PPI_SceneDepth);
float3 scene = SceneTextureLookup(uvC, PPI_PostProcessInput0, false).rgb;
float d0 = SceneTextureLookup(uvG, PPI_SceneDepth, false).r;
float3 n0 = SceneTextureLookup(uvG, PPI_WorldNormal, false).xyz;
float sm0 = SceneTextureLookup(uvG, PPI_ShadingModelID, false).r;
float3 base = SceneTextureLookup(uvG, PPI_BaseColor, false).rgb;
float lit = (sm0 > 0.5 && d0 < 4.0e5) ? 1.0 : 0.0;

// ---- light in stops: how much light falls on the surface (its brightness for its own colour). It is sorted
// into bands by that amount itself, not by how bright it looks at the moment: the eye's adaptation drifts
// whenever the view changes, and bands tied to it would creep over every wall. Only what really is about
// "bright" and "dark" to the eye (the glow of lamps, the tint of shadows) follows the adaptation.
float lb = max(dot(base, LW), 0.04);
float ex = log2(max(Exposure, 1.0e-6));
float xa = log2(max(dot(scene, LW) * ResolvedView.OneOverPreExposure / lb, 1.0e-6));
float x = xa + ex;
float y = (xa - Phase) / Step;
float q = floor(y) + smoothstep(0.5 - Soft, 0.5 + Soft, frac(y));
float xq = q * Step + Phase + ex;
xq = lerp(xq, x, smoothstep(Pivot + 1.0, Pivot + 2.2, x));   // lamps and glints keep their glow
float xo = (xq < Pivot) ? Pivot + (xq - Pivot) * Contrast : xq;
float s = clamp(exp2(xo - x), 0.2, 6.0);
float k = Bands * lit;
float3 col = scene * lerp(1.0, s, k);
float sh = saturate((Pivot - xq) / (2.0 * Step));
col *= lerp(float3(1.0, 1.0, 1.0), ShadowTint.rgb, sh * k);
// skin in shade keeps its own warm colour (sky light alone would grey it), the way faces are painted
float skin = (abs(sm0 - 2.0) < 0.5) ? 1.0 : 0.0;
float3 warm = base * (dot(col, LW) / lb) * SkinShadow.rgb;
// ... and never falls more than one band into shadow: a face stays readable against the light
warm *= max(1.0, exp2(Pivot - Step) * lb / (ResolvedView.OneOverPreExposure * Exposure) / max(dot(warm, LW), 1.0e-5));
col = lerp(col, warm, skin * saturate((Pivot - xq) / Step) * k);

// ---- ink: where depth breaks (in 1/z, which is straight across any flat surface) or the surface creases
float pxw = max(1.0, InkWidth * vs.y / 1080.0);
float2 du = vs.zw * pxw;
float lap = 0.0; float nd = 0.0; float dn = d0;
float fol = (abs(sm0 - 6.0) < 0.5) ? 1.0 : 0.0;
for (int i = 0; i < 4; i++)
{
	float2 o = (i == 0) ? float2(1, 0) : (i == 1) ? float2(-1, 0) : (i == 2) ? float2(0, 1) : float2(0, -1);
	float2 u = ClampSceneTextureUV(ViewportUVToSceneTextureUV(vuv + o * du, PPI_SceneDepth), PPI_SceneDepth);
	float d = SceneTextureLookup(u, PPI_SceneDepth, false).r;
	float3 n = SceneTextureLookup(u, PPI_WorldNormal, false).xyz;
	float sm = SceneTextureLookup(u, PPI_ShadingModelID, false).r;
	lap += 1.0 / d;
	nd = max(nd, 1.0 - dot(n0, n));
	dn = min(dn, d);
	fol = max(fol, (abs(sm - 6.0) < 0.5) ? 1.0 : 0.0);
}
float de = abs(lap - 4.0 / d0) * dn;
float e = max(smoothstep(InkDepth, InkDepth * 2.5, de), smoothstep(InkNormal, InkNormal + 0.25, nd) * step(dn, 3.0e5));
e *= lerp(1.0, InkFarMin, smoothstep(InkNear, InkFar, dn)) * lerp(1.0, FoliageInk, fol);
e *= Ink;
col = lerp(col, col * InkColor.rgb, saturate(e));

// ---- sky: painted brighter and bluer than the physical one
float sky = (sm0 < 0.5 && d0 >= 4.0e5) ? 1.0 : 0.0;
float sl = dot(col, LW);
col = lerp(col, max(sl + (col - sl) * SkySat, 0.0) * lerp(SkyGain, 1.0, Night), sky * Bands);

if (Debug > 0.5)
{
	// false colour by stops of light, to calibrate Phase and Pivot
	float b = floor(x);
	float3 c = (b < -3.0) ? float3(0.3, 0, 0.5) : (b < -2.0) ? float3(0, 0, 1) : (b < -1.0) ? float3(0, 0.7, 0.9) : (b < 0.0) ? float3(0, 0.8, 0)
		: (b < 1.0) ? float3(0.9, 0.9, 0) : (b < 2.0) ? float3(1, 0.45, 0) : (b < 3.0) ? float3(1, 0, 0) : float3(1, 1, 1);
	col = lerp(scene, c * 0.5 / (ResolvedView.OneOverPreExposure * Exposure), lit);
}
return col;
"""

# Phones (mobile forward shading): the post-process pass sees only the picture and its depth, no G-buffer (no normals,
# base colour or shading model). The same look as far as those two allow: light stepped by its own brightness, shade
# cooled, ink where the depth breaks, the sky painted brighter. No crease lines, no skin or foliage special cases.
# (The mobile shading path reads scene textures with MobileSceneTextureLookup; SceneTextureLookup is desktop only.)
TOON_CODE_MOBILE = r"""
const float3 LW = float3(0.3, 0.59, 0.11);
float2 vuv = GetViewportUV(Parameters);
float4 vs = GetSceneTextureViewSize(PPI_PostProcessInput0);
float2 uvC = ViewportUVToSceneTextureUV(vuv, PPI_PostProcessInput0);
float2 uvG = ViewportUVToSceneTextureUV(vuv, PPI_SceneDepth);
float3 scene = MobileSceneTextureLookup(Parameters, PPI_PostProcessInput0, uvC).rgb;
float d0 = MobileSceneTextureLookup(Parameters, PPI_SceneDepth, uvG).r;
float lit = (d0 < 4.0e5) ? 1.0 : 0.0;

// ---- light in stops, sorted into soft-edged steps (by how bright it looks: there is no base colour to divide out,
// so the steps are gentler than on desktop)
float ex = log2(max(Exposure, 1.0e-6));
float x = log2(max(dot(scene, LW) * ResolvedView.OneOverPreExposure, 1.0e-6)) + ex;
float y = (x - ex - Phase) / Step;
float q = floor(y) + smoothstep(0.5 - Soft, 0.5 + Soft, frac(y));
float xq = q * Step + Phase + ex;
xq = lerp(xq, x, smoothstep(Pivot + 1.0, Pivot + 2.2, x));
float s = clamp(exp2(xq - x), 0.5, 2.0);
float k = Bands * lit * 0.6;
float3 col = scene * lerp(1.0, s, k);
float sh = saturate((Pivot - xq) / (2.0 * Step));
col *= lerp(float3(1.0, 1.0, 1.0), ShadowTint.rgb, sh * k);

// ---- ink where depth breaks (in 1/z, straight across any flat surface)
float pxw = max(1.0, InkWidth * vs.y / 1080.0);
float2 du = vs.zw * pxw;
float lap = 0.0; float dn = d0;
for (int i = 0; i < 4; i++)
{
	float2 o = (i == 0) ? float2(1, 0) : (i == 1) ? float2(-1, 0) : (i == 2) ? float2(0, 1) : float2(0, -1);
	float2 u = ClampSceneTextureUV(ViewportUVToSceneTextureUV(vuv + o * du, PPI_SceneDepth), PPI_SceneDepth);
	float d = MobileSceneTextureLookup(Parameters, PPI_SceneDepth, u).r;
	lap += 1.0 / d;
	dn = min(dn, d);
}
float de = abs(lap - 4.0 / d0) * dn;
float e = smoothstep(InkDepth, InkDepth * 2.5, de) * lerp(1.0, InkFarMin, smoothstep(InkNear, InkFar, dn)) * Ink;
col = lerp(col, col * InkColor.rgb, saturate(e));

// ---- sky: painted brighter and bluer
float sky = 1.0 - lit;
float sl = dot(col, LW);
col = lerp(col, max(sl + (col - sl) * SkySat, 0.0) * lerp(SkyGain, 1.0, Night), sky * Bands);
// debug view: red = depth (every 10 m), green = solid (not sky), blue = ink
if (Debug > 0.5) return float3(frac(d0 / 1000.0), lit, saturate(e));
return col;
"""

# name, default
TOON_SCALARS = [
    ("Bands", 1.0), ("Step", 1.1), ("Phase", 0.1), ("Soft", 0.07), ("Pivot", 1.5), ("Contrast", 1.0),
    ("Ink", 0.9), ("InkWidth", 1.6), ("InkDepth", 0.03), ("InkNormal", 0.35), ("InkNear", 2500.0), ("InkFar", 9000.0),
    ("InkFarMin", 0.35), ("FoliageInk", 0.15), ("SkyGain", 1.9), ("SkySat", 1.25), ("Night", 0.0), ("Debug", 0.0),
]
TOON_VECTORS = [("InkColor", (0.14, 0.11, 0.17, 1)), ("ShadowTint", (0.93, 0.95, 1.06, 1)), ("SkinShadow", (1.15, 1.0, 0.97, 1))]


def build_toon():
    """The cartoon look, done once for the whole picture after lighting: light is sorted into a few flat
    steps (so shading reads as blocks of colour, not gradients), shadows are lifted and cooled, and ink
    lines are drawn where the depth breaks or the surface creases. Glowing things are left alone and the sky
    is painted brighter. It runs before depth of field, where the picture holds only the solid things: water
    and glass are laid over it afterwards (the temporal upscaler keeps them separate), so they stay as they are.
    The game drives the parameters; weight 0 switches it off."""
    m = new_material("M_Toon")
    m.set_editor_property("material_domain", unreal.MaterialDomain.MD_POST_PROCESS)
    m.set_editor_property("blendable_location", _enum(unreal.BlendableLocation, "BL_SceneColorBeforeDOF", "BL_BeforeTranslucency"))
    c = expr(m, unreal.MaterialExpressionCustom, -300, 0)
    c.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3)
    c.set_editor_property("code", TOON_CODE)
    ins, wires = [], []

    def add(name, node, out=""):
        ci = unreal.CustomInput()
        ci.set_editor_property("input_name", name)
        ins.append(ci)
        wires.append((node, out, name))

    # the scene textures are fetched inside the code (at several offsets); wiring them in is what tells the
    # compiler this material uses them
    y = -600
    for name, ids in (("TScene", ("PPI_PostProcessInput0",)), ("TDepth", ("PPI_SceneDepth",)), ("TNormal", ("PPI_WorldNormal",)),
                      ("TBase", ("PPI_BaseColor",)), ("TModel", ("PPI_ShadingModelID",))):
        t = expr(m, unreal.MaterialExpressionSceneTexture, -900, y)
        t.set_editor_property("scene_texture_id", _enum(unreal.SceneTextureId, *ids))
        add(name, t, "Color")
        y += 220
    add("Exposure", expr(m, unreal.MaterialExpressionEyeAdaptation, -900, y))
    for name, default in TOON_SCALARS:
        y += 90
        add(name, sparam(m, name, default, -900, y))
    for name, default in TOON_VECTORS:
        y += 200
        add(name, vparam(m, name, default, -900, y))
    c.set_editor_property("inputs", ins)
    for node, out, name in wires:
        if not MEL.connect_material_expressions(node, out, c, name):
            raise RuntimeError(f"M_Toon: cannot wire {name}")

    # Phones: a second version that reads only the picture and the depth (the G-buffer nodes above are never
    # compiled there: the feature level switch only compiles the branch for the platform at hand)
    cm = expr(m, unreal.MaterialExpressionCustom, -300, 600)
    cm.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3)
    cm.set_editor_property("code", TOON_CODE_MOBILE)
    gbuffer = {"TNormal", "TBase", "TModel"}
    mins = []
    for ci in ins:
        name = str(ci.get_editor_property("input_name"))   # (an unreal.Name, not a str)
        if name in gbuffer:
            continue
        mi = unreal.CustomInput()
        mi.set_editor_property("input_name", name)
        mins.append(mi)
    cm.set_editor_property("inputs", mins)
    for node, out, name in wires:
        if name in gbuffer:
            continue
        if not MEL.connect_material_expressions(node, out, cm, name):
            raise RuntimeError(f"M_Toon (mobile): cannot wire {name}")
    sw = expr(m, unreal.MaterialExpressionFeatureLevelSwitch, 0, 200)
    if not MEL.connect_material_expressions(c, "", sw, "Default"):
        raise RuntimeError("M_Toon: cannot wire the desktop version")
    if not MEL.connect_material_expressions(cm, "", sw, "ES3_1"):
        raise RuntimeError("M_Toon: cannot wire the mobile version")
    MEL.connect_material_property(sw, "", MP.MP_EMISSIVE_COLOR)
    MEL.layout_material_expressions(m)
    MEL.recompile_material(m)
    EAL.save_loaded_asset(m)
    unreal.log(f"[TinyPlanet] built {m.get_path_name()}")


def build_terrain():
    """Vertex colour x two layers of world-space noise for ground detail."""
    m = new_material("M_Terrain")
    vc = expr(m, unreal.MaterialExpressionVertexColor, -900, 0)
    n1 = calm(m, noise(m, 0.004, 0.86, 1.12, -1200, 200), 0.65, -900, 200)
    n2 = calm(m, noise(m, 0.04, 0.92, 1.08, -1200, 400, 2), 1.0, -900, 400)
    mul1 = expr(m, unreal.MaterialExpressionMultiply, -600, 100)
    MEL.connect_material_expressions(vc, "", mul1, "A")
    MEL.connect_material_expressions(n1, "", mul1, "B")
    mul2 = expr(m, unreal.MaterialExpressionMultiply, -400, 200)
    MEL.connect_material_expressions(mul1, "", mul2, "A")
    MEL.connect_material_expressions(n2, "", mul2, "B")
    MEL.connect_material_property(mul2, "", MP.MP_BASE_COLOR)
    r = sparam(m, "Roughness", 0.85, -600, 400)
    MEL.connect_material_property(r, "", MP.MP_ROUGHNESS)
    s = sparam(m, "Specular", 0.35, -600, 500)
    MEL.connect_material_property(s, "", MP.MP_SPECULAR)
    # Interiors set this low: with no GI, it keeps the sky light from flooding rooms
    ao = sparam(m, "SkyOcclusion", 1.0, -600, 600)
    MEL.connect_material_property(ao, "", MP.MP_AMBIENT_OCCLUSION)
    finish(m)


def build_grass():
    """Vertex-coloured grass (blades are double-faced in the mesh); vertex alpha (0 at root, 1 at tip) drives wind sway."""
    m = new_material("M_Grass")
    # Single-faced blades shown from both sides, lit like leaves (light shines through them against the sun)
    m.set_editor_property("two_sided", True)
    m.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_TWO_SIDED_FOLIAGE)
    vc = expr(m, unreal.MaterialExpressionVertexColor, -1000, 0)
    n1 = calm(m, noise(m, 0.01, 0.8, 1.15, -1300, 150, 2), 0.6, -1000, 150)
    # Cartoon look: every blade takes the light the way the ground under it does (the normal points away from
    # the planet's centre), so a meadow shades as one soft sheet with shadows falling across it, not as a
    # thousand glinting slivers. The realistic look keeps each blade's own facing.
    m.set_editor_property("tangent_space_normal", False)
    gvn = expr(m, unreal.MaterialExpressionVertexNormalWS, -1000, -500)
    gts = expr(m, unreal.MaterialExpressionTwoSidedSign, -1000, -400)
    gown = expr(m, unreal.MaterialExpressionMultiply, -800, -450)
    MEL.connect_material_expressions(gvn, "", gown, "A")
    MEL.connect_material_expressions(gts, "", gown, "B")
    gwp = expr(m, unreal.MaterialExpressionWorldPosition, -1000, -300)
    gup = expr(m, unreal.MaterialExpressionNormalize, -800, -300)
    MEL.connect_material_expressions(gwp, "", gup, "")
    gmix = expr(m, unreal.MaterialExpressionLinearInterpolate, -600, -400)
    MEL.connect_material_expressions(gown, "", gmix, "A")
    MEL.connect_material_expressions(gup, "", gmix, "B")
    MEL.connect_material_expressions(by_style(m, 0.0, 0.9, -800, -200), "", gmix, "Alpha")
    gnorm = expr(m, unreal.MaterialExpressionNormalize, -450, -400)
    MEL.connect_material_expressions(gmix, "", gnorm, "")
    MEL.connect_material_property(gnorm, "", MP.MP_NORMAL)
    mul = expr(m, unreal.MaterialExpressionMultiply, -700, 50)
    MEL.connect_material_expressions(vc, "", mul, "A")
    MEL.connect_material_expressions(n1, "", mul, "B")
    sss = expr(m, unreal.MaterialExpressionMultiply, -500, 120)
    MEL.connect_material_expressions(mul, "", sss, "A")
    sss.set_editor_property("const_b", 0.55)
    MEL.connect_material_property(sss, "", MP.MP_SUBSURFACE_COLOR)
    r = sparam(m, "Roughness", 0.75, -700, 250)
    MEL.connect_material_property(r, "", MP.MP_ROUGHNESS)

    # Wind (see GRASS_WIND_CODE): blades lean downwind inside travelling gusts and sway around that, each at
    # its own rhythm; the bend grows with the square of the height along the blade
    t = expr(m, unreal.MaterialExpressionTime, -1600, 450)
    wp = expr(m, unreal.MaterialExpressionWorldPosition, -1600, 550)
    gpos = custom(m, GRASS_GUST_POS_CODE, "float3", [("P", wp, ""), ("T", t, "")], -1400, 500)
    gust = noise_at(m, gpos, GRASS_GUST_SCALE, -0.25, 1.25, -1200, 500, 2)
    uv = expr(m, unreal.MaterialExpressionTextureCoordinate, -1600, 700)
    rnd = expr(m, unreal.MaterialExpressionPerInstanceRandom, -1600, 800)
    wpo = custom(m, GRASS_WIND_CODE, "float3",
                 [("P", wp, ""), ("T", t, ""), ("Tip", vc, "A"), ("Uv", uv, ""), ("Rnd", rnd, ""), ("Gust", gust, "")], -900, 650)
    MEL.connect_material_property(wpo, "", MP.MP_WORLD_POSITION_OFFSET)
    # Cartoon look: a gust also lightens the leaf tips it bends, so wind crosses a meadow as patches of brighter green
    tint = custom(m, "return 1.0 + Toon * 0.18 * smoothstep(0.35, 0.85, Gust) * Tip * Tip;", "float",
                  [("Toon", by_style(m, 0.0, 1.0, -1200, 300), ""), ("Gust", gust, ""), ("Tip", vc, "A")], -450, 300)
    lit = expr(m, unreal.MaterialExpressionMultiply, -150, 100)
    MEL.connect_material_expressions(mul, "", lit, "A")
    MEL.connect_material_expressions(tint, "", lit, "B")
    MEL.connect_material_property(lit, "", MP.MP_BASE_COLOR)
    finish(m)


# The wind blows along the ground everywhere: the tangent-plane part of one fixed direction (it fades to a calm
# at the two spots where that direction stands straight up). Gusts are a noise field drifting with it.
GRASS_WIND_DIR = "normalize(float3(0.97, 0.10, 0.24))"
GRASS_GUST_SCALE = 0.0011          # gust patches roughly 9 m across
GRASS_GUST_POS_CODE = "return P - " + GRASS_WIND_DIR + " * T * 420.0;"   # gusts travel at ~4 m/s
GRASS_WIND_CODE = """
float3 Up = normalize(P);
float3 A = """ + GRASS_WIND_DIR + """;
float3 Flat = A - Up * dot(A, Up);
float Reach = length(Flat);
float3 W = Flat / max(Reach, 1e-4);
float3 S = cross(Up, W);
float Strength = lerp(0.3, 1.0, saturate(Reach * 1.5));
float H = max(Uv.y, 0.06);                      // blade height in metres (from the mesh)
float Ph = frac(Uv.x + Rnd * 7.31) * 6.2832;    // every blade and every tuft its own phase
float F = 2.0 / sqrt(H + 0.12);                 // short blades flick faster than long ones
float G = smoothstep(0.15, 0.95, Gust);
float Lean = 0.12 + 0.88 * G * G;               // a gentle steady lean, bent right over only inside a gust
float Sway = sin(T * F + Ph) * (0.16 + 0.3 * G) + sin(T * F * 2.37 + Ph * 1.9) * (0.05 + 0.08 * G);
float Cross = sin(T * F * 0.71 + Ph * 2.7) * (0.06 + 0.1 * G);
float Hc = H * 100.0;
float w = Tip * Tip;                            // stiff at the root, the tip does most of the moving
float Bend = (Lean * 0.36 + Sway * 0.2) * Strength * Hc * w;
float Lat = Cross * 0.2 * Strength * Hc * w;
float Drop = (Bend * Bend + Lat * Lat) / max(Hc, 5.0) * 0.5 * Tip;   // keeps the blade about the same length
return W * Bend + S * Lat - Up * Drop;
"""


def custom(m, code, out_type, inputs, x, y):
    """A Custom HLSL node: inputs = [(name, node, output pin)]."""
    c = expr(m, unreal.MaterialExpressionCustom, x, y)
    c.set_editor_property("output_type", {
        "float": unreal.CustomMaterialOutputType.CMOT_FLOAT1,
        "float3": unreal.CustomMaterialOutputType.CMOT_FLOAT3}[out_type])
    c.set_editor_property("code", code)
    ins = []
    for name, _, _ in inputs:
        ci = unreal.CustomInput()
        ci.set_editor_property("input_name", name)
        ins.append(ci)
    c.set_editor_property("inputs", ins)
    for name, node, pin in inputs:
        if not MEL.connect_material_expressions(node, pin, c, name):
            raise RuntimeError(f"{m.get_name()}: cannot wire {name}")
    return c


def wind_wpo(m, weight_expr, weight_output, speed, amp, flutter, x, y):
    """sin(time * speed + dot(worldpos, k)) * weight * amp, plus a faster small flutter."""
    t = expr(m, unreal.MaterialExpressionTime, x - 600, y)
    wp = expr(m, unreal.MaterialExpressionWorldPosition, x - 600, y + 200)
    total = None
    for i, (spd, k, a) in enumerate(((speed, (0.011, 0.009, 0.013), amp), (speed * 3.7, (0.05, 0.043, 0.061), flutter))):
        tm = expr(m, unreal.MaterialExpressionMultiply, x - 450, y + i * 300)
        MEL.connect_material_expressions(t, "", tm, "A")
        tm.set_editor_property("const_b", spd)
        kc = expr(m, unreal.MaterialExpressionConstant3Vector, x - 450, y + 100 + i * 300)
        kc.set_editor_property("constant", unreal.LinearColor(k[0], k[1], k[2], 0))
        dp = expr(m, unreal.MaterialExpressionDotProduct, x - 300, y + 100 + i * 300)
        MEL.connect_material_expressions(wp, "", dp, "A")
        MEL.connect_material_expressions(kc, "", dp, "B")
        add = expr(m, unreal.MaterialExpressionAdd, x - 200, y + i * 300)
        MEL.connect_material_expressions(tm, "", add, "A")
        MEL.connect_material_expressions(dp, "", add, "B")
        sn = expr(m, unreal.MaterialExpressionSine, x - 100, y + i * 300)
        MEL.connect_material_expressions(add, "", sn, "")
        ac = expr(m, unreal.MaterialExpressionConstant3Vector, x - 100, y + 100 + i * 300)
        ac.set_editor_property("constant", unreal.LinearColor(a[0], a[1], a[2], 0))
        mv = expr(m, unreal.MaterialExpressionMultiply, x, y + i * 300)
        MEL.connect_material_expressions(sn, "", mv, "A")
        MEL.connect_material_expressions(ac, "", mv, "B")
        if total is None:
            total = mv
        else:
            s2 = expr(m, unreal.MaterialExpressionAdd, x + 100, y + 150)
            MEL.connect_material_expressions(total, "", s2, "A")
            MEL.connect_material_expressions(mv, "", s2, "B")
            total = s2
    w = expr(m, unreal.MaterialExpressionMultiply, x + 200, y + 150)
    MEL.connect_material_expressions(total, "", w, "A")
    MEL.connect_material_expressions(weight_expr, weight_output, w, "B")
    MEL.connect_material_property(w, "", MP.MP_WORLD_POSITION_OFFSET)


def build_foliage():
    """Leaf cards: texture (alpha-masked sprigs, near white) x vertex colour (hue and fake canopy shading),
    two-sided foliage shading so sunlit leaves glow from behind; vertex alpha = how much the wind moves it."""
    m = new_material("M_Foliage")
    m.set_editor_property("blend_mode", unreal.BlendMode.BLEND_MASKED)
    m.set_editor_property("two_sided", True)
    m.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_TWO_SIDED_FOLIAGE)
    m.set_editor_property("opacity_mask_clip_value", 0.42)
    tex = expr(m, unreal.MaterialExpressionTextureSampleParameter2D, -1000, 0)
    tex.set_editor_property("parameter_name", "LeafTex")
    tex.set_editor_property("texture", unreal.load_asset("/Engine/EngineResources/WhiteSquareTexture"))
    vc = expr(m, unreal.MaterialExpressionVertexColor, -1000, 300)
    col = expr(m, unreal.MaterialExpressionMultiply, -700, 100)
    MEL.connect_material_expressions(tex, "RGB", col, "A")
    MEL.connect_material_expressions(vc, "", col, "B")
    MEL.connect_material_property(col, "", MP.MP_BASE_COLOR)
    sss = expr(m, unreal.MaterialExpressionMultiply, -500, 200)
    MEL.connect_material_expressions(col, "", sss, "A")
    sss.set_editor_property("const_b", 0.95)
    MEL.connect_material_property(sss, "", MP.MP_SUBSURFACE_COLOR)
    MEL.connect_material_property(tex, "A", MP.MP_OPACITY_MASK)
    # Ambient: a little self-glow the game sets by day. Leaf cards shadow each other heavily and there is no GI
    # to fill those shadows back in, so without it the inside of every crown goes near black.
    amb = expr(m, unreal.MaterialExpressionMultiply, -500, 320)
    MEL.connect_material_expressions(col, "", amb, "A")
    MEL.connect_material_expressions(sparam(m, "Ambient", 0.0, -700, 320), "", amb, "B")
    MEL.connect_material_property(amb, "", MP.MP_EMISSIVE_COLOR)
    MEL.connect_material_property(sparam(m, "Roughness", 0.62, -700, 400), "", MP.MP_ROUGHNESS)
    MEL.connect_material_property(sparam(m, "Specular", 0.4, -700, 500), "", MP.MP_SPECULAR)
    wind_wpo(m, vc, "A", 1.6, (7.0, 5.0, 2.5), (1.2, 1.2, 1.6), -300, 700)
    finish(m)


def local_pos(m, x, y, stretch=None):
    """Position in the mesh's own space (so procedural detail sticks to moving body parts), optionally stretched."""
    wp = expr(m, unreal.MaterialExpressionWorldPosition, x - 300, y)
    tp = expr(m, unreal.MaterialExpressionTransformPosition, x - 150, y)
    tp.set_editor_property("transform_source_type", unreal.MaterialPositionTransformSource.TRANSFORMPOSSOURCE_WORLD)
    tp.set_editor_property("transform_type", unreal.MaterialPositionTransformSource.TRANSFORMPOSSOURCE_LOCAL)
    MEL.connect_material_expressions(wp, "", tp, "")
    if not stretch:
        return tp
    k = expr(m, unreal.MaterialExpressionConstant3Vector, x - 150, y + 120)
    k.set_editor_property("constant", unreal.LinearColor(stretch[0], stretch[1], stretch[2], 0))
    mul = expr(m, unreal.MaterialExpressionMultiply, x, y)
    MEL.connect_material_expressions(tp, "", mul, "A")
    MEL.connect_material_expressions(k, "", mul, "B")
    return mul


def noise_at(m, pos, scale, lo, hi, x, y, levels=2):
    n = noise(m, scale, lo, hi, x, y, levels)
    MEL.connect_material_expressions(pos, "", n, "Position")
    return n


def bump_normal(m, height, strength, fade_cm, x, y):
    """Perturbs the surface normal by a procedural height field using screen-space derivatives (no UVs or
    textures needed). The bump fades out with distance so far-away surfaces don't shimmer."""
    m.set_editor_property("tangent_space_normal", False)
    c = expr(m, unreal.MaterialExpressionCustom, x, y)
    c.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3)
    c.set_editor_property("code",
        "float3 dpx = ddx(P); float3 dpy = ddy(P); float dhx = ddx(H); float dhy = ddy(H);\n"
        "float3 n = normalize(N); float3 r1 = cross(dpy, n); float3 r2 = cross(n, dpx);\n"
        "float det = dot(dpx, r1); float3 grad = sign(det) * (dhx * r1 + dhy * r2);\n"
        "return normalize(abs(det) * n - S * grad);")
    ins = []
    for name in ("H", "P", "N", "S"):
        ci = unreal.CustomInput()
        ci.set_editor_property("input_name", name)
        ins.append(ci)
    c.set_editor_property("inputs", ins)
    wp = expr(m, unreal.MaterialExpressionWorldPosition, x - 300, y + 100)
    vn = expr(m, unreal.MaterialExpressionVertexNormalWS, x - 300, y + 200)
    pd = expr(m, unreal.MaterialExpressionPixelDepth, x - 600, y + 300)
    dv = expr(m, unreal.MaterialExpressionDivide, x - 450, y + 300)
    MEL.connect_material_expressions(pd, "", dv, "A")
    dv.set_editor_property("const_b", fade_cm)
    om = expr(m, unreal.MaterialExpressionOneMinus, x - 350, y + 300)
    MEL.connect_material_expressions(dv, "", om, "")
    sat = expr(m, unreal.MaterialExpressionSaturate, x - 250, y + 300)
    MEL.connect_material_expressions(om, "", sat, "")
    st = expr(m, unreal.MaterialExpressionMultiply, x - 150, y + 300)
    MEL.connect_material_expressions(sat, "", st, "A")
    # the cartoon look sorts light into flat steps; grain in the normal would turn every step edge to speckle
    MEL.connect_material_expressions(by_style(m, strength, 0.0, x - 250, y + 450), "", st, "B")
    MEL.connect_material_expressions(height, "", c, "H")
    MEL.connect_material_expressions(wp, "", c, "P")
    MEL.connect_material_expressions(vn, "", c, "N")
    MEL.connect_material_expressions(st, "", c, "S")
    MEL.connect_material_property(c, "", MP.MP_NORMAL)


def build_ground():
    """The planet's surface and rocks: vertex colour x three scales of world-space noise (patches, clumps, grit),
    grit also roughens the surface normal up close, and the roughness varies with it."""
    m = new_material("M_Ground")
    vc = expr(m, unreal.MaterialExpressionVertexColor, -1100, 0)
    n1 = calm(m, noise(m, 0.004, 0.84, 1.12, -1400, 200), 0.35, -1100, 200)
    n2 = calm(m, noise(m, 0.035, 0.9, 1.08, -1400, 400, 2), 1.0, -1100, 400)
    grit = noise(m, 0.22, 0.0, 1.0, -1100, 600, 3)
    gshade = expr(m, unreal.MaterialExpressionLinearInterpolate, -900, 600)
    gshade.set_editor_property("const_a", 0.86)
    gshade.set_editor_property("const_b", 1.1)
    MEL.connect_material_expressions(grit, "", gshade, "Alpha")
    mul1 = expr(m, unreal.MaterialExpressionMultiply, -800, 100)
    MEL.connect_material_expressions(vc, "", mul1, "A")
    MEL.connect_material_expressions(n1, "", mul1, "B")
    mul2 = expr(m, unreal.MaterialExpressionMultiply, -650, 200)
    MEL.connect_material_expressions(mul1, "", mul2, "A")
    MEL.connect_material_expressions(n2, "", mul2, "B")
    mul3 = expr(m, unreal.MaterialExpressionMultiply, -500, 300)
    MEL.connect_material_expressions(mul2, "", mul3, "A")
    MEL.connect_material_expressions(calm(m, gshade, 1.0, -750, 600), "", mul3, "B")
    MEL.connect_material_property(mul3, "", MP.MP_BASE_COLOR)
    rough = expr(m, unreal.MaterialExpressionLinearInterpolate, -700, 500)
    rough.set_editor_property("const_a", 0.74)
    rough.set_editor_property("const_b", 0.95)
    MEL.connect_material_expressions(grit, "", rough, "Alpha")
    MEL.connect_material_property(rough, "", MP.MP_ROUGHNESS)
    MEL.connect_material_property(sparam(m, "Specular", 0.35, -600, 650), "", MP.MP_SPECULAR)
    MEL.connect_material_property(sparam(m, "SkyOcclusion", 1.0, -600, 750), "", MP.MP_AMBIENT_OCCLUSION)
    bump_normal(m, grit, 1.6, 3000.0, -300, 1000)
    finish(m)


def build_skin():
    """Skin: subsurface scattering (light bleeds red through the shadow edge), faint mottling, pores."""
    m = new_material("M_Skin")
    m.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_SUBSURFACE)
    c = vparam(m, "Color", (0.8, 0.54, 0.36, 1), -900, 0)
    lp = local_pos(m, -1300, 300)
    mottle = noise_at(m, lp, 0.35, 0.94, 1.05, -900, 150, 2)
    col = expr(m, unreal.MaterialExpressionMultiply, -600, 50)
    MEL.connect_material_expressions(c, "", col, "A")
    MEL.connect_material_expressions(mottle, "", col, "B")
    MEL.connect_material_property(col, "", MP.MP_BASE_COLOR)
    MEL.connect_material_property(vparam(m, "Subsurface", (0.8, 0.22, 0.12, 1), -600, 200), "", MP.MP_SUBSURFACE_COLOR)
    MEL.connect_material_property(sparam(m, "Scatter", 0.72, -600, 350), "", MP.MP_OPACITY)
    pores = noise_at(m, lp, 5.0, 0.0, 1.0, -900, 500, 2)
    rough = expr(m, unreal.MaterialExpressionLinearInterpolate, -600, 500)
    rough.set_editor_property("const_a", 0.46)
    rough.set_editor_property("const_b", 0.62)
    MEL.connect_material_expressions(pores, "", rough, "Alpha")
    MEL.connect_material_property(rough, "", MP.MP_ROUGHNESS)
    MEL.connect_material_property(sparam(m, "Specular", 0.4, -600, 650), "", MP.MP_SPECULAR)
    MEL.connect_material_property(vparam(m, "Emissive", (0, 0, 0, 1), -600, 750), "", MP.MP_EMISSIVE_COLOR)
    bump_normal(m, pores, 0.035, 500.0, -300, 900)
    finish(m)


def build_cloth():
    """Woven fabric: a fine grain in colour and in the surface, and a soft sheen at grazing angles."""
    m = new_material("M_Cloth")
    c = vparam(m, "Color", (0.5, 0.5, 0.5, 1), -1100, 0)
    lp = local_pos(m, -1500, 300)
    grain = noise_at(m, lp, 2.6, 0.0, 1.0, -1100, 200, 2)
    shade = expr(m, unreal.MaterialExpressionLinearInterpolate, -900, 150)
    shade.set_editor_property("const_a", 0.84)
    shade.set_editor_property("const_b", 1.08)
    MEL.connect_material_expressions(grain, "", shade, "Alpha")
    col = expr(m, unreal.MaterialExpressionMultiply, -700, 50)
    MEL.connect_material_expressions(c, "", col, "A")
    MEL.connect_material_expressions(shade, "", col, "B")
    # sheen: fibres catch the light near the silhouette
    fr = expr(m, unreal.MaterialExpressionFresnel, -900, 350)
    fr.set_editor_property("exponent", 3.5)
    fr.set_editor_property("base_reflect_fraction", 0.0)
    lift = expr(m, unreal.MaterialExpressionMultiply, -700, 250)
    MEL.connect_material_expressions(col, "", lift, "A")
    lift.set_editor_property("const_b", 1.9)
    liftb = expr(m, unreal.MaterialExpressionAdd, -600, 250)
    MEL.connect_material_expressions(lift, "", liftb, "A")
    liftb.set_editor_property("const_b", 0.025)
    sheen = expr(m, unreal.MaterialExpressionLinearInterpolate, -450, 100)
    MEL.connect_material_expressions(col, "", sheen, "A")
    MEL.connect_material_expressions(liftb, "", sheen, "B")
    MEL.connect_material_expressions(fr, "", sheen, "Alpha")
    MEL.connect_material_property(sheen, "", MP.MP_BASE_COLOR)
    MEL.connect_material_property(sparam(m, "Metallic", 0.0, -600, 450), "", MP.MP_METALLIC)
    MEL.connect_material_property(sparam(m, "Roughness", 0.85, -600, 550), "", MP.MP_ROUGHNESS)
    MEL.connect_material_property(sparam(m, "Specular", 0.3, -600, 650), "", MP.MP_SPECULAR)
    MEL.connect_material_property(vparam(m, "Emissive", (0, 0, 0, 1), -600, 750), "", MP.MP_EMISSIVE_COLOR)
    bump_normal(m, grain, 0.11, 450.0, -300, 950)
    finish(m)


def build_hair():
    """Hair: strands as fine streaks running down the head, in colour and gloss (the ridges are in the mesh;
    a normal bump here only made the highlights sparkle)."""
    m = new_material("M_Hair")
    c = vparam(m, "Color", (0.012, 0.011, 0.012, 1), -1100, 0)
    lp = local_pos(m, -1500, 300, (1.5, 1.5, 0.09))
    strands = noise_at(m, lp, 1.0, 0.0, 1.0, -1100, 200, 2)
    shade = expr(m, unreal.MaterialExpressionLinearInterpolate, -900, 150)
    shade.set_editor_property("const_a", 0.7)
    shade.set_editor_property("const_b", 1.45)
    MEL.connect_material_expressions(strands, "", shade, "Alpha")
    col = expr(m, unreal.MaterialExpressionMultiply, -700, 50)
    MEL.connect_material_expressions(c, "", col, "A")
    MEL.connect_material_expressions(shade, "", col, "B")
    MEL.connect_material_property(col, "", MP.MP_BASE_COLOR)
    rough = expr(m, unreal.MaterialExpressionLinearInterpolate, -700, 300)
    rough.set_editor_property("const_a", 0.45)
    rough.set_editor_property("const_b", 0.6)
    MEL.connect_material_expressions(strands, "", rough, "Alpha")
    MEL.connect_material_property(rough, "", MP.MP_ROUGHNESS)
    MEL.connect_material_property(sparam(m, "Specular", 0.3, -600, 450), "", MP.MP_SPECULAR)
    MEL.connect_material_property(sparam(m, "Metallic", 0.0, -600, 550), "", MP.MP_METALLIC)
    finish(m)


def build_lit():
    m = new_material("M_Lit")
    c = vparam(m, "Color", (0.8, 0.8, 0.8, 1), -600, 0)
    MEL.connect_material_property(c, "", MP.MP_BASE_COLOR)
    met = sparam(m, "Metallic", 0.0, -600, 150)
    MEL.connect_material_property(met, "", MP.MP_METALLIC)
    rough = sparam(m, "Roughness", 0.5, -600, 250)
    MEL.connect_material_property(rough, "", MP.MP_ROUGHNESS)
    em = vparam(m, "Emissive", (0, 0, 0, 1), -600, 350)
    MEL.connect_material_property(em, "", MP.MP_EMISSIVE_COLOR)
    finish(m)


def build_glass():
    """Translucent window glass (forward-shaded so it keeps sharp reflections)."""
    m = new_material("M_Glass")
    m.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    m.set_editor_property("translucency_lighting_mode", unreal.TranslucencyLightingMode.TLM_SURFACE)
    MEL.connect_material_property(vparam(m, "Color", (0.5, 0.65, 0.72, 1), -600, 0), "", MP.MP_BASE_COLOR)
    MEL.connect_material_property(sparam(m, "Metallic", 0.0, -600, 150), "", MP.MP_METALLIC)
    MEL.connect_material_property(sparam(m, "Roughness", 0.05, -600, 250), "", MP.MP_ROUGHNESS)
    MEL.connect_material_property(sparam(m, "Specular", 0.5, -600, 300), "", MP.MP_SPECULAR)
    MEL.connect_material_property(vparam(m, "Emissive", (0, 0, 0, 1), -600, 350), "", MP.MP_EMISSIVE_COLOR)
    MEL.connect_material_property(sparam(m, "Opacity", 0.18, -600, 500), "", MP.MP_OPACITY)
    finish(m)


def build_glow():
    m = new_material("M_Glow")
    m.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    c = vparam(m, "Color", (0.3, 0.9, 1.0, 1), -700, 0)
    i = sparam(m, "Intensity", 10.0, -700, 200)
    mul = expr(m, unreal.MaterialExpressionMultiply, -400, 100)
    MEL.connect_material_expressions(c, "", mul, "A")
    MEL.connect_material_expressions(i, "", mul, "B")
    MEL.connect_material_property(mul, "", MP.MP_EMISSIVE_COLOR)
    finish(m)


def build_space():
    """Additive, unlit glow for the night / space sky (nebulae, the galactic band, star sprites).

    The procedural mesh stores sqrt(colour) in 8-bit linear vertex colours (dark nebula tones would band
    otherwise); squaring here gets the colour back, Intensity fades it in at night and in space.
    """
    m = new_material("M_Space")
    m.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    m.set_editor_property("blend_mode", unreal.BlendMode.BLEND_ADDITIVE)
    m.set_editor_property("two_sided", True)
    for flag in ("use_translucency_vertex_fog", "apply_cloud_fogging"):
        try:
            m.set_editor_property(flag, False)
        except Exception as e:  # noqa
            unreal.log_warning(f"cannot set {flag}: {e}")
    vc = expr(m, unreal.MaterialExpressionVertexColor, -900, 0)
    sq = expr(m, unreal.MaterialExpressionMultiply, -650, 0)
    MEL.connect_material_expressions(vc, "", sq, "A")
    MEL.connect_material_expressions(vc, "", sq, "B")
    i = sparam(m, "Intensity", 1.0, -650, 200)
    mul = expr(m, unreal.MaterialExpressionMultiply, -400, 100)
    MEL.connect_material_expressions(sq, "", mul, "A")
    MEL.connect_material_expressions(i, "", mul, "B")
    MEL.connect_material_property(mul, "", MP.MP_EMISSIVE_COLOR)
    finish(m)


def build_skydome():
    """The sky on phones: the mobile renderer does not draw the SkyAtmosphere by itself, only on a mesh whose material
    is tagged IsSky and reads the atmosphere through the SkyAtmosphere nodes (a big dome round the world, spawned on
    mobile only). Desktop draws the atmosphere itself and never uses this."""
    m = new_material("M_SkyDome")
    m.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    m.set_editor_property("two_sided", True)
    m.set_editor_property("is_sky", True)
    lum = expr(m, unreal.MaterialExpressionSkyAtmosphereViewLuminance, -700, 0)
    disk = expr(m, unreal.MaterialExpressionSkyAtmosphereLightDiskLuminance, -700, 200)
    add = expr(m, unreal.MaterialExpressionAdd, -400, 100)
    MEL.connect_material_expressions(lum, "", add, "A")
    MEL.connect_material_expressions(disk, "", add, "B")
    # The sun's disk is ~150,000 (10 lux over its tiny solid angle). Phones keep the scene in half floats (max
    # ~65,000), so it overflows to infinity and bloom smears that into a blocky black hole round the sun.
    # 20,000 is still blinding white after exposure.
    cap = expr(m, unreal.MaterialExpressionMin, -200, 100)
    cap.set_editor_property("const_b", 20000.0)
    MEL.connect_material_expressions(add, "", cap, "A")
    MEL.connect_material_property(cap, "", MP.MP_EMISSIVE_COLOR)
    finish(m)


def build_water():
    """Translucent water.

    The ocean mesh's vertex colour describes the seabed underneath: R = shore mask, G = 0 shallow -> 1 deep.
    Colour, clarity and foam come from that, not from scene depth, so a swimmer's body just under the
    surface is seen through tinted water instead of being painted with pale shallow-water colour and foam.
    Scene depth (DepthFade) only thickens the water with distance below the surface.
    """
    m = new_material("M_Water")
    m.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    m.set_editor_property("translucency_lighting_mode", unreal.TranslucencyLightingMode.TLM_SURFACE_PER_PIXEL_LIGHTING)

    deep = vparam(m, "Color", (0.002, 0.018, 0.045, 1), -1200, -200)
    shallow = vparam(m, "ShallowColor", (0.015, 0.09, 0.1, 1), -1200, -50)
    foam_col = vparam(m, "FoamColor", (0.9, 0.93, 0.95, 1), -1200, 100)

    vc = expr(m, unreal.MaterialExpressionVertexColor, -1500, 150)
    shore = expr(m, unreal.MaterialExpressionComponentMask, -1350, 120)
    shore.set_editor_property("r", True)
    MEL.connect_material_expressions(vc, "", shore, "")
    deepm = expr(m, unreal.MaterialExpressionComponentMask, -1350, 200)
    deepm.set_editor_property("g", True)
    MEL.connect_material_expressions(vc, "", deepm, "")

    # thickness of water between the surface and whatever is behind it: 0 -> 1 over ~3 m
    depth = expr(m, unreal.MaterialExpressionDepthFade, -1200, 250)
    depth.set_editor_property("fade_distance_default", 300.0)
    # shoreline foam: only where the seabed itself is shallow (vertex R), broken up by noise
    contact = expr(m, unreal.MaterialExpressionDepthFade, -1200, 400)
    contact.set_editor_property("fade_distance_default", 35.0)
    inv = expr(m, unreal.MaterialExpressionOneMinus, -1000, 400)
    MEL.connect_material_expressions(contact, "", inv, "")
    fn = noise(m, 0.02, 0.55, 1.25, -1200, 550, 2)
    foam = expr(m, unreal.MaterialExpressionMultiply, -850, 450)
    MEL.connect_material_expressions(inv, "", foam, "A")
    MEL.connect_material_expressions(fn, "", foam, "B")
    foam_m = expr(m, unreal.MaterialExpressionMultiply, -775, 450)
    MEL.connect_material_expressions(foam, "", foam_m, "A")
    MEL.connect_material_expressions(shore, "", foam_m, "B")
    foam_s = expr(m, unreal.MaterialExpressionSaturate, -700, 450)
    MEL.connect_material_expressions(foam_m, "", foam_s, "")

    water = expr(m, unreal.MaterialExpressionLinearInterpolate, -850, -150)
    MEL.connect_material_expressions(shallow, "", water, "A")
    MEL.connect_material_expressions(deep, "", water, "B")
    MEL.connect_material_expressions(deepm, "", water, "Alpha")
    col = expr(m, unreal.MaterialExpressionLinearInterpolate, -550, 0)
    MEL.connect_material_expressions(water, "", col, "A")
    MEL.connect_material_expressions(foam_col, "", col, "B")
    MEL.connect_material_expressions(foam_s, "", col, "Alpha")
    MEL.connect_material_property(col, "", MP.MP_BASE_COLOR)

    # gentle swell: world-space triplanar normal from two drifting layers of the engine's water normal map
    # (the ocean is a sphere, so planar UVs would stretch; triplanar keeps the ripples even everywhere)
    m.set_editor_property("tangent_space_normal", False)
    tex = expr(m, unreal.MaterialExpressionTextureObject, -1500, 900)
    tex.set_editor_property("texture", unreal.load_asset(
        "/Engine/Functions/Engine_MaterialFunctions02/ExampleContent/Textures/water_n"))
    tex.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
    wpos = expr(m, unreal.MaterialExpressionWorldPosition, -1500, 1000)
    vnrm = expr(m, unreal.MaterialExpressionVertexNormalWS, -1500, 1100)
    tim = expr(m, unreal.MaterialExpressionTime, -1500, 1200)
    strength = sparam(m, "WaveStrength", 0.32, -1500, 1300)
    cust = expr(m, unreal.MaterialExpressionCustom, -1000, 1000)
    cust.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3)
    cust.set_editor_property("description", "TriplanarWaves")
    ins = []
    for nm in ("Tex", "P", "N", "T", "S"):
        ci = unreal.CustomInput()
        ci.set_editor_property("input_name", nm)
        ins.append(ci)
    cust.set_editor_property("inputs", ins)
    cust.set_editor_property("code", """
float3 n = normalize(N);
float3 w = pow(abs(n), 4.0); w /= (w.x + w.y + w.z);
float2 o1 = float2(T * 0.013, T * 0.009);
float2 o2 = float2(-T * 0.010, T * 0.012);
const float s1 = 1.0 / 1100.0, s2 = 1.0 / 430.0;
float2 uv[3] = { P.yz, P.xz, P.xy };
float2 d[3];
for (int i = 0; i < 3; ++i)
{
    d[i] = (Texture2DSample(Tex, TexSampler, uv[i] * s1 + o1).xy * 2.0 - 1.0) * 0.6
         + (Texture2DSample(Tex, TexSampler, uv[i] * s2 + o2).xy * 2.0 - 1.0) * 0.4;
}
float3 pert = float3(0, d[0].x, d[0].y) * w.x + float3(d[1].x, 0, d[1].y) * w.y + float3(d[2].x, d[2].y, 0) * w.z;
pert -= n * dot(pert, n);
return normalize(n + pert * S);
""")
    MEL.connect_material_expressions(tex, "", cust, "Tex")
    MEL.connect_material_expressions(wpos, "", cust, "P")
    MEL.connect_material_expressions(vnrm, "", cust, "N")
    MEL.connect_material_expressions(tim, "", cust, "T")
    MEL.connect_material_expressions(strength, "", cust, "S")
    MEL.connect_material_property(cust, "", MP.MP_NORMAL)

    # sky reflection: the atmosphere's own luminance in the mirrored direction, weighted by Fresnel,
    # plus a sun glint. Done explicitly because translucent surfaces get no usable sky specular here.
    camv = expr(m, unreal.MaterialExpressionCameraVectorWS, -1000, 1250)
    rcust = expr(m, unreal.MaterialExpressionCustom, -800, 1250)
    rcust.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3)
    rcust.set_editor_property("description", "ReflectDir")
    ins = []
    for nm in ("N", "V", "U"):
        ci = unreal.CustomInput()
        ci.set_editor_property("input_name", nm)
        ins.append(ci)
    rcust.set_editor_property("inputs", ins)
    rcust.set_editor_property("code", """
float3 R = reflect(-V, N);
float3 u = normalize(U);
float d = dot(R, u);
if (d < 0.03) R = normalize(R + u * (0.03 - d));
return R;
""")
    MEL.connect_material_expressions(cust, "", rcust, "N")
    MEL.connect_material_expressions(camv, "", rcust, "V")
    MEL.connect_material_expressions(vnrm, "", rcust, "U")
    skylum = expr(m, unreal.MaterialExpressionSkyAtmosphereViewLuminance, -600, 1250)
    MEL.connect_material_expressions(rcust, "", skylum, "WorldDirection")
    ldir = expr(m, unreal.MaterialExpressionSkyAtmosphereLightDirection, -600, 1350)
    lill = expr(m, unreal.MaterialExpressionSkyAtmosphereLightIlluminance, -600, 1450)
    glint = sparam(m, "GlintStrength", 1.0, -600, 1550)
    refl_amt = sparam(m, "ReflectionStrength", 1.0, -600, 1650)
    fcust = expr(m, unreal.MaterialExpressionCustom, -400, 1300)
    fcust.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3)
    fcust.set_editor_property("description", "SkyReflection")
    ins = []
    for nm in ("N", "V", "R", "Sky", "L", "Li", "G", "K"):
        ci = unreal.CustomInput()
        ci.set_editor_property("input_name", nm)
        ins.append(ci)
    fcust.set_editor_property("inputs", ins)
    fcust.set_editor_property("code", """
float NoV = saturate(dot(N, V));
float F = 0.02 + 0.98 * pow(1.0 - NoV, 5.0);
float g = pow(saturate(dot(R, normalize(L))), 900.0) * 140.0 * G;
return (Sky + Li * g) * F * K;
""")
    MEL.connect_material_expressions(cust, "", fcust, "N")
    MEL.connect_material_expressions(camv, "", fcust, "V")
    MEL.connect_material_expressions(rcust, "", fcust, "R")
    MEL.connect_material_expressions(skylum, "", fcust, "Sky")
    MEL.connect_material_expressions(ldir, "", fcust, "L")
    MEL.connect_material_expressions(lill, "", fcust, "Li")
    MEL.connect_material_expressions(glint, "", fcust, "G")
    MEL.connect_material_expressions(refl_amt, "", fcust, "K")
    MEL.connect_material_property(fcust, "", MP.MP_EMISSIVE_COLOR)

    rough = sparam(m, "Roughness", 0.05, -550, 150)
    MEL.connect_material_property(rough, "", MP.MP_ROUGHNESS)
    spec = sparam(m, "Specular", 0.25, -550, 230)
    MEL.connect_material_property(spec, "", MP.MP_SPECULAR)

    # opacity: clear over a shallow seabed, murkier over deep water even right under the surface,
    # thickening with distance below it; fresnel makes grazing views reflective; foam is opaque
    op_min = expr(m, unreal.MaterialExpressionLinearInterpolate, -1000, 650)
    op_min.set_editor_property("const_a", 0.25)
    op_min.set_editor_property("const_b", 0.6)
    MEL.connect_material_expressions(deepm, "", op_min, "Alpha")
    op_depth = expr(m, unreal.MaterialExpressionLinearInterpolate, -850, 650)
    op_depth.set_editor_property("const_b", 0.95)
    MEL.connect_material_expressions(op_min, "", op_depth, "A")
    MEL.connect_material_expressions(depth, "", op_depth, "Alpha")
    fres = expr(m, unreal.MaterialExpressionFresnel, -850, 800)
    fres.set_editor_property("exponent", 4.0)
    op_f = expr(m, unreal.MaterialExpressionMax, -650, 700)
    MEL.connect_material_expressions(op_depth, "", op_f, "A")
    MEL.connect_material_expressions(fres, "", op_f, "B")
    op = expr(m, unreal.MaterialExpressionMax, -450, 600)
    MEL.connect_material_expressions(op_f, "", op, "A")
    MEL.connect_material_expressions(foam_s, "", op, "B")
    MEL.connect_material_property(op, "", MP.MP_OPACITY)
    finish(m)


def build_board():
    """Writable / display surface: a texture (a render target at play time) as colour, optionally glowing."""
    m = new_material("M_Board")
    tex = expr(m, unreal.MaterialExpressionTextureSampleParameter2D, -900, 0)
    tex.set_editor_property("parameter_name", "Tex")
    tex.set_editor_property("texture", unreal.load_asset("/Engine/EngineResources/WhiteSquareTexture"))
    tex.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_COLOR)
    tint = vparam(m, "Tint", (1, 1, 1, 1), -900, 250)
    col = expr(m, unreal.MaterialExpressionMultiply, -600, 50)
    MEL.connect_material_expressions(tex, "RGB", col, "A")
    MEL.connect_material_expressions(tint, "", col, "B")
    MEL.connect_material_property(col, "", MP.MP_BASE_COLOR)
    glow = sparam(m, "EmissiveStrength", 0.0, -900, 400)
    em = expr(m, unreal.MaterialExpressionMultiply, -600, 250)
    MEL.connect_material_expressions(tex, "RGB", em, "A")
    MEL.connect_material_expressions(glow, "", em, "B")
    MEL.connect_material_property(em, "", MP.MP_EMISSIVE_COLOR)
    r = sparam(m, "Roughness", 0.55, -600, 400)
    MEL.connect_material_property(r, "", MP.MP_ROUGHNESS)
    sp = sparam(m, "Specular", 0.35, -600, 500)
    MEL.connect_material_property(sp, "", MP.MP_SPECULAR)
    ao = sparam(m, "SkyOcclusion", 1.0, -600, 600)
    MEL.connect_material_property(ao, "", MP.MP_AMBIENT_OCCLUSION)
    finish(m)


def build_map():
    level_path = "/Game/Maps/PlanetMap"
    les = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    if EAL.does_asset_exist(level_path):
        EAL.delete_asset(level_path)
    les.new_level(level_path)
    planet_cls = unreal.load_class(None, "/Script/TinyPlanet.PlanetWorld")
    eas.spawn_actor_from_class(planet_cls, unreal.Vector(0, 0, 0), unreal.Rotator(0, 0, 0))
    les.save_current_level()
    unreal.log(f"[TinyPlanet] built {level_path}")


# TP_ONLY=water (comma list) rebuilds just those steps, e.g. to refresh one material without touching the map.
# ------------------------------------------------------------------------------------------
# The explorer: a rigged human generated with Blender + MPFB (see Tools/Character/make_human.py)
# ------------------------------------------------------------------------------------------
CHAR_DIR = "/Game/Character"
_notes = []
CHAR_SRC = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "Tools", "Character", "out")


def _import_texture(filename, src_dir=None, prefix="T_"):
    src = os.path.join(src_dir or CHAR_SRC, "textures", filename)
    if not os.path.exists(src):
        return
    task = unreal.AssetImportTask()
    task.filename = src
    task.destination_path = CHAR_DIR
    task.destination_name = prefix + os.path.splitext(filename)[0].replace("MH_", "")
    task.replace_existing = True
    task.automated = True
    task.save = True
    AT.import_asset_tasks([task])


def _char_texture(key, srgb=True, normal=False, prefix="T_"):
    """A texture imported by build_explorer_import, with its colour space set."""
    tex = unreal.load_asset(f"{CHAR_DIR}/{prefix}{key}")
    if not tex:
        raise RuntimeError(f"missing {CHAR_DIR}/{prefix}{key}: run the explorer import step first")
    tex.set_editor_property("srgb", srgb)
    if normal:
        tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_NORMALMAP)
    EAL.save_loaded_asset(tex)
    return tex


def _char_material(name, tex, *, model=None, masked=False, two_sided=False, normal=None, ao=None, rough=0.6, spec=0.4,
                   tint=(1, 1, 1, 1), subsurface=None, emissive=0.0, scatter=0.7, alpha_gain=1.0, dither=True, ao_color=0.0, no_shadow=False):
    path = f"{CHAR_DIR}/{name}"
    if EAL.does_asset_exist(path):
        EAL.delete_asset(path)
    m = AT.create_asset(name, CHAR_DIR, unreal.Material, unreal.MaterialFactoryNew())
    if model:
        m.set_editor_property("shading_model", model)
    m.set_editor_property("two_sided", two_sided)
    t = expr(m, unreal.MaterialExpressionTextureSampleParameter2D, -900, 0)
    t.set_editor_property("parameter_name", "Tex")
    t.set_editor_property("texture", tex)
    c = vparam(m, "Tint", tint, -900, 250)
    col = expr(m, unreal.MaterialExpressionMultiply, -600, 100)
    MEL.connect_material_expressions(t, "RGB", col, "A")
    MEL.connect_material_expressions(c, "", col, "B")
    MEL.connect_material_property(col, "", MP.MP_BASE_COLOR)
    mask_src = None
    if masked:
        # hair cards, brows and lashes: dithered alpha that the temporal AA resolves into soft edges
        m.set_editor_property("blend_mode", unreal.BlendMode.BLEND_MASKED)
        m.set_editor_property("opacity_mask_clip_value", 0.5)
        gain = expr(m, unreal.MaterialExpressionMultiply, -750, 350)
        MEL.connect_material_expressions(t, "A", gain, "A")
        MEL.connect_material_expressions(sparam(m, "AlphaGain", alpha_gain, -900, 400), "", gain, "B")
        d = expr(m, unreal.MaterialExpressionMaterialFunctionCall, -600, 350)
        d.set_material_function(unreal.load_asset("/Engine/Functions/Engine_MaterialFunctions02/Utility/DitherTemporalAA"))
        if dither and MEL.connect_material_expressions(gain, "", d, "Alpha Threshold"):
            MEL.connect_material_property(d, "", MP.MP_OPACITY_MASK)
            mask_src = d
            _notes.append(name + ": dithered mask")
        else:
            MEL.connect_material_property(gain, "", MP.MP_OPACITY_MASK)
            mask_src = gain
            _notes.append(name + ": plain mask")
    if no_shadow:
        # drawn, but left out of the shadow pass: cartoon hair does not throw ragged shadows over the face, and the
        # drawn eyes, lying a hair above the skin, throw none onto it
        m.set_editor_property("blend_mode", unreal.BlendMode.BLEND_MASKED)
        sw = expr(m, unreal.MaterialExpressionCustom, -600, 350)      # (the ShadowPassSwitch node, which Python cannot create)
        sw.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT1)
        sw.set_editor_property("code", "return GetShadowReplaceState() ? 0.0 : 1.0;")
        sw.set_editor_property("inputs", [])
        if mask_src:
            both = expr(m, unreal.MaterialExpressionMultiply, -450, 350)
            MEL.connect_material_expressions(mask_src, "", both, "A")
            MEL.connect_material_expressions(sw, "", both, "B")
            sw = both
        MEL.connect_material_property(sw, "", MP.MP_OPACITY_MASK)
    if normal:
        n = expr(m, unreal.MaterialExpressionTextureSampleParameter2D, -900, 500)
        n.set_editor_property("parameter_name", "Normal")
        n.set_editor_property("texture", normal)
        n.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
        # the cartoon look wants broad planes of light on a face, not every pore and wrinkle
        flat = expr(m, unreal.MaterialExpressionConstant3Vector, -750, 620)
        flat.set_editor_property("constant", unreal.LinearColor(0, 0, 1, 0))
        nl = expr(m, unreal.MaterialExpressionLinearInterpolate, -600, 560)
        MEL.connect_material_expressions(n, "RGB", nl, "A")
        MEL.connect_material_expressions(flat, "", nl, "B")
        MEL.connect_material_expressions(by_style(m, 0.0, 0.75, -750, 700), "", nl, "Alpha")
        MEL.connect_material_property(nl, "", MP.MP_NORMAL)
    occ = sparam(m, "SkyOcclusion", 1.0, -900, 750)
    if ao:
        a = expr(m, unreal.MaterialExpressionTextureSampleParameter2D, -900, 850)
        a.set_editor_property("parameter_name", "AO")
        a.set_editor_property("texture", ao)
        am = expr(m, unreal.MaterialExpressionMultiply, -600, 800)
        MEL.connect_material_expressions(a, "R", am, "A")
        MEL.connect_material_expressions(occ, "", am, "B")
        MEL.connect_material_property(am, "", MP.MP_AMBIENT_OCCLUSION)
        if ao_color > 0:
            # also darken the colour in enclosed places: the sun never reaches a nostril, shadow map or not
            mix = expr(m, unreal.MaterialExpressionLinearInterpolate, -750, 950)
            mix.set_editor_property("const_a", 1.0 - ao_color)
            mix.set_editor_property("const_b", 1.0)
            MEL.connect_material_expressions(a, "R", mix, "Alpha")
            dark = expr(m, unreal.MaterialExpressionMultiply, -450, 100)
            MEL.connect_material_expressions(col, "", dark, "A")
            MEL.connect_material_expressions(mix, "", dark, "B")
            MEL.connect_material_property(dark, "", MP.MP_BASE_COLOR)
            col = dark
    else:
        MEL.connect_material_property(occ, "", MP.MP_AMBIENT_OCCLUSION)
    MEL.connect_material_property(sparam(m, "Roughness", rough, -600, 500), "", MP.MP_ROUGHNESS)
    MEL.connect_material_property(sparam(m, "Specular", spec, -600, 600), "", MP.MP_SPECULAR)
    if subsurface:
        sss = expr(m, unreal.MaterialExpressionMultiply, -400, 250)
        MEL.connect_material_expressions(col, "", sss, "A")
        MEL.connect_material_expressions(vparam(m, "Subsurface", subsurface, -600, 250), "", sss, "B")
        MEL.connect_material_property(sss, "", MP.MP_SUBSURFACE_COLOR)
        MEL.connect_material_property(sparam(m, "Scatter", scatter, -600, 700), "", MP.MP_OPACITY)
    # a little self-light the game sets (bounce stand-in by day, like the leaves)
    em = expr(m, unreal.MaterialExpressionMultiply, -400, 400)
    MEL.connect_material_expressions(col, "", em, "A")
    MEL.connect_material_expressions(sparam(m, "Ambient", emissive, -600, 420), "", em, "B")
    MEL.connect_material_property(em, "", MP.MP_EMISSIVE_COLOR)
    m.set_editor_property("used_with_skeletal_mesh", True)
    MEL.layout_material_expressions(m)
    MEL.recompile_material(m)
    EAL.save_loaded_asset(m)
    return m


def build_explorer_import(src_dir=None, mesh_name="SK_Explorer", prefix="T_", textures=None):
    """Imports Tools/Character/out (FBX + textures) into /Game/Character. The import finishes asynchronously, so the
    materials are a separate step: run TP_ONLY=explorer_import, then TP_ONLY=explorer."""
    src_dir = src_dir or CHAR_SRC
    fbx = os.path.join(src_dir, "explorer.fbx")
    if not os.path.exists(fbx):
        unreal.log_warning(f"[TinyPlanet] no {fbx}; run make_human.py in Blender first")
        return
    for f in textures or ("MH_Skin_body_diffuse.png", "MH_Skin_body_ao.png", "MH_Eyes_diffuse.png", "MH_Eyebrows_diffuse.png", "MH_Eyelashes_diffuse.png", "MH_Hair_diffuse.png",
                          "MH_Teeth_diffuse.png", "MH_Tongue_diffuse.png", "MH_Clothes_diffuse.png", "MH_Clothes_normal.png", "MH_Clothes_ao.png",
                          "MH_Clothes_shoes_diffuse.png", "MH_Clothes_shoes_normal.png"):
        _import_texture(f, src_dir, prefix)
    for old in (mesh_name, mesh_name + "_Skeleton", mesh_name + "_PhysicsAsset"):
        if EAL.does_asset_exist(f"{CHAR_DIR}/{old}"):
            EAL.delete_asset(f"{CHAR_DIR}/{old}")
    # (the legacy FBX importer needs Slate and asserts in a commandlet; Interchange, the default, does not)
    ui = unreal.FbxImportUI()
    ui.set_editor_property("import_mesh", True)
    ui.set_editor_property("import_as_skeletal", True)
    ui.set_editor_property("mesh_type_to_import", unreal.FBXImportType.FBXIT_SKELETAL_MESH)
    ui.set_editor_property("import_materials", False)
    ui.set_editor_property("import_textures", False)
    ui.set_editor_property("import_animations", False)
    ui.set_editor_property("create_physics_asset", False)
    sk = ui.get_editor_property("skeletal_mesh_import_data")
    sk.set_editor_property("import_morph_targets", False)
    sk.set_editor_property("normal_import_method", unreal.FBXNormalImportMethod.FBXNIM_IMPORT_NORMALS)
    sk.set_editor_property("convert_scene", True)
    sk.set_editor_property("convert_scene_unit", True)
    task = unreal.AssetImportTask()
    task.filename = fbx
    task.destination_path = CHAR_DIR
    task.destination_name = mesh_name
    task.replace_existing = True
    task.automated = True
    task.save = True
    task.options = ui
    AT.import_asset_tasks([task])
    unreal.log(f"[TinyPlanet] {mesh_name} import queued")


def build_explorer_toon_import():
    """The cartoon version of the explorer (make_human.py with TP_STYLE=toon -> Tools/Character/out_toon)."""
    build_explorer_import(CHAR_SRC + "_toon", "SK_ExplorerToon", "T_Tn_",
                          ("MH_Skin_body_diffuse.png", "MH_Face_diffuse.png", "MH_Clothes_diffuse.png", "MH_Clothes_shoes_diffuse.png"))


def build_explorer():
    """Materials for /Game/Character/SK_Explorer, assigned to its slots by name."""
    mesh = unreal.load_asset(f"{CHAR_DIR}/SK_Explorer")
    if not mesh:
        unreal.log_warning("[TinyPlanet] no SK_Explorer; run TP_ONLY=explorer_import first")
        return
    SM = unreal.MaterialShadingModel
    mats = {
        "Skin": _char_material("M_ExSkin", _char_texture("Skin_body_diffuse"), model=SM.MSM_SUBSURFACE, rough=0.52, spec=0.32,
                              ao=_char_texture("Skin_body_ao", srgb=False), ao_color=0.85,
                              tint=(0.71, 0.74, 0.79, 1), subsurface=(0.3, 0.1, 0.07, 1), scatter=0.45),
        "Eyes": _char_material("M_ExEyes", _char_texture("Eyes_diffuse"), rough=0.18, spec=0.5, masked=True, dither=False),  # the cornea shell is transparent in the texture
        "Eyebrows": _char_material("M_ExBrows", _char_texture("Eyebrows_diffuse"), masked=True, two_sided=True, rough=0.6, tint=(0.05, 0.04, 0.035, 1), alpha_gain=2.2),
        "Eyelashes": _char_material("M_ExLashes", _char_texture("Eyelashes_diffuse"), masked=True, two_sided=True, rough=0.6, tint=(0.03, 0.03, 0.03, 1)),
        "Hair": _char_material("M_ExHair", _char_texture("Hair_diffuse"), masked=True, two_sided=True, rough=0.58, spec=0.16, alpha_gain=1.3),
        "Teeth": _char_material("M_ExTeeth", _char_texture("Teeth_diffuse"), rough=0.3, spec=0.5),
        "Tongue": _char_material("M_ExTongue", _char_texture("Tongue_diffuse"), rough=0.4),
        "Clothes": _char_material("M_ExClothes", _char_texture("Clothes_diffuse"), normal=_char_texture("Clothes_normal", srgb=False, normal=True),
                                  ao=_char_texture("Clothes_ao", srgb=False), rough=0.72, spec=0.35),
        "Clothes_shoes": _char_material("M_ExShoes", _char_texture("Clothes_shoes_diffuse"),
                                        normal=_char_texture("Clothes_shoes_normal", srgb=False, normal=True), rough=0.45, spec=0.4),
    }
    _assign_slots(mesh, mats)


def _assign_slots(mesh, mats, report_file="/tmp/explorer_import.txt"):
    slots, report = [], []
    for sm in mesh.get_editor_property("materials"):
        slot = str(sm.get_editor_property("material_slot_name"))
        key = slot.replace("MH_", "")
        if key.startswith("Skin"):
            key = "Skin"
        s2 = unreal.SkeletalMaterial()   # (the array hands out copies: build a new one)
        s2.set_editor_property("material_slot_name", sm.get_editor_property("material_slot_name"))
        s2.set_editor_property("material_interface", mats.get(key, sm.get_editor_property("material_interface")))
        slots.append(s2)
        report.append(f"{slot}->{key if key in mats else '?'}")
    mesh.set_editor_property("materials", slots)
    EAL.save_loaded_asset(mesh)
    with open(report_file, "w") as f:
        f.write("slots: " + ", ".join(report) + "\n")
        f.write("notes: " + ", ".join(_notes) + "\n")
        f.write("textures: " + ", ".join(t.get_name() for t in MEL.get_used_textures(mats["Skin"])) + "\n")
    unreal.log(f"[TinyPlanet] {mesh.get_name()} materials: {report}")


def build_explorer_toon():
    """Materials for the cartoon explorer: flat colours, no pores, folds or skin scattering; the cel shading and the
    ink lines of M_Toon do the rest."""
    mesh = unreal.load_asset(f"{CHAR_DIR}/SK_ExplorerToon")
    if not mesh:
        unreal.log_warning("[TinyPlanet] no SK_ExplorerToon; run TP_ONLY=explorer_toon_import first")
        return
    for old in ("M_TnEyes", "M_TnBrows", "M_TnLashes", "M_TnTeeth", "M_TnTongue", "T_Tn_Eyes_diffuse", "T_Tn_Eyebrows_diffuse",
                "T_Tn_Eyelashes_diffuse", "T_Tn_Teeth_diffuse", "T_Tn_Tongue_diffuse"):      # (from the first cartoon head, which had modelled eyes)
        if EAL.does_asset_exist(f"{CHAR_DIR}/{old}"):
            EAL.delete_asset(f"{CHAR_DIR}/{old}")
    tx = lambda key: _char_texture(key, prefix="T_Tn_")
    white = unreal.load_asset("/Engine/EngineResources/WhiteSquareTexture")
    mats = {
        # (subsurface also marks the pixels as skin for M_Toon, which keeps their shadows warm)
        "Skin": _char_material("M_TnSkin", tx("Skin_body_diffuse"), model=unreal.MaterialShadingModel.MSM_SUBSURFACE, rough=0.9, spec=0.05,
                               subsurface=(0.2, 0.07, 0.05, 1), scatter=0.3),
        # the drawn face (eyes, brows, mouth): patches lying on the skin, cut out by the sheet's alpha
        # (subsurface for the same reason as the skin: M_Toon then shades the eyes with the face, not as grey objects)
        "Face": _char_material("M_TnFace", tx("Face_diffuse"), model=unreal.MaterialShadingModel.MSM_SUBSURFACE, masked=True, dither=False,
                               rough=0.6, spec=0.1, no_shadow=True, subsurface=(0, 0, 0, 1), scatter=1.0),   # (left unconnected the subsurface colour is white)
        "Hair": _char_material("M_TnHair", white, two_sided=True, rough=0.7, spec=0.12, tint=(0.04, 0.05, 0.11, 1), no_shadow=True),
        "Clothes": _char_material("M_TnClothes", tx("Clothes_diffuse"), rough=0.88, spec=0.08),
        "Clothes_shoes": _char_material("M_TnShoes", tx("Clothes_shoes_diffuse"), rough=0.7, spec=0.15),
    }
    _assign_slots(mesh, mats, "/tmp/explorer_toon_import.txt")


# ------------------------------------------------------------------------------------------
# Sound effects: WAVs synthesized by Tools/Sounds/make_sounds.py (run that first), imported as /Game/Audio/S_<Name>
# ------------------------------------------------------------------------------------------
AUDIO_DIR = "/Game/Audio"
AUDIO_SRC = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "Tools", "Sounds", "wav")


def build_sounds_import():
    src = os.path.abspath(AUDIO_SRC)
    if not os.path.isdir(src):
        raise RuntimeError(f"no sounds in {src}: run python3 -I Tools/Sounds/make_sounds.py first")
    with open(os.path.join(src, "loops.txt")) as f:
        loops = {l.strip() for l in f if l.strip()}
    names = sorted(os.path.splitext(n)[0] for n in os.listdir(src) if n.endswith(".wav"))
    # TP_SOUNDS=Wind,Waves re-imports just those (the rest stay as they are)
    pick = [x.strip() for x in os.environ.get("TP_SOUNDS", "").split(",") if x.strip()]
    if pick:
        names = [n for n in names if n in pick]
    tasks = []
    for name in names:
        task = unreal.AssetImportTask()
        task.filename = os.path.join(src, name + ".wav")
        task.destination_path = AUDIO_DIR
        task.destination_name = "S_" + name
        task.replace_existing = True
        task.automated = True
        task.save = True
        tasks.append(task)
    AT.import_asset_tasks(tasks)
    for name in names:
        w = unreal.load_asset(f"{AUDIO_DIR}/S_{name}")
        if not w:
            raise RuntimeError(f"import failed: {name}")
        w.set_editor_property("looping", name in loops)
        EAL.save_loaded_asset(w)
    unreal.log(f"[TinyPlanet] imported {len(names)} sounds ({len(loops)} loops) into {AUDIO_DIR}")


_steps = {"style": build_style, "toon": build_toon, "terrain": build_terrain, "ground": build_ground, "grass": build_grass, "foliage": build_foliage, "skin": build_skin, "cloth": build_cloth, "hair": build_hair, "lit": build_lit, "glass": build_glass,
          "glow": build_glow, "space": build_space, "skydome": build_skydome, "water": build_water, "board": build_board, "explorer_import": build_explorer_import, "explorer": build_explorer,
          "explorer_toon_import": build_explorer_toon_import, "explorer_toon": build_explorer_toon, "map": build_map, "sounds_import": build_sounds_import}
_only = [x.strip() for x in os.environ.get("TP_ONLY", "").split(",") if x.strip()]
for _name, _fn in _steps.items():
    if (not _only and not _name.endswith("_import")) or _name in _only:
        _fn()
unreal.log("[TinyPlanet] setup complete")
