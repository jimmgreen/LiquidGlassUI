"""LiquidGlassUI 标志生成器（v2：真折射 + 色散 + 物理光照）。
输出 docs/logo.svg 与预览 PNG。依赖 numpy / scipy / scikit-image / Pillow / cairosvg（只在改标志时运行，不参与构建）。
用法：python tools/genlogo.py [输出目录] [--small] [--preview]
  --small    16–32 px 版（docs/logo-small.svg）；--preview 另存同公式的数值预览 PNG（做 app.ico 用）。

做法：
  1. 背景（渐变 + 光晕 + 涟漪细环）是矢量；
  2. 液滴 = 两颗 metaball 融合；按到边缘的距离给出圆弧倒角高度场 → 法线；
  3. 折射：法线斜率 → 位移图（PNG，R=dx G=dy），SVG feDisplacementMap 对背景取样；
     R/G/B 三个通道用不同强度各位移一次再合成 = 色散（蓝折得最多）；
  4. 光照：把“菲涅尔反射 + 镜面高光 + 体内焦散 + 暗边带 + 贴边亮线”拆成 乘(M) / 加(A) 两张图，
     在线性光空间里做 结果 = 折射 × M + A（与本脚本的数值预览逐像素同一公式）。
"""
import base64, io, math, os, sys
import numpy as np
from scipy import ndimage as ndi
from PIL import Image

ARGS = [a for a in sys.argv[1:] if not a.startswith('--')]
OUT = ARGS[0] if ARGS else os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'docs')
SMALL = '--small' in sys.argv
SS = 2                      # 预览与贴图的超采样
N = 512 * SS
ys, xs = (np.mgrid[0:N, 0:N].astype(np.float32) + 0.5) / SS


def hexc(h): return np.array([int(h[i:i + 2], 16) / 255 for i in (1, 3, 5)], np.float32)
def s2l(c): c = np.asarray(c, np.float32); return np.where(c <= 0.04045, c / 12.92, ((c + 0.055) / 1.055) ** 2.4)
def l2s(c): c = np.clip(c, 0, 1); return np.where(c <= 0.0031308, c * 12.92, 1.055 * c ** (1 / 2.4) - 0.055)


# ---------------- 几何 ----------------
def smooth_path(pts):
    """闭合折线 → Catmull-Rom 三次贝塞尔路径。"""
    n = len(pts); out = ['M%.1f %.1f' % pts[0]]
    for i in range(n):
        p0, p1, p2, p3 = pts[i - 1], pts[i], pts[(i + 1) % n], pts[(i + 2) % n]
        c1 = (p1[0] + (p2[0] - p0[0]) / 6, p1[1] + (p2[1] - p0[1]) / 6)
        c2 = (p2[0] - (p3[0] - p1[0]) / 6, p2[1] - (p3[1] - p1[1]) / 6)
        out.append('C%.1f %.1f %.1f %.1f %.1f %.1f' % (c1 + c2 + p2))
    return ''.join(out) + 'Z'


def squircle_pts(cx=256, cy=256, half=232, n=5.0, steps=96):
    pts = []
    for i in range(steps):
        t = 2 * math.pi * i / steps; c, s = math.cos(t), math.sin(t)
        pts.append((cx + half * math.copysign(abs(c) ** (2 / n), c), cy + half * math.copysign(abs(s) ** (2 / n), s)))
    return pts


C = [((198, 306), 100), ((344, 180), 60)]   # 大滴 / 小滴（metaball，紧支撑核 (1-d²/R²)²）
K = 1.7; T = (1 - 1 / K ** 2) ** 2
def field(x, y):
    return sum(np.clip(1 - ((x - cx) ** 2 + (y - cy) ** 2) / (r * K) ** 2, 0, None) ** 2 for (cx, cy), r in C)


