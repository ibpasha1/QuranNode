#!/usr/bin/env python
"""Product renders of the QuranNode mainboard case. numpy + Pillow software renderer:
orthographic z-buffer, shadow map, depth-based ambient occlusion, a real UI frame on
the screen. Reads the assembled meshes build_case.py leaves in build/.

Run with FreeCAD's Python (it ships numpy + Pillow):
    /Applications/FreeCAD.app/Contents/Resources/bin/python render.py [hero back exploded ports]
"""
import os, sys, math
import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import mb_params as P

SS = 2                                    # supersampling

def srgb(h):
    c = np.array([int(h[i:i+2], 16) for i in (1, 3, 5)]) / 255.0
    return c ** 2.2                       # to linear

# name -> (albedo, specular strength, shininess)
MAT = {
    "tray":    (srgb("#0E5446"), 0.10, 24),      # deep green
    "lid":     (srgb("#E8DEC6"), 0.10, 24),      # warm ivory
    "navcap":  (srgb("#C39A3F"), 0.35, 40),      # brass
    "glass":   (srgb("#07090A"), 0.90, 220),
    "lcd_pcb": (srgb("#7A1A1A"), 0.10, 20),
    "pcb":     (srgb("#14532D"), 0.25, 60),
    "metal":   (srgb("#B9BDC2"), 0.60, 70),
    "dark":    (srgb("#1B1C1F"), 0.20, 30),
    "white":   (srgb("#E9E7DF"), 0.10, 20),
    "battery": (srgb("#8E9299"), 0.45, 50),
    "speaker": (srgb("#2A2B2E"), 0.30, 40),
    "screws":  (srgb("#2B2C30"), 0.55, 80),      # black oxide
}
NAMES = list(MAT)
GROUND = srgb("#DCD8CF")
BG_TOP, BG_BOT = srgb("#F2EFE9"), srgb("#D6D1C7")

def load_stl(name):
    dt = np.dtype([("n", "<f4", 3), ("v", "<f4", (3, 3)), ("a", "<u2")])
    return np.fromfile(os.path.join(HERE, "build", name + ".stl"), dtype=dt, offset=84)["v"].astype(np.float64)

def norm(v): return v / np.linalg.norm(v)

def basis(fwd, up_hint=(0, 0, 1)):
    fwd = norm(np.array(fwd, float))
    right = norm(np.cross(fwd, np.array(up_hint, float)))
    up = np.cross(right, fwd)
    return right, up, fwd

def raster(sx, sy, sz, W, H):
    """sx, sy, sz: (N,3) screen coords/depth per triangle. Returns depth + triangle id."""
    zbuf = np.full((H, W), np.inf)
    ibuf = np.full((H, W), -1, np.int32)
    x0 = np.clip(np.floor(sx.min(1)).astype(int), 0, W-1); x1 = np.clip(np.ceil(sx.max(1)).astype(int), 0, W-1)
    y0 = np.clip(np.floor(sy.min(1)).astype(int), 0, H-1); y1 = np.clip(np.ceil(sy.max(1)).astype(int), 0, H-1)
    area = (sx[:, 1]-sx[:, 0])*(sy[:, 2]-sy[:, 0]) - (sx[:, 2]-sx[:, 0])*(sy[:, 1]-sy[:, 0])
    for i in np.nonzero(np.abs(area) > 1e-9)[0]:
        xs = np.arange(x0[i], x1[i]+1) + 0.5
        ys = (np.arange(y0[i], y1[i]+1) + 0.5)[:, None]
        ax, ay, bx, by, cx, cy = sx[i, 0], sy[i, 0], sx[i, 1], sy[i, 1], sx[i, 2], sy[i, 2]
        w0 = ((bx-xs)*(cy-ys) - (cx-xs)*(by-ys)) / area[i]
        w1 = ((cx-xs)*(ay-ys) - (ax-xs)*(cy-ys)) / area[i]
        w2 = 1.0 - w0 - w1
        m = (w0 >= -1e-6) & (w1 >= -1e-6) & (w2 >= -1e-6)
        if not m.any(): continue
        z = w0*sz[i, 0] + w1*sz[i, 1] + w2*sz[i, 2]
        zs = zbuf[y0[i]:y1[i]+1, x0[i]:x1[i]+1]
        m &= z < zs
        zs[m] = z[m]
        ibuf[y0[i]:y1[i]+1, x0[i]:x1[i]+1][m] = i
    return zbuf, ibuf

