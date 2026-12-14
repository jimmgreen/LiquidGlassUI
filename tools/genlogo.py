"""LiquidGlassUI 标志生成器 v6 —— 液态玻璃开关。只在改标志时运行，不参与构建；依赖 numpy / scipy / Pillow。
用法：python tools/genlogo.py [仓库根目录]
输出：docs/logo.svg（512 px 内嵌 PNG）、docs/logo-small.svg、examples/gallery/resources/app.ico（16–256）。

设计：库最有辨识度的东西——开关的玻璃滑钮。墨蓝方块里一条开着的开关：凹槽里亮着强调色（#3291FF 一系），
滑钮停在尽头、正处在“被拖动时变成透镜”的那一刻：一颗横向略拉长的圆顶厚玻璃，把身下的强调色胶囊放大、
弯成更饱满的弧，轨道的上下沿在透镜边上被压弯。
做法（纯 numpy 光线追迹，物理量一致）：
  · 折射：视线在滑钮顶面按斯涅尔定律折进玻璃，落到下层取样。
  · 色散：R / G / B 三个折射率（1.44 / 1.50 / 1.60）各取样一次 → 透镜边缘与被压弯的轨道沿分出细彩边。
  · 光感：左上主光的锐利高光沿圆顶走；受光侧贴边亮线 + 棱镜彩边，背光侧弱亮线；
          填充自己是玻璃（上沿一道细亮边）、向外微微发光；滑钮把蓝光聚到身下，一团柔和的焦散替掉一部分影子。
  · 16–48 px 用小尺寸版：轨道更粗、滑钮是磨砂白玻璃，缩到 16 px 仍是一眼认得出的开关。
"""
import base64, io, math, os, struct, sys
import numpy as np
from scipy import ndimage as ndi
from PIL import Image



def s2l(c): c = np.asarray(c, np.float32); return np.where(c <= 0.04045, c / 12.92, ((c + 0.055) / 1.055) ** 2.4)
def l2s(c): c = np.clip(c, 0, 1); return np.where(c <= 0.0031308, c * 12.92, 1.055 * c ** (1 / 2.4) - 0.055)
def hexc(h): return s2l(np.array([int(h[i:i + 2], 16) / 255 for i in (1, 3, 5)], np.float32))
def nrm(v): v = np.array(v, np.float32); return v / np.linalg.norm(v)
def smooth(t): t = np.clip(t, 0, 1); return t * t * (3 - 2 * t)


class Canvas:
    def __init__(self, SS=2, size=512):
        self.SS = SS; self.N = size * SS; self.size = size
        self.ys, self.xs = (np.mgrid[0:self.N, 0:self.N].astype(np.float32) + 0.5) / SS

    # ---- 有符号距离（内正外负，单位 = 标志坐标） ----
    def sd_rrect(self, cx, cy, hw, hh, r, angle=0.0):
        ca, sa = math.cos(angle), math.sin(angle)
        x = self.xs - cx; y = self.ys - cy
        u = x * ca + y * sa; v = -x * sa + y * ca
        qx = np.abs(u) - (hw - r); qy = np.abs(v) - (hh - r)
        out = np.sqrt(np.maximum(qx, 0) ** 2 + np.maximum(qy, 0) ** 2) + np.minimum(np.maximum(qx, qy), 0) - r
        return -out

    def sd_circle(self, cx, cy, r):
        return r - np.sqrt((self.xs - cx) ** 2 + (self.ys - cy) ** 2)

    def sd_squircle(self, cx, cy, half, n=5.0):
        u = np.abs(self.xs - cx) / half; v = np.abs(self.ys - cy) / half
        q = (u ** n + v ** n) ** (1 / n)
        return (1 - q) * half

    def cover(self, sd): return np.clip(sd * self.SS + 0.5, 0, 1)

    def sample(self, img, qx, qy):
        S = self.SS
        return ndi.map_coordinates(img, [qy * S - 0.5, qx * S - 0.5], order=1, mode='nearest')


