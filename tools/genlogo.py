"""LiquidGlassUI 标志生成器（冰川 · 等高线）。
输出 docs/logo.svg（大图）与 docs/logo-small.svg（16–32 px 用）。
依赖 numpy / scipy / scikit-image / Pillow（--preview 另需 cairosvg）；只在改标志时运行，不参与构建。
用法：python tools/genlogo.py [输出目录] [--small] [--preview]

做法：
  · 背景是矢量：近白的冰蓝渐变 + 一组发丝细的等高线（给玻璃“读数”）。
  · 液滴 = 两颗 metaball 融合；有符号距离 → 圆弧倒角高度场 → 法线。
  · 折射：边缘向外取样（把外面的等高线拉进边缘，只压缩不折叠）→ 位移图 PNG，
    SVG feDisplacementMap 对背景取样；R / G / B 用不同强度各取一次再合成 = 色散。
  · 光照：菲涅尔反射 + 镜面高光 + 体内焦散 + 暗边带 + 贴边亮线，拆成 乘 M / 加 A 两张图，
    在线性光空间里做 结果 = 折射 × M + A。
  · 方块：上亮下暗的内边 + 极细颗粒（feTurbulence）。
"""
import base64, io, math
import numpy as np
from scipy import ndimage as ndi
from PIL import Image

SS = 2
N = 512 * SS
ys, xs = (np.mgrid[0:N, 0:N].astype(np.float32) + 0.5) / SS


def hexc(h): return np.array([int(h[i:i + 2], 16) / 255 for i in (1, 3, 5)], np.float32)
def s2l(c): c = np.asarray(c, np.float32); return np.where(c <= 0.04045, c / 12.92, ((c + 0.055) / 1.055) ** 2.4)
def l2s(c): c = np.clip(c, 0, 1); return np.where(c <= 0.0031308, c * 12.92, 1.055 * c ** (1 / 2.4) - 0.055)


def smooth_path(pts):
    n = len(pts); out = ['M%.1f %.1f' % pts[0]]
    for i in range(n):
        p0, p1, p2, p3 = pts[i - 1], pts[i], pts[(i + 1) % n], pts[(i + 2) % n]
        c1 = (p1[0] + (p2[0] - p0[0]) / 6, p1[1] + (p2[1] - p0[1]) / 6)
        c2 = (p2[0] - (p3[0] - p1[0]) / 6, p2[1] - (p3[1] - p1[1]) / 6)
        out.append('C%.1f %.1f %.1f %.1f %.1f %.1f' % (c1 + c2 + p2))
    return ''.join(out) + 'Z'


def squircle_d(cx=256, cy=256, half=232, n=5.0, steps=96):
    pts = []
    for i in range(steps):
        t = 2 * math.pi * i / steps; c, s = math.cos(t), math.sin(t)
        pts.append((cx + half * math.copysign(abs(c) ** (2 / n), c), cy + half * math.copysign(abs(s) ** (2 / n), s)))
    return smooth_path(pts)


TILE_D = squircle_d()


# ---------- 常用形状 ----------
def metaball(C, K=1.7):
    T = (1 - 1 / K ** 2) ** 2
    return lambda x, y: sum(np.clip(1 - ((x - cx) ** 2 + (y - cy) ** 2) / (r * K) ** 2, 0, None) ** 2 for (cx, cy), r in C) - T


def circle(cx, cy, r): return lambda x, y: r - np.sqrt((x - cx) ** 2 + (y - cy) ** 2)


def capsule(x0, x1, cy, r, angle=0.0):
    ca, sa = math.cos(angle), math.sin(angle); mx = (x0 + x1) / 2
    def f(x, y):
        u = (x - mx) * ca + (y - cy) * sa; v = -(x - mx) * sa + (y - cy) * ca
        hx = (x1 - x0) / 2
        return r - np.sqrt(np.maximum(np.abs(u) - hx, 0) ** 2 + v ** 2)
    return f