def blur(a, r):
    """~gaussian: three box passes per axis (cumsum), edges clamped"""
    k = max(1, int(round(r * 0.9)))
    for ax in (0, 1):
        for _ in range(3):
            pad = [(0, 0), (0, 0)]; pad[ax] = (k + 1, k)
            c = np.cumsum(np.pad(a, pad, mode="edge"), axis=ax)
            n = a.shape[ax]
            a = (np.take(c, np.arange(2*k + 1, 2*k + 1 + n), axis=ax) - np.take(c, np.arange(0, n), axis=ax)) / (2*k + 1)
    return a

def rot_y180(v, cx, zsum):
    """turn the part face-down about its long axis"""
    o = v.copy(); o[..., 0] = 2*cx - v[..., 0]; o[..., 2] = zsum - v[..., 2]
    return o

def render(out, parts, cam_dir, size, span, centre, flip=False, light=(-0.55, -0.35, 0.76)):
    """parts: list of (name, z_offset). cam_dir: unit vector from scene toward the camera."""
    W, H = size[0]*SS, size[1]*SS
    tris, mats = [], []
    for name, dz in parts:
        v = load_stl(name)
        if flip: v = rot_y180(v, P.IW/2, P.TOTAL + P.NAV_PROUD)
        v[..., 2] += dz
        tris.append(v); mats.append(np.full(len(v), NAMES.index(name)))
    tris = np.concatenate(tris); mats = np.concatenate(mats)
    fn = np.cross(tris[:, 1]-tris[:, 0], tris[:, 2]-tris[:, 0])
    fn /= np.maximum(np.linalg.norm(fn, axis=1, keepdims=True), 1e-12)

    right, up, fwd = basis(-np.array(cam_dir, float))
    scale = W / span
    c = np.array(centre, float)
    def project(p):
        d = p - c
        return (d @ right)*scale + W/2, H/2 - (d @ up)*scale, d @ fwd
    front = (fn @ fwd) < 0
    sx, sy, sz = project(tris[front])
    zbuf, ibuf = raster(sx, sy, sz, W, H)
    fidx = np.nonzero(front)[0]
    hit = ibuf >= 0
    tid = np.where(hit, fidx[np.clip(ibuf, 0, None)], 0)

    # world position of every pixel (objects, else the ground plane z=0)
    px = (np.arange(W) + 0.5 - W/2) / scale
    py = (H/2 - (np.arange(H) + 0.5)) / scale
    base = c + px[None, :, None]*right + py[:, None, None]*up
    tg = -base[..., 2] / fwd[2]
    depth = np.where(hit, zbuf, tg)
    pos = base + depth[..., None]*fwd
    N = np.where(hit[..., None], fn[tid], np.array([0, 0, 1.0]))
    mid = np.where(hit, mats[tid], -1)

    # shadow map
    L = norm(np.array(light, float))
    lr, lu, lf = basis(-L)
    SM = 2048
    lo = np.array([(tris @ lr).min(), (tris @ lu).min()]); hi = np.array([(tris @ lr).max(), (tris @ lu).max()])
    ls = (SM - 8) / max(hi - lo)
    def lproj(p):
        return (p @ lr - lo[0])*ls + 4, (p @ lu - lo[1])*ls + 4, p @ lf
    zl, _ = raster(*lproj(tris), SM, SM)
    u, v, d = lproj(pos)
    lit = np.zeros((H, W))
    rng = np.random.default_rng(1)
    taps = 24
    for k in range(taps):
        a, r = 2.399963*k, 5.0*math.sqrt((k + 0.5)/taps)
        uu = np.clip((u + r*math.cos(a)).astype(int), 0, SM-1); vv = np.clip((v + r*math.sin(a)).astype(int), 0, SM-1)
        lit += (d <= zl[vv, uu] + 0.12)
    lit = blur(lit / taps, 1.2*SS)

    # ambient occlusion from the depth buffer (crevices sit behind their neighbourhood)
    ao = np.ones((H, W))
    for r, k, rng_mm in ((3*SS, 0.55, 2.5), (10*SS, 0.22, 7.0), (28*SS, 0.10, 16.0)):
        dd = np.clip(depth - blur(depth, r), 0, None)
        ao -= np.clip(dd * k * np.exp(-(dd/rng_mm)**2), 0, 0.5)      # range check: no halo across big depth steps
    ao = np.clip(ao, 0.25, 1)
    dd = np.clip(depth - blur(depth, 3*SS), 0, None)                   # table: contact shadow only
    ao = np.where(hit, ao, 1 - np.clip(dd*0.55*np.exp(-(dd/2.5)**2), 0, 0.5))

    # shading
    alb = np.zeros((H, W, 3)); spec_k = np.zeros((H, W)); shin = np.ones((H, W))
    for i, n in enumerate(NAMES):
        m = mid == i
        alb[m] = MAT[n][0]; spec_k[m] = MAT[n][1]; shin[m] = MAT[n][2]
    g = ~hit
    alb[g] = GROUND
    ndl = np.clip(N @ L, 0, 1)
    fill = np.clip(N @ norm(np.array([0.7, 0.2, 0.5])), 0, 1)
    hemi = 0.5 + 0.5*N[..., 2]
    Vv = -fwd
    Hh = norm(L + Vv)
    spec = np.clip(N @ Hh, 0, 1) ** shin * spec_k
    amb = (0.34 + 0.22*hemi) * ao
    col = alb * (amb + 0.95*ndl*lit + 0.16*fill*ao)[..., None] + (spec*lit)[..., None]
    rim = (1 - np.clip(N @ Vv, 0, 1)) ** 3
    col += (0.06*rim*hit)[..., None]

    # the screen: a real UI frame, lit, with a soft glare
    gm = (mid == NAMES.index("glass")) & (np.abs(N @ ((-1 if flip else 1)*np.array([0, 0, 1.0]))) > 0.9)
    if gm.any():
        scr = (np.asarray(Image.open(os.path.join(HERE, "screen.png")).convert("RGB"), float) / 255) ** 2.2
        lx = (pos[..., 0] - (P.SCR_CX - P.SCR_ACT_W/2)) / P.SCR_ACT_W
        ly = ((P.SCR_CY + P.SCR_ACT_H/2) - pos[..., 1]) / P.SCR_ACT_H
        ins = gm & (lx >= 0) & (lx < 1) & (ly >= 0) & (ly < 1)
        tx = np.clip((lx*scr.shape[1]).astype(int), 0, scr.shape[1]-1)
        ty = np.clip((ly*scr.shape[0]).astype(int), 0, scr.shape[0]-1)
        col[ins] = scr[ty[ins], tx[ins]]*1.05 + 0.012
        band = np.exp(-(((lx - 0.05) + (ly - 0.05)*0.55) / 0.12) ** 2)
        col[gm] += (0.022*band[gm])[:, None]

    # background: ground fades into a soft backdrop
    gy = np.linspace(0, 1, H)[:, None, None]
    bgc = BG_TOP*(1-gy) + BG_BOT*gy
    ground = bgc * (0.80 + 0.20*lit)[..., None] * (0.55 + 0.45*ao)[..., None]
    col = np.where(g[..., None], ground, col)

    col = np.clip(col, 0, None)
    col = col / (1 + 0.18*col)                                         # gentle shoulder
    img = (np.clip(col, 0, 1) ** (1/2.2) * 255 + 0.5).astype(np.uint8)
    im = Image.fromarray(img).resize(size, Image.LANCZOS)
    im.save(os.path.join(HERE, out), optimize=True)
    print("wrote", out, im.size, "tris", len(tris))