def slab(cv, sd, thick=26.0, bevel=22.0, dome=0.0):
    """圆角玻璃块的高度场：圆弧倒角 + 顶面（dome>0 时顶面微凸，有一点放大）。"""
    d = np.clip(sd, 0, None)
    s = np.clip(d / bevel, 0, 1)
    h = thick * np.sqrt(np.clip(1 - (1 - s) ** 2, 0, 1))
    if dome > 0:
        D = ndi.grey_dilation(d, size=3)  # 占位，顶面凸度用到中心距离
        h = h + dome * np.clip((d - bevel) / max(float(d.max()) - bevel, 1), 0, 1) ** 0.5
    return ndi.gaussian_filter(h, 0.7 * cv.SS)


def glass_layer(cv, under, sd, h, gap=18.0, ior=(1.44, 1.50, 1.60), light=(-0.45, -0.75, 0.5), tint=(1, 1, 1), frost=0.0,
                env_top='#ffffff', env_bot='#1b2236', spec_k=2.6, rim_k=1.0, rim_w=1.4, prism_k=0.6, band_k=0.25,
                shadow=0.35, shadow_off=(10, 18), shadow_blur=16, body=0.0, body_col='#ffffff', exag=1.0, env_pow=1.0, window=0.0, inner=None):
    """把一块玻璃叠到 under（线性 RGB, N×N×3）上，返回新图。gap = 玻璃底面离下层的距离（越大折射位移越大）。"""
    S = cv.SS; N = cv.N; xs, ys = cv.xs, cv.ys
    cov = cv.cover(sd)
    # 投影（压暗下层）
    if shadow > 0:
        m = ndi.shift(cov, (shadow_off[1] * S, shadow_off[0] * S), order=1)
        m = ndi.gaussian_filter(m, shadow_blur * S)
        under = under * (1 - shadow * m[..., None])
    px = 1.0 / S
    gy, gx = np.gradient(h, px)
    gm = np.sqrt(gx * gx + gy * gy); cap = np.minimum(1, 6.0 / np.maximum(gm, 1e-6)); gx *= cap; gy *= cap
    nz = 1 / np.sqrt(1 + gx * gx + gy * gy); nx = -gx * nz; ny = -gy * nz
    cosv = np.clip(nz, 0, 1)
    F0 = 0.04; fres = F0 + (1 - F0) * (1 - cosv) ** 5
    sub = sd > -1.5
    src = under
    if frost > 0:
        src = np.stack([ndi.gaussian_filter(under[..., c], frost * S) for c in range(3)], -1)
    out = under.copy()
    gl = np.zeros_like(under)
    depth = h + gap
    for c, n_ in enumerate(ior):
        eta = 1 / n_
        k = 1 - eta * eta * (1 - cosv * cosv)
        coef = eta * cosv - np.sqrt(np.clip(k, 0, None))
        tx = coef * nx; ty = coef * ny; tz = -eta + coef * nz
        qx = xs + exag * tx / np.minimum(tz, -0.05) * -depth
        qy = ys + exag * ty / np.minimum(tz, -0.05) * -depth
        gl[..., c][sub] = cv.sample(src[..., c], qx[sub], qy[sub])
    gl = gl * np.array(tint, np.float32)
    if body > 0:
        gl = gl * (1 - body) + hexc(body_col) * body
    # 环境反射
    rx, ry, rz = 2 * nz * nx, 2 * nz * ny, -1 + 2 * nz * nz
    up = smooth(0.5 - ry * 0.9) ** env_pow
    env = hexc(env_bot) * (1 - up[..., None]) + hexc(env_top) * up[..., None]
    if window > 0:   # 左上一块柔光窗（反射出来就是贴着倒角走的一弯亮光）
        W = nrm(light)
        win = smooth((rx * W[0] + ry * W[1] + rz * W[2] - 0.86) / 0.08)
        env = env + win[..., None] * window
    L = nrm(light); Hh = nrm(L + np.array([0, 0, 1.0]))
    ndh = np.clip(nx * Hh[0] + ny * Hh[1] + nz * Hh[2], 0, 1)
    spec = ndh ** 300 * spec_k + ndh ** 40 * 0.12
    res = gl * (1 - fres[..., None]) + env * fres[..., None] + spec[..., None]
    if inner is not None:   # 玻璃体内的散射光（例如光束穿过时把整块玻璃微微点亮）
        res = res + inner * cov[..., None]
    # 边：受光侧亮线（沿圆角走），背光侧弱亮线；受光侧外再一道棱镜彩边
    d = np.clip(sd, 0, None)
    ln = np.sqrt(nx * nx + ny * ny) + 1e-6; ux, uy = nx / ln, ny / ln
    Lxy = math.hypot(L[0], L[1])
    lit = np.clip((ux * L[0] + uy * L[1]) / Lxy, 0, 1)
    dark = np.clip(-(ux * L[0] + uy * L[1]) / Lxy, 0, 1)
    rim = np.exp(-d / rim_w) * cov
    res = res + rim[..., None] * (lit[..., None] ** 1.5 * 1.3 * rim_k + dark[..., None] ** 2 * 0.45 * rim_k + 0.06)
    pr = np.stack([np.exp(-((d - o) / 1.6) ** 2) for o in (2.6, 4.0, 5.4)], -1)
    res = res + pr * (lit ** 1.2)[..., None] * prism_k * cov[..., None]
    band = np.clip((d - 1.5) / 2.5, 0, 1) * np.exp(-np.maximum(d - 4.0, 0) / 7.0)
    res = res * (1 - band_k * band[..., None] * (1 - lit[..., None] * 0.7))
    return under * (1 - cov[..., None]) + res * cov[..., None]


