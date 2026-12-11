"""Which triangles of game/dump_frame.txt (TS2_DUMP_FRAME) cover a point of the game's 640x480 screen, and what
they should show there: python tools/pixel_owner.py game/shots/<frame>.bmp x,y [x,y ...]"""
import os, sys
from PIL import Image
shot = sys.argv[1]
draws = []; cur = None
for l in open("game/dump_frame.txt"):
    if l.startswith("draw"):
        cur = {"h": l.strip(), "v": [], "i": [], "tex": l.split()[2], "clip": "clip" in l}; draws.append(cur)
    elif l.startswith("v "):
        p = l.split()
        d = dict(x=float(p[1]), y=float(p[2]), z=float(p[3]), w=float(p[4]), c=tuple(map(float, p[6:10])),
                 u=float(p[11]), v=float(p[12]), fog=float(p[14]))
        if "p" in p:
            k = p.index("p"); d.update(sx=float(p[k+1]), sy=float(p[k+2]), sz=float(p[k+3]), rhw=float(p[k+4]))
        elif not cur["clip"]:
            d.update(sx=d["x"], sy=d["y"], sz=d["z"], rhw=d["w"] if d["w"] > 0 else 1)
        cur["v"].append(d)
    elif l[0].isdigit():
        cur["i"] += [int(t) for t in l.split()]
texs = {}
def tex(n):
    if n not in texs:
        f = "game/tex_%s.ppm" % n
        texs[n] = Image.open(f) if os.path.exists(f) else None
    return texs[n]
def bary(p, a, b, c):
    d = (b[1]-c[1])*(a[0]-c[0]) + (c[0]-b[0])*(a[1]-c[1])
    if abs(d) < 1e-9: return None
    l1 = ((b[1]-c[1])*(p[0]-c[0]) + (c[0]-b[0])*(p[1]-c[1])) / d
    l2 = ((c[1]-a[1])*(p[0]-c[0]) + (a[0]-c[0])*(p[1]-c[1])) / d
    l3 = 1 - l1 - l2
    return (l1, l2, l3) if min(l1, l2, l3) >= 0 else None
im = Image.open(shot).convert("RGB")
for arg in sys.argv[2:]:
    pt = tuple(map(float, arg.split(",")))
    print("point", pt, "shown", im.getpixel((int(pt[0]*im.size[0]/640), int(pt[1]*im.size[1]/480))))
    for n, d in enumerate(draws):
        prim = int(d["h"].split()[1])
        idx = d["i"] if d["i"] else list(range(len(d["v"])))
        tris = []
        if prim == 4: tris = [idx[k:k+3] for k in range(0, len(idx)-2, 3)]
        elif prim == 5: tris = [idx[k:k+3] for k in range(len(idx)-2)]
        elif prim == 6: tris = [[idx[0], idx[k], idx[k+1]] for k in range(1, len(idx)-1)]
        for t in tris:
            vs = [d["v"][i] for i in t]
            if any("sx" not in v for v in vs): continue
            bc = bary(pt, *[(v["sx"], v["sy"]) for v in vs])
            if not bc: continue
            q = [bc[j]*vs[j]["rhw"] for j in range(3)]; s = sum(q); q = [x/s for x in q]
            u = sum(q[j]*vs[j]["u"] for j in range(3)); v = sum(q[j]*vs[j]["v"] for j in range(3))
            z = sum(bc[j]*vs[j]["sz"] for j in range(3))
            T = tex(d["tex"])
            col = T.getpixel((int(u*T.size[0]) % T.size[0], int(v*T.size[1]) % T.size[1])) if T else None
            print("  draw#%d %s | z %.4f uv %.3f %.3f texel %s vcols %s fog %s sz %s" % (n, d["h"][:30], z, u, v, col, [vv["c"][:3] for vv in vs], [vv["fog"] for vv in vs], [round(vv["sz"],4) for vv in vs]))