def cam(az, el):
    """camera sits az degrees round from the bottom edge (toward +X), el above the table"""
    a, e = math.radians(az), math.radians(el)
    return (math.sin(a)*math.cos(e), -math.cos(a)*math.cos(e), math.sin(e))

CX, CY = P.IW/2, P.IH/2
CASE = [("tray", 0), ("lid", 0), ("navcap", 0), ("glass", 0), ("lcd_pcb", 0), ("pcb", 0), ("metal", 0), ("dark", 0)]
if P.SCREWS: CASE.append(("screws", 0))
VIEWS = {
    "hero": lambda: render("render_front.png", CASE, cam(20, 54), (1400, 1800), 172, (CX, CY-2, 10)),
    "back": lambda: render("render_back.png", CASE, cam(-20, 54), (1400, 1800), 172, (CX, CY-2, 10), flip=True),
    "exploded": lambda: render("render_exploded.png",
        [("tray", 0), ("battery", 30), ("speaker", 30), ("pcb", 62), ("metal", 62), ("dark", 62), ("white", 62),
         ("lcd_pcb", 84), ("glass", 84), ("lid", 112), ("navcap", 128)],
        cam(34, 27), (1500, 2100), 250, (CX, CY-6, 72)),
    "top": lambda: render("render_top.png", CASE, cam(180-22, 20), (1600, 900), 92, (CX, P.IH+2, 11)),
    "ports": lambda: render("render_ports.png", CASE, cam(18, 20), (1600, 900), 92, (CX, -2, 11)),
}

if __name__ == "__main__":
    for v in (sys.argv[1:] or list(VIEWS)):
        VIEWS[v]()