def finish_tile(cv, img, half=232.0, rim=True):
    sd = cv.sd_squircle(256, 256, half)
    tile = cv.cover(sd)
    if rim:
        e = np.exp(-np.clip(sd, 0, None) / 1.0)
        tv = cv.ys / 512
        img = img + (e * (0.06 + np.clip(1 - tv / 0.4, 0, 1) * 0.30))[..., None]
    return np.concatenate([np.clip(img, 0, 1), tile[..., None]], -1)


def to_image(rgba, size):
    a = rgba[..., 3:4]; prem = rgba[..., :3] * a
    def down(ch): return np.asarray(Image.fromarray(ch.astype(np.float32), 'F').resize((size, size), Image.BOX))
    P = np.stack([down(prem[..., c]) for c in range(3)], -1); A = down(a[..., 0])[..., None]
    rgb = l2s(np.where(A > 1e-4, P / np.maximum(A, 1e-4), 0))
    return Image.fromarray(np.concatenate([(rgb * 255 + 0.5), (A * 255 + 0.5)], -1).astype(np.uint8), 'RGBA')



def sd_poly(cv, pts):
    """凸/凹多边形的精确有符号距离（内正外负）。"""
    x, y = cv.xs, cv.ys
    n = len(pts)
    d2 = np.full(x.shape, 1e12, np.float32); sgn = np.ones(x.shape, np.float32)
    for i in range(n):
        ax, ay = pts[i]; bx, by = pts[i - 1]
        ex, ey = bx - ax, by - ay; wx, wy = x - ax, y - ay
        t = np.clip((wx * ex + wy * ey) / (ex * ex + ey * ey), 0, 1)
        dx, dy = wx - ex * t, wy - ey * t
        d2 = np.minimum(d2, dx * dx + dy * dy)
        c1 = y >= ay; c2 = y < by; c3 = ex * wy > ey * wx
        flip = (c1 & c2 & c3) | (~c1 & ~c2 & ~c3)
        sgn = np.where(flip, -sgn, sgn)
    return -sgn * np.sqrt(d2)


def sd_tri(cv, cx, cy, r, round_=0.0, angle=0.0):
    """等边三角形（外接圆半径 r，尖朝上，可旋转），圆角 round_，外形外接尺寸基本不变。"""
    inr = r / 2.0
    k = (inr - round_) / inr
    pts = [(cx + k * r * math.sin(angle + i * 2 * math.pi / 3), cy - k * r * math.cos(angle + i * 2 * math.pi / 3)) for i in range(3)]
    return sd_poly(cv, pts) + round_


def sd_stroke(cv, pts, hw):
    """沿折线（中心线）的粗笔画：hw = 半宽，圆头。内正外负。"""
    x, y = cv.xs, cv.ys
    d2 = np.full(x.shape, 1e12, np.float32)
    for i in range(len(pts) - 1):
        ax, ay = pts[i]; bx, by = pts[i + 1]
        ex, ey = bx - ax, by - ay; wx, wy = x - ax, y - ay
        t = np.clip((wx * ex + wy * ey) / (ex * ex + ey * ey + 1e-9), 0, 1)
        dx, dy = wx - ex * t, wy - ey * t
        d2 = np.minimum(d2, dx * dx + dy * dy)
    return hw - np.sqrt(d2)