def shape_path(f):
    from skimage import measure
    g = np.mgrid[0:512:0.5, 0:512:0.5]
    c = max(measure.find_contours(f(g[1], g[0]), 0.0), key=len)
    pts = [(x * 0.5, y * 0.5) for y, x in c][::max(1, len(c) // 160)]
    return smooth_path(pts[:-1] if pts[0] == pts[-1] else pts)


# ---------- 玻璃 ----------
DEF_LIGHT = dict(env_top='#eaf8ff', env_bot='#080d33', env_k=0.45, tint=(0.97, 1.0, 1.05), back='#ffd6f6', back_k=0.9,
                 cres='#c9f7ff', cres_k=0.55, band_k=0.38, rim_k=1.6, rim_w=1.8, spec_k=2.2, spec2='#ffc6f0', spec2_k=0.55,
                 edge_lo=0.55, lift=0.0)


def glass(f, ref=30.0, br=44.0, bevel=62.0, height=58.0, mag=0.0, disp=(1.0, 1.13, 1.27), **light):
    P = dict(DEF_LIGHT); P.update(light)
    inside = f(xs, ys) > 0; mask_f = inside.astype(np.float32)
    DS = 4
    gys, gxs = (np.mgrid[0:512 * DS, 0:512 * DS].astype(np.float32) + 0.5) / DS
    hi = f(gxs, gys) > 0
    sd = (ndi.distance_transform_edt(hi) - ndi.distance_transform_edt(~hi)) / DS
    sd = ndi.gaussian_filter(sd, 0.8 * DS).reshape(N, DS // SS, N, DS // SS).mean(axis=(1, 3))
    del gys, gxs, hi
    d = np.clip(sd, 0, None) * inside
    d_s = ndi.gaussian_filter(d, 5 * SS) * inside
    d_s = np.maximum(np.minimum(d, 3.0), np.where(d > 3.0, d_s, d))
    s = np.clip(d_s / bevel, 0, 1)
    h = height * np.sqrt(1 - (1 - s) ** 2)
    h = ndi.gaussian_filter(h, 1.0 * SS)
    wb = np.clip((d - 10.0) / 14.0, 0, 1)
    h = (1 - wb) * h + wb * ndi.gaussian_filter(h, 9 * SS)
    gy, gx = np.gradient(h, 1.0 / SS)
    gm = np.sqrt(gx * gx + gy * gy); fcap = np.minimum(1, 4.0 / np.maximum(gm, 1e-6)); gx *= fcap; gy *= fcap
    nz = 1 / np.sqrt(1 + gx * gx + gy * gy); nx = -gx * nz; ny = -gy * nz
    # 折射：边缘向外取样（把外面的背景拉进边缘、只压缩不折叠），中心可选轻微放大
    sgy, sgx = np.gradient(ndi.gaussian_filter(sd, 2.0 * SS), 1.0 / SS)
    sl = np.sqrt(sgx * sgx + sgy * sgy) + 1e-6
    half = ndi.maximum_filter(d, size=int(36 * SS)) * inside
    kw = ndi.gaussian_filter(np.clip(half / br, 0.15, 1.0), 4 * SS)
    ramp = np.clip(1 - d / (br * kw), 0, 1) ** 2 * inside
    DX, DY = -ref * kw * ramp * sgx / sl, -ref * kw * ramp * sgy / sl
    if mag > 0:
        cy_, cx_ = ndi.center_of_mass(mask_f)
        cx_, cy_ = cx_ / SS, cy_ / SS
        w = np.clip(d / (br * 1.2), 0, 1) ** 1.5 * inside
        DX += -mag * (xs - cx_) * w; DY += -mag * (ys - cy_) * w
    # 光照
    L = np.array([-0.5, -0.72, 0.48]); L /= np.linalg.norm(L)
    Hv = L + np.array([0, 0, 1.0]); Hv /= np.linalg.norm(Hv)
    ndh = np.clip(nx * Hv[0] + ny * Hv[1] + nz * Hv[2], 0, 1)
    spec = ndh ** 260 * P['spec_k'] + ndh ** 30 * 0.16
    L2 = np.array([0.55, 0.75, 0.38]); L2 /= np.linalg.norm(L2); H2 = L2 + np.array([0, 0, 1.0]); H2 /= np.linalg.norm(H2)
    spec2 = np.clip(nx * H2[0] + ny * H2[1] + nz * H2[2], 0, 1) ** 40 * P['spec2_k']
    fres = 0.02 + 0.98 * (1 - nz) ** 5
    t = np.clip(0.5 - ny * 2.5, 0, 1)[..., None]; t = t * t * (3 - 2 * t)
    env = s2l(hexc(P['env_bot'])) * (1 - t) + s2l(hexc(P['env_top'])) * t
    sh_in = ndi.shift(mask_f, (-18 * SS, -12 * SS), order=0)
    cres = ndi.gaussian_filter(np.clip(mask_f - sh_in, 0, 1), 7 * SS) * mask_f
    band = np.clip((d - 2.0) / 3.0, 0, 1) * np.exp(-np.maximum(d - 5.0, 0) / 7.0) * inside
    ln = np.sqrt(nx * nx + ny * ny) + 1e-6; ux, uy = nx / ln, ny / ln
    facing = np.clip(-(ux * 0.6 + uy * 0.8), 0, 1) ** 2.2
    back = np.clip(ux * 0.6 + uy * 0.8, 0, 1) ** 3.0
    rim = np.exp(-d / P['rim_w']) * inside
    e = np.clip(1 - d / 1.6, 0, 1) * inside

    def shade(out):
        k = P['env_k']
        g = out * (1 - fres[..., None] * k) + env * fres[..., None] * k
        g = g * np.array(P['tint']) + P['lift']
        g = g + spec[..., None] + spec2[..., None] * s2l(hexc(P['spec2']))
        g = g + cres[..., None] * s2l(hexc(P['cres'])) * P['cres_k']
        g = g * (1 - P['band_k'] * band[..., None])
        g = g + rim[..., None] * (facing[..., None] * P['rim_k'] + back[..., None] * s2l(hexc(P['back'])) * P['back_k'] + 0.12)
        g = g * (1 - e[..., None] * 0.35) + e[..., None] * 0.35 * np.where(ny[..., None] < 0.1, 1.0, P['edge_lo'])
        return g

    A = shade(np.zeros((N, N, 3), np.float32)); M = shade(np.ones((N, N, 3), np.float32)) - A
    maxoff = max(1.0, float(np.abs(np.stack([DX, DY])).max())) * disp[2]
    dscale = 2 * maxoff / 0.94
    return dict(path=shape_path(f), DX=DX, DY=DY, A=A, M=M, disp=disp, dscale=dscale)


def _b64(im, fmt, **kw):
    buf = io.BytesIO(); im.save(buf, fmt, **kw); return base64.b64encode(buf.getvalue()).decode()


def _down(a, size=512):
    return np.asarray(Image.fromarray(a.astype(np.float32), 'F').resize((size, size), Image.BOX))


def glass_svg_parts(g, pid):
    """返回 (defs, layer)：layer 画在已经有背景的方块里；背景须是 <g id="{pid}scene">。"""
    r = 0.5 + _down(g['DX']) / g['dscale']; gg = 0.5 + _down(g['DY']) / g['dscale']
    dp = _b64(Image.fromarray((np.clip(np.stack([r, gg, np.full_like(r, 0.5)], -1), 0, 1) * 255 + 0.5).astype(np.uint8), 'RGB'), 'PNG', optimize=True)
    def jpg(a): return _b64(Image.fromarray((l2s(np.stack([_down(a[..., c]) for c in range(3)], -1)) * 255 + 0.5).astype(np.uint8), 'RGB'), 'JPEG', quality=90, subsampling=0)
    mj, aj = jpg(g['M']), jpg(np.clip(g['A'], 0, 1))
    fe = []
    for i, k in enumerate(g['disp']):
        fe.append('<feDisplacementMap in="soft" in2="map" scale="%.2f" xChannelSelector="R" yChannelSelector="G" result="d%d"/>' % (g['dscale'] * k, i))
        m = ['0 0 0 0 0'] * 3; m[i] = ' '.join('1' if j == i else '0' for j in range(5))
        fe.append('<feColorMatrix in="d%d" values="%s 0 0 0 1 0" result="c%d"/>' % (i, ' '.join(m), i))
    defs = f'''<path id="{pid}drop" d="{g['path']}"/>
<clipPath id="{pid}dropClip"><use xlink:href="#{pid}drop"/></clipPath>
<filter id="{pid}refract" filterUnits="userSpaceOnUse" x="0" y="0" width="512" height="512" color-interpolation-filters="sRGB">
<feGaussianBlur in="SourceGraphic" stdDeviation="0.8" result="soft"/>
<feImage xlink:href="data:image/png;base64,{dp}" x="0" y="0" width="512" height="512" preserveAspectRatio="none" result="map"/>
{''.join(fe)}
<feComposite in="c0" in2="c1" operator="arithmetic" k2="1" k3="1" result="rg"/>
<feComposite in="rg" in2="c2" operator="arithmetic" k2="1" k3="1"/>
</filter>
<filter id="{pid}light" filterUnits="userSpaceOnUse" x="0" y="0" width="512" height="512" color-interpolation-filters="linearRGB">
<feImage xlink:href="data:image/jpeg;base64,{mj}" x="0" y="0" width="512" height="512" preserveAspectRatio="none" result="M"/>
<feImage xlink:href="data:image/jpeg;base64,{aj}" x="0" y="0" width="512" height="512" preserveAspectRatio="none" result="A"/>
<feBlend in="SourceGraphic" in2="M" mode="multiply" result="lit"/>
<feComposite in="lit" in2="A" operator="arithmetic" k2="1" k3="1"/>
</filter>
<filter id="{pid}shadow" x="-30%" y="-30%" width="160%" height="160%"><feGaussianBlur stdDeviation="14"/></filter>'''
    return defs


def logo_svg(pid, title, scene_defs, scene_body, g, shadow=0.42, shadow_color='#000000', tile_stroke=0.22, over=''):
    gd = glass_svg_parts(g, pid)
    return f'''<svg xmlns="http://www.w3.org/2000/svg" xmlns:xlink="http://www.w3.org/1999/xlink" viewBox="0 0 512 512" width="512" height="512">
<title>{title}</title>
<defs>
{scene_defs}
<path id="{pid}tile" d="{TILE_D}"/>
<clipPath id="{pid}tileClip"><use xlink:href="#{pid}tile"/></clipPath>
<g id="{pid}scene">{scene_body}</g>
{gd}
</defs>
<g clip-path="url(#{pid}tileClip)">
<use xlink:href="#{pid}scene"/>
<use xlink:href="#{pid}drop" transform="translate(9 16)" fill="{shadow_color}" opacity="{shadow}" filter="url(#{pid}shadow)"/>
<g clip-path="url(#{pid}dropClip)"><g filter="url(#{pid}light)"><use xlink:href="#{pid}scene" filter="url(#{pid}refract)"/></g></g>
{over}
</g>
<use xlink:href="#{pid}tile" fill="none" stroke="#ffffff" stroke-opacity="{tile_stroke}" stroke-width="2"/>
</svg>'''


def glow_grad(gid, c, a):
    e = math.exp(-2.2)
    st = ''.join('<stop offset="%.2f" stop-color="%s" stop-opacity="%.3f"/>' % (t, c, a * (math.exp(-2.2 * t * t) - e) / (1 - e)) for t in (0, 0.2, 0.4, 0.6, 0.8, 1.0))
    return '<radialGradient id="%s">%s</radialGradient>' % (gid, st)


def preview(g, scene_defs, scene_body, shadow=0.42, bg=(232, 236, 243)):
    """数值预览（与 SVG 同公式），返回 512 RGB。"""
    import cairosvg
    svg = '<svg xmlns="http://www.w3.org/2000/svg" xmlns:xlink="http://www.w3.org/1999/xlink" width="%d" height="%d" viewBox="0 0 512 512"><defs>%s</defs>%s</svg>' % (N, N, scene_defs, scene_body)
    im = Image.open(io.BytesIO(cairosvg.svg2png(bytestring=svg.encode()))).convert('RGB')
    sc = s2l(np.asarray(im, np.float32) / 255)
    sc = ndi.gaussian_filter(sc, (0.8 * SS, 0.8 * SS, 0))
    out = np.zeros_like(sc)
    for ch, k in enumerate(g['disp']):
        out[..., ch] = ndi.map_coordinates(sc[..., ch], [(ys + g['DY'] * k) * SS - 0.5, (xs + g['DX'] * k) * SS - 0.5], order=1, mode='nearest')
    inside = (g['M'][..., 0] != g['M'][0, 0, 0]) | (np.abs(g['DX']) > 0)
    from skimage.draw import polygon
    raw = s2l(np.asarray(im, np.float32) / 255)
    lit = out * g['M'] + g['A']
    # 用矢量路径的光栅当遮罩
    msk = np.asarray(Image.open(io.BytesIO(cairosvg.svg2png(bytestring=('<svg xmlns="http://www.w3.org/2000/svg" width="%d" height="%d" viewBox="0 0 512 512"><path d="%s" fill="#fff"/></svg>' % (N, N, g['path'])).encode()))).convert('L'), np.float32)[..., None] / 255
    sh = ndi.shift(ndi.gaussian_filter(msk[..., 0], 14 * SS), (16 * SS, 9 * SS), order=1)[..., None]
    ground = raw * (1 - shadow * sh)
    img = ground * (1 - msk) + lit * msk
    tile = np.asarray(Image.open(io.BytesIO(cairosvg.svg2png(bytestring=('<svg xmlns="http://www.w3.org/2000/svg" width="%d" height="%d" viewBox="0 0 512 512"><path d="%s" fill="#fff"/></svg>' % (N, N, TILE_D)).encode()))).convert('L'), np.float32)[..., None] / 255
    rgb = l2s(img) * tile + (np.array(bg) / 255) * (1 - tile)
    return Image.fromarray((rgb * 255 + 0.5).astype(np.uint8)).resize((512, 512), Image.LANCZOS)


def tile_finish(pid, dark=True):
    """方块本身的做工：上沿一道亮边、下沿一道暗边（只露内侧半宽），外加极细颗粒。"""
    hi, lo = (0.38, 0.35) if dark else (0.9, 0.10)
    return (f'<linearGradient id="{pid}rim" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#fff" stop-opacity="{hi}"/>'
            f'<stop offset="0.28" stop-color="#fff" stop-opacity="0"/><stop offset="0.75" stop-color="#000" stop-opacity="0"/>'
            f'<stop offset="1" stop-color="#000" stop-opacity="{lo}"/></linearGradient>'
            f'<filter id="{pid}grain" x="0" y="0" width="100%" height="100%"><feTurbulence type="fractalNoise" baseFrequency="0.85" numOctaves="2" stitchTiles="stitch"/>'
            f'<feColorMatrix values="0 0 0 0 1 0 0 0 0 1 0 0 0 0 1 1.6 0 0 0 -0.72"/></filter>',
            f'<rect width="512" height="512" filter="url(#{pid}grain)" opacity="{0.22 if dark else 0.35}" style="mix-blend-mode:overlay"/>'
            f'<use xlink:href="#{pid}tile" fill="none" stroke="url(#{pid}rim)" stroke-width="5"/>')



import os, sys
ARGS = [a for a in sys.argv[1:] if not a.startswith('--')]
OUT = ARGS[0] if ARGS else os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'docs')
SMALL = '--small' in sys.argv

DROP = metaball([((198, 306), 100), ((344, 180), 60)])
# 小尺寸：线少而粗，玻璃亮边更宽，缩到 16 px 仍认得出液滴
SPACING, LW, LA = (52, 3.2, 0.3) if SMALL else (30, 1.3, 0.24)
ARCS = ''.join('<circle cx="60" cy="480" r="%d"/>' % r for r in range(40, 700, SPACING))
SCENE_DEFS = ('<linearGradient id="Ibg" x1="0.1" y1="0" x2="0.9" y2="1"><stop offset="0" stop-color="#fdfeff"/>'
              '<stop offset="0.6" stop-color="#e9f2f8"/><stop offset="1" stop-color="#d3e6f1"/></linearGradient>')
SCENE_BODY = ('<rect width="512" height="512" fill="url(#Ibg)"/><g fill="none" stroke="#3f6f9f" stroke-opacity="%g" stroke-width="%g">%s</g>'
              % (LA, LW, ARCS))
LIGHT = dict(env_top='#ffffff', env_bot='#5b6f8f', env_k=0.5, tint=(0.96, 0.99, 1.02), band_k=0.3, back='#ffffff', back_k=0.8,
             cres='#ffffff', cres_k=0.5, spec2='#ffffff', spec2_k=0.5, edge_lo=0.8, rim_k=1.4)
SHADOW = 0.22
if SMALL:   # 小图在白底上要站得住：底色加深一档，线更深，玻璃暗边带和影子加重
    LIGHT.update(rim_w=5.0, rim_k=1.8, band_k=0.5, env_bot='#3d5276')
    SCENE_DEFS = SCENE_DEFS.replace('#fdfeff', '#eef6fc').replace('#e9f2f8', '#cfe3f2').replace('#d3e6f1', '#a6c8e3')
    SCENE_BODY = SCENE_BODY.replace('#3f6f9f', '#2c5a8a')
    SHADOW = 0.38

if __name__ == '__main__':
    os.makedirs(OUT, exist_ok=True)
    g = glass(DROP, **LIGHT)
    fdefs, fover = tile_finish('I', dark=False)
    svg = logo_svg('I', 'LiquidGlassUI', SCENE_DEFS + fdefs, SCENE_BODY, g, shadow=SHADOW, shadow_color='#1d3a66', tile_stroke=0.0, over=fover)
    name = 'logo-small' if SMALL else 'logo'
    open(os.path.join(OUT, name + '.svg'), 'w', encoding='utf-8', newline='\n').write(svg)
    if '--preview' in sys.argv:
        preview(g, SCENE_DEFS, SCENE_BODY, shadow=SHADOW, bg=(255, 255, 255)).save(os.path.join(OUT, name + '-preview.png'))
    print(name, len(svg.encode()))