def drop_pts():
    from skimage import measure
    g = np.mgrid[0:512:0.5, 0:512:0.5]
    c = max(measure.find_contours(field(g[1], g[0]), T), key=len)
    pts = [(x * 0.5, y * 0.5) for y, x in c][::max(1, len(c) // 150)]
    return pts[:-1] if pts[0] == pts[-1] else pts


TILE_D = smooth_path(squircle_pts())
DROP_D = smooth_path(drop_pts())

# ---------------- 背景（矢量，SVG 与预览共用）----------------
RC = (40, 470)   # 涟漪圆心（方块左下角外）
RINGS = ((150, 4.5, '#ffffff', 0.85), (206, 2.5, '#aef5ff', 0.9), (268, 5, '#ffffff', 0.7),
         (340, 2.5, '#ffd0f2', 0.85), (420, 6, '#ffffff', 0.45), (500, 2, '#ffffff', 0.6))
if SMALL:   # 16–32 px：去掉细环，只留一道宽而柔的光带，液滴靠亮边和高光认出来
    RINGS = ((250, 26, '#ffffff', 0.22),)
GLOWS = ((110, 100, 240, '#5fe4ff', 0.7), (440, 460, 240, '#ff4fbf', 0.6), (470, 130, 170, '#7a5cff', 0.4))


def glow_stops(c, a):
    # 近似高斯 exp(-2.2 r²) 的径向渐变
    e = math.exp(-2.2)
    return ''.join('<stop offset="%.2f" stop-color="%s" stop-opacity="%.3f"/>' % (t, c, a * (math.exp(-2.2 * t * t) - e) / (1 - e)) for t in (0, 0.2, 0.4, 0.6, 0.8, 1.0))


def scene_svg():
    defs = ['<linearGradient id="bg" gradientUnits="userSpaceOnUse" x1="0" y1="0" x2="456" y2="558">'
            '<stop offset="0" stop-color="#2a62f0"/><stop offset="0.5" stop-color="#15238a"/><stop offset="1" stop-color="#1d0b50"/></linearGradient>']
    body = ['<rect width="512" height="512" fill="url(#bg)"/>']
    for i, (cx, cy, r, c, a) in enumerate(GLOWS):
        defs.append('<radialGradient id="g%d">%s</radialGradient>' % (i, glow_stops(c, a)))
        body.append('<circle cx="%d" cy="%d" r="%d" fill="url(#g%d)"/>' % (cx, cy, r, i))
    for r, w, c, a in RINGS:
        body.append('<circle cx="%d" cy="%d" r="%g" fill="none" stroke="%s" stroke-opacity="%g" stroke-width="%g"/>' % (RC + (r, c, a, w)))
    return ''.join(defs), ''.join(body)


SC_DEFS, SC_BODY = scene_svg()


def raster_scene():
    import cairosvg
    svg = '<svg xmlns="http://www.w3.org/2000/svg" width="%d" height="%d" viewBox="0 0 512 512"><defs>%s</defs>%s</svg>' % (N, N, SC_DEFS, SC_BODY)
    im = Image.open(io.BytesIO(cairosvg.svg2png(bytestring=svg.encode()))).convert('RGB')
    return s2l(np.asarray(im, np.float32) / 255)


# ---------------- 液滴高度场与法线 ----------------
drop = field(xs, ys) >= T
tile = (np.abs((xs - 256) / 232) ** 5 + np.abs((ys - 256) / 232) ** 5) <= 1
mask_f = drop.astype(np.float32)
# 有符号距离（内正外负）再轻磨一次：跨边缘近似线性，阶梯被抹平，亮边与折射不起锯齿
DS = 4
gys, gxs = (np.mgrid[0:512 * DS, 0:512 * DS].astype(np.float32) + 0.5) / DS
hi = field(gxs, gys) >= T
sd = (ndi.distance_transform_edt(hi) - ndi.distance_transform_edt(~hi)) / DS
sd = ndi.gaussian_filter(sd, 0.8 * DS)
sd = sd.reshape(N, DS // SS, N, DS // SS).mean(axis=(1, 3))
del gys, gxs, hi
d = np.clip(sd, 0, None) * drop
d_s = ndi.gaussian_filter(d, 5 * SS) * drop + d * 0          # 磨平中轴脊线（液颈处不起棱）
d_s = np.maximum(np.minimum(d, 3.0), np.where(d > 3.0, d_s, d))  # 贴边几像素保持精确
B, H = 62.0, 58.0
s = np.clip(d_s / B, 0, 1)
h = H * np.sqrt(1 - (1 - s) ** 2)
h = ndi.gaussian_filter(h, 1.0 * SS)
# 倒角与平顶的交界处曲率突变会在液滴里画出一圈“光环”：内部再磨一次，贴边不动
wb = np.clip((d - 10.0) / 14.0, 0, 1)
h = (1 - wb) * h + wb * ndi.gaussian_filter(h, 9 * SS)
gy, gx = np.gradient(h, 1.0 / SS)
gm = np.sqrt(gx * gx + gy * gy); cap = 4.0; f = np.minimum(1, cap / np.maximum(gm, 1e-6)); gx *= f; gy *= f
nz = 1 / np.sqrt(1 + gx * gx + gy * gy); nx = -gx * nz; ny = -gy * nz

# 折射位移：贴边处把液滴外面的背景“拉进”边缘（向外取样），往里平滑归零。
# 位移随深度单调减小、导数为正 → 只压缩不折叠，不会出现焦散折痕和放大的锯齿。
REF, BR = 30.0, 44.0
sgy, sgx = np.gradient(ndi.gaussian_filter(sd, 2.0 * SS), 1.0 / SS)
sl = np.sqrt(sgx * sgx + sgy * sgy) + 1e-6
# 液颈处两侧都很近：按当地半宽缩小折射带与位移，保持“位移/带宽”不变，颈部不打结
half = ndi.maximum_filter(d, size=int(36 * SS)) * drop
kw = np.clip(half / BR, 0.15, 1.0)
kw = ndi.gaussian_filter(kw, 4 * SS)
ramp = np.clip(1 - d / (BR * kw), 0, 1) ** 2 * drop
DX, DY = -REF * kw * ramp * sgx / sl, -REF * kw * ramp * sgy / sl
DISP = (1.0, 1.13, 1.27)      # R / G / B：蓝光折得最多
MAXOFF = REF * DISP[2]
DSCALE = 2 * MAXOFF / 0.94    # 位移图编码范围

# ---------------- 光照：结果 = 折射 × M + A（线性光）----------------
def shade(out):
    L = np.array([-0.5, -0.72, 0.48]); L /= np.linalg.norm(L)
    Hv = L + np.array([0, 0, 1.0]); Hv /= np.linalg.norm(Hv)
    ndh = np.clip(nx * Hv[0] + ny * Hv[1] + nz * Hv[2], 0, 1)
    spec = ndh ** 260 * 2.2 + ndh ** 30 * 0.16
    L2 = np.array([0.55, 0.75, 0.38]); L2 /= np.linalg.norm(L2); H2 = L2 + np.array([0, 0, 1.0]); H2 /= np.linalg.norm(H2)
    spec2 = np.clip(nx * H2[0] + ny * H2[1] + nz * H2[2], 0, 1) ** 40 * 0.55
    fres = 0.02 + 0.98 * (1 - nz) ** 5
    t = np.clip(0.5 - ny * 2.5, 0, 1)[..., None]; t = t * t * (3 - 2 * t)   # 天亮地暗，平滑过渡（不留水平接缝）
    env = s2l(hexc('#080d33')) * (1 - t) + s2l(hexc('#eaf8ff')) * t
    g = out * (1 - fres[..., None] * 0.45) + env * fres[..., None] * 0.45
    g = g * np.array([0.97, 1.0, 1.05])
    g = g + spec[..., None] + spec2[..., None] * s2l(hexc('#ffc6f0'))
    sh_in = ndi.shift(mask_f, (-18 * SS, -12 * SS), order=0)
    cres = ndi.gaussian_filter(np.clip(mask_f - sh_in, 0, 1), 7 * SS) * mask_f
    g = g + cres[..., None] * s2l(hexc('#c9f7ff')) * 0.55
    band = np.clip((d - 2.0) / 3.0, 0, 1) * np.exp(-np.maximum(d - 5.0, 0) / 7.0) * drop
    g = g * (1 - 0.38 * band[..., None])
    ln = np.sqrt(nx * nx + ny * ny) + 1e-6; ux, uy = nx / ln, ny / ln
    facing = np.clip(-(ux * 0.6 + uy * 0.8), 0, 1) ** 2.2
    back = np.clip(ux * 0.6 + uy * 0.8, 0, 1) ** 3.0
    rim = np.exp(-d / (6.0 if SMALL else 1.8)) * drop * (1.4 if SMALL else 1.0)
    g = g + rim[..., None] * (facing[..., None] * 1.6 + back[..., None] * s2l(hexc('#ffd6f6')) * 0.9 + 0.12)
    e = np.clip(1 - d / 1.6, 0, 1) * drop
    g = g * (1 - e[..., None] * 0.35) + e[..., None] * 0.35 * np.where(ny[..., None] < 0.1, 1.0, 0.55)
    return g


A = shade(np.zeros((N, N, 3), np.float32))
M = shade(np.ones((N, N, 3), np.float32)) - A

# ---------------- 数值预览（与 SVG 同一公式）----------------
def preview():
    bg = raster_scene()
    out = np.zeros_like(bg)
    for ch, k in enumerate(DISP):
        out[..., ch] = ndi.map_coordinates(bg[..., ch], [(ys + DY * k) * SS - 0.5, (xs + DX * k) * SS - 0.5], order=1, mode='nearest')
    sh = ndi.shift(ndi.gaussian_filter(mask_f, 14 * SS), (16 * SS, 9 * SS), order=1)
    ground = bg * (1 - 0.42 * sh[..., None])
    img = np.where(drop[..., None], out * M + A, ground)
    rgb = l2s(img); a = ndi.gaussian_filter(tile.astype(np.float32), 0.5 * SS)
    return Image.fromarray((np.concatenate([rgb, a[..., None]], -1) * 255 + 0.5).astype(np.uint8), 'RGBA').resize((512, 512), Image.LANCZOS)


# ---------------- 贴图编码 ----------------
def b64(im, fmt, **kw):
    buf = io.BytesIO(); im.save(buf, fmt, **kw); return base64.b64encode(buf.getvalue()).decode()


def down(a, size=512):
    return np.asarray(Image.fromarray(a.astype(np.float32), 'F').resize((size, size), Image.BOX))


def disp_png(size=512):
    # R = 0.5 + dx/DSCALE，G = 0.5 + dy/DSCALE（基准强度 1.0；三个通道用 scale × DISP）
    r = 0.5 + down(DX, size) / DSCALE; g = 0.5 + down(DY, size) / DSCALE
    arr = np.stack([r, g, np.full_like(r, 0.5)], -1)
    return b64(Image.fromarray((np.clip(arr, 0, 1) * 255 + 0.5).astype(np.uint8), 'RGB'), 'PNG', optimize=True)


def light_jpg(a, size=512, q=90):
    arr = np.stack([down(a[..., c], size) for c in range(3)], -1)
    return b64(Image.fromarray((l2s(arr) * 255 + 0.5).astype(np.uint8), 'RGB'), 'JPEG', quality=q, subsampling=0)


def svg_text():
    dp, mj, aj = disp_png(), light_jpg(M), light_jpg(A)
    fe = []
    for i, k in enumerate(DISP):
        fe.append('<feDisplacementMap in="soft" in2="map" scale="%.2f" xChannelSelector="R" yChannelSelector="G" result="d%d"/>' % (DSCALE * k, i))
        m = ['0 0 0 0 0'] * 3; m[i] = ' '.join('1' if j == i else '0' for j in range(5))
        fe.append('<feColorMatrix in="d%d" values="%s 0 0 0 1 0" result="c%d"/>' % (i, ' '.join(m), i))
    return f'''<svg xmlns="http://www.w3.org/2000/svg" xmlns:xlink="http://www.w3.org/1999/xlink" viewBox="0 0 512 512" width="512" height="512">
  <title>LiquidGlassUI</title>
  <!-- LiquidGlassUI 标志：两颗液态玻璃融成一滴，落在涟漪上。
       液滴里的涟漪是真折射（位移图 + feDisplacementMap），R/G/B 分开折射出色散；
       光照（菲涅尔、镜面、体内焦散、暗边带、贴边亮线）在线性光里 折射×M+A。由 tools/genlogo.py 生成。 -->
  <defs>
    {SC_DEFS}
    <path id="tile" d="{TILE_D}"/>
    <path id="drop" d="{DROP_D}"/>
    <clipPath id="tileClip"><use xlink:href="#tile"/></clipPath>
    <clipPath id="dropClip"><use xlink:href="#drop"/></clipPath>
    <g id="scene">{SC_BODY}</g>
    <filter id="refract" filterUnits="userSpaceOnUse" x="0" y="0" width="512" height="512" color-interpolation-filters="sRGB">
      <!-- 浏览器的 feDisplacementMap 按最近邻取样：先把背景磨 0.8px，弯折的细环才不起锯齿（玻璃里本来也略柔） -->
      <feGaussianBlur in="SourceGraphic" stdDeviation="0.8" result="soft"/>
      <feImage xlink:href="data:image/png;base64,{dp}" x="0" y="0" width="512" height="512" preserveAspectRatio="none" result="map"/>
      {''.join(fe)}
      <feComposite in="c0" in2="c1" operator="arithmetic" k2="1" k3="1" result="rg"/>
      <feComposite in="rg" in2="c2" operator="arithmetic" k2="1" k3="1"/>
    </filter>
    <filter id="light" filterUnits="userSpaceOnUse" x="0" y="0" width="512" height="512" color-interpolation-filters="linearRGB">
      <feImage xlink:href="data:image/jpeg;base64,{mj}" x="0" y="0" width="512" height="512" preserveAspectRatio="none" result="M"/>
      <feImage xlink:href="data:image/jpeg;base64,{aj}" x="0" y="0" width="512" height="512" preserveAspectRatio="none" result="A"/>
      <feBlend in="SourceGraphic" in2="M" mode="multiply" result="lit"/>
      <feComposite in="lit" in2="A" operator="arithmetic" k2="1" k3="1"/>
    </filter>
    <filter id="shadow" x="-30%" y="-30%" width="160%" height="160%"><feGaussianBlur stdDeviation="14"/></filter>
  </defs>
  <g clip-path="url(#tileClip)">
    <use xlink:href="#scene"/>
    <use xlink:href="#drop" transform="translate(9 16)" fill="#000000" opacity="0.42" filter="url(#shadow)"/>
    <g clip-path="url(#dropClip)">
      <g filter="url(#light)"><use xlink:href="#scene" filter="url(#refract)"/></g>
    </g>
  </g>
  <use xlink:href="#tile" fill="none" stroke="#ffffff" stroke-opacity="0.22" stroke-width="2"/>
</svg>
'''


if __name__ == '__main__':
    os.makedirs(OUT, exist_ok=True)
    svg = svg_text()
    name = 'logo-small' if SMALL else 'logo'
    if SMALL: svg = svg.replace('<title>LiquidGlassUI</title>', '<title>LiquidGlassUI (16–32 px)</title>')
    open(os.path.join(OUT, name + '.svg'), 'w', encoding='utf-8', newline='\n').write(svg)
    if '--preview' in sys.argv: preview().save(os.path.join(OUT, name + '-preview.png'))
    print('svg bytes', len(svg.encode()))