def tube(cv, sd, hw, thick):
    """圆截面的玻璃管（整条都是曲面 → 处处是透镜）。"""
    s = np.clip(sd / hw, 0, 1)
    h = thick * np.sqrt(np.clip(1 - (1 - s) ** 2, 0, 1))
    return ndi.gaussian_filter(h, 0.7 * cv.SS)


def ink_bg(top='#0e1426', bot='#05070f'):
    t = (ys / 512)[..., None]
    return hexc(top) * (1 - t) + hexc(bot) * t


def beam(x0, y0, x1, y1, w, col, soft=1.0):
    """一道光：线段 + 高斯截面。"""
    dx, dy = x1 - x0, y1 - y0; L2 = dx * dx + dy * dy
    t = np.clip(((xs - x0) * dx + (ys - y0) * dy) / L2, 0, 1)
    px, py = x0 + t * dx, y0 + t * dy
    dd = np.sqrt((xs - px) ** 2 + (ys - py) ** 2)
    return np.exp(-(dd / w) ** 2 * soft)[..., None] * hexc(col)


def glow(cx, cy, r, col, k):
    d2 = ((xs - cx) ** 2 + (ys - cy) ** 2) / (r * r)
    return (np.exp(-d2 * 2.2) * k)[..., None] * hexc(col)


def render(which='S', SS=3):
    """which: 'S' = 大图，'Ss' = 小尺寸版。返回 N×N×4（线性 RGB + 覆盖率）。"""
    global cv, xs, ys
    cv = Canvas(SS)
    xs, ys = cv.xs, cv.ys
    # 开关：库最有辨识度的东西——液态玻璃的滑钮。凹槽里左边是亮起来的强调色，玻璃滑钮压在亮与暗的分界上：
    # 分界在滑钮里被放大、弯成弧，边上分出细彩边；滑钮自己是一颗圆顶的厚玻璃。
    dark_ = True                      # 标志只出深色方块（浅色分支留作以后做浅色变体）
    small_ = which == 'Ss'
    bg = ink_bg('#151d3b', '#060912') if dark_ else ink_bg('#f5f8fd', '#dde5f2')
    tcx, tcy, thw, thh = (256, 256, 196, 74) if small_ else (256, 256, 180, 56)
    sdt = cv.sd_rrect(tcx, tcy, thw, thh, thh)
    tc = cv.cover(sdt)
    # 凹槽：比底色深一档，上沿内阴影、下沿一道亮
    groove = hexc('#0c1330') if dark_ else hexc('#cdd6e6')
    inner = np.exp(-np.clip(sdt, 0, None) / 10.0)
    top = np.clip((tcy - ys) / thh, 0, 1)
    gcol = groove[None, None] * np.ones_like(bg)
    gcol = gcol * (1 - 0.5 * (inner * top)[..., None]) if dark_ else gcol * (1 - 0.18 * (inner * top)[..., None])
    # 亮起来的一段（左端到 FX），强调色渐变 + 微微发光
    FX = 256 + 180 - 7
    # 亮的一段是一颗从左端伸到滑钮中心的胶囊（圆头），被滑钮的透镜放大、弯折
    fl = (tcx - thw + 7, FX)
    sdf = cv.sd_rrect((fl[0] + fl[1]) / 2, tcy, (fl[1] - fl[0]) / 2, thh - 7, thh - 7)
    fill = cv.cover(sdf)
    tt = np.clip((xs - (tcx - thw)) / (FX - (tcx - thw)), 0, 1)[..., None]
    fcol = hexc('#2f6cf0') * (1 - tt) + hexc('#7cc4ff') * tt
    vy = np.clip((ys - (tcy - thh)) / (2 * thh), 0, 1)[..., None]
    fcol = fcol * (1.12 - 0.3 * vy)
    # 填充自己也是玻璃：上沿一道贴着圆角走的细亮边
    fl_top = np.exp(-np.clip(sdf, 0, None) / 1.6) * np.clip((tcy - ys) / (thh - 7), 0, 1) ** 0.7
    fcol = fcol + (fl_top * 0.55)[..., None]
    gcol = gcol * (1 - fill[..., None]) + fcol * fill[..., None]
    lip = np.exp(-np.abs(sdt) / 1.2) * np.clip((ys - tcy) / thh, 0, 1)
    bg = bg * (1 - tc[..., None]) + gcol * tc[..., None] + (lip * (0.25 if dark_ else 0.8))[..., None]
    halo = np.exp(-np.clip(-sdt, 0, None) / 30.0) * (1 - tc) * np.clip((FX + 30 - xs) / 200, 0, 1)
    bg = bg + halo[..., None] * hexc('#3291ff') * (0.12 if dark_ else 0.05)
    # 滑钮：横向略拉长的圆顶厚玻璃
    if small_:
        kx, ky = 352, 256
        sdk = cv.sd_rrect(kx, ky, 96, 92, 92)
        h = tube(cv, sdk, 92, 40)
    else:
        kx, ky = 350, 256
        sdk = cv.sd_rrect(kx, ky, 98, 80, 80)
        h = tube(cv, sdk, 80, 36)
    # 滑钮把强调色的光聚到身下的方块上：一团柔和的蓝白焦散（替掉一部分影子）
    caus = np.exp(-(((xs - kx - 8) / 70) ** 2 + ((ys - ky - 64) / 26) ** 2))
    bg = bg + caus[..., None] * hexc('#8cc4ff') * (0.10 if dark_ else 0.05)
    if small_:
        img = glass_layer(cv, bg, sdk, h, gap=15, frost=6.0, shadow=0.45, shadow_off=(4, 10), shadow_blur=10, env_bot='#5a6680', env_top='#ffffff',
                          env_pow=1.5, window=0.0, spec_k=2.0, prism_k=0.6, band_k=0.2, rim_w=3.0, body=0.62, body_col='#eef3ff')
    elif dark_:
        img = glass_layer(cv, bg, sdk, h, gap=15, frost=0.0, shadow=0.38, shadow_off=(6, 14), shadow_blur=14, env_bot='#05070d', env_top='#d6e0f5',
                          env_pow=2.2, window=0.0, spec_k=2.6, prism_k=0.85, band_k=0.25, rim_w=1.5)
    else:
        img = glass_layer(cv, bg, sdk, h, gap=15, frost=0.0, shadow=0.20, shadow_off=(6, 14), shadow_blur=14, env_bot='#6f7d99', env_top='#ffffff',
                          env_pow=1.2, window=0.9, spec_k=2.2, prism_k=0.7, band_k=0.2, rim_w=1.5)

    return finish_tile(cv, img)



def png_bytes(im):
    buf = io.BytesIO(); im.save(buf, 'PNG', optimize=True); return buf.getvalue()


def svg_wrap(im):
    b64 = base64.b64encode(png_bytes(im)).decode()
    return ('<svg xmlns="http://www.w3.org/2000/svg" xmlns:xlink="http://www.w3.org/1999/xlink" viewBox="0 0 512 512" width="512" height="512">\n'
            '<title>LiquidGlassUI</title>\n'
            '<!-- 由 tools/genlogo.py 光线追迹生成：液态玻璃开关（折射 + 色散 + 焦散） -->\n'
            '<image width="512" height="512" xlink:href="data:image/png;base64,%s"/>\n</svg>\n' % b64)


def write_ico(path, images):
    head = struct.pack('<HHH', 0, 1, len(images)); dirs = b''; data = b''
    off = 6 + 16 * len(images)
    for im in images:
        b = png_bytes(im); s_ = im.size[0]
        dirs += struct.pack('<BBBBHHII', s_ % 256, s_ % 256, 0, 0, 1, 32, len(b), off + len(data)); data += b
    open(path, 'wb').write(head + dirs + data)


if __name__ == '__main__':
    root = next((a for a in sys.argv[1:] if not a.startswith('--')), os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
    big = render('S', 3)
    small = render('Ss', 2)
    os.makedirs(os.path.join(root, 'docs'), exist_ok=True)
    open(os.path.join(root, 'docs', 'logo.svg'), 'w', encoding='utf-8', newline='\n').write(svg_wrap(to_image(big, 512)))
    open(os.path.join(root, 'docs', 'logo-small.svg'), 'w', encoding='utf-8', newline='\n').write(svg_wrap(to_image(small, 128)))
    ico = [to_image(small, s_) for s_ in (16, 20, 24, 32, 40, 48)] + [to_image(big, s_) for s_ in (64, 128, 256)]
    write_ico(os.path.join(root, 'examples', 'gallery', 'resources', 'app.ico'), ico)
    print('ok')
