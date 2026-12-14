"""LiquidGlassUI 标志生成器 v7 —— 「错位」。只在改标志时运行，不参与构建；依赖 numpy / scipy / Pillow。
用法：python tools/genlogo.py [仓库根目录]
输出：docs/logo.svg（512 px 内嵌 PNG）、docs/logo-small.svg、examples/gallery/resources/app.ico（16–256）。

设计（参照苹果 Liquid Glass 图标规范：图形大、形状简单、边缘利落、只做一个光学动作）：
  墨蓝方块上一枚冷色圆（青→蓝→紫，微微发光），被一块斜放的厚玻璃板穿过。
  · 折射：玻璃板里的那一段圆整体错开（像水里的筷子），圆在玻璃两端“断”成一级台阶。
  · 色散：错开时 R / G / B 走的距离不同（0.86 / 1.0 / 1.16），台阶处的圆轮廓分出细彩边。
  · 光感：顶光；玻璃板沿圆角走的亮边 + 受光侧棱镜彩边，倒角处轻微透镜；圆的上沿一道细亮边。
  16–48 px 用小尺寸版：圆更大、板更宽、错位更大、玻璃更亮，缩到 16 px 仍看得出“圆被玻璃错开”。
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
        img = img + (e * (0.10 + np.clip(1 - tv / 0.4, 0, 1) * 0.30))[..., None]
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


def vgrad(top, bot, y0=0, y1=512):
    t = np.clip((ys - y0) / (y1 - y0), 0, 1)[..., None]
    return hexc(top) * (1 - t) + hexc(bot) * t


def ramp(t, cols):
    t = np.clip(t, 0, 1); n = len(cols) - 1
    i = np.minimum((t * n).astype(int), n - 1); f = (t * n - i)[..., None]
    C = np.stack([hexc(c) for c in cols])
    return C[i] * (1 - f) + C[i + 1] * f


def render(which='Zd', SS=3):
    """which: 'Zd' = 大图，'Zss' = 小尺寸版。返回 N×N×4（线性 RGB + 覆盖率）。"""
    global cv, xs, ys
    cv = Canvas(SS)
    xs, ys = cv.xs, cv.ys
    # 错位：一枚冷色圆，被一块斜放的厚玻璃板横穿；玻璃里的那一段圆整体错开（像水里的筷子），
    # 错开时 R/G/B 走的距离不同，圆的轮廓在玻璃里分出彩边。图形简单，16 px 也认得出“圆被玻璃错开”。
    dk = which in ('Zd', 'Zss')
    small_ = which == 'Zss'
    spec_ = False                      # 光谱色版本未采用
    base = vgrad('#1c2247', '#0a0d20') if dk else vgrad('#fdfdff', '#e9edf4')
    cx, cy, r = (256, 256, 172) if small_ else (256, 256, 148)
    def disc_layer(ox, oy):
        sdd = cv.sd_circle(cx + ox, cy + oy, r); c = cv.cover(sdd)
        t = np.clip((ys - (cy + oy - r)) / (2 * r), 0, 1)
        col = ramp(t, ['#ffb36b', '#ff6f91', '#a66cff', '#4f7dff', '#47d1ff'] if spec_ else ['#72e4ff', '#3a9bff', '#3b5cf0', '#7650f0'])
        col = col + (np.exp(-np.clip(sdd, 0, None) / 1.4) * np.clip(-(ys - cy - oy) / r, 0, 1) ** 1.5 * 0.6)[..., None]
        out = base * (1 - c[..., None]) + col * c[..., None]
        if dk:
            out = out + (np.exp(-np.clip(-sdd, 0, None) / 30) * (1 - c))[..., None] * hexc('#3291ff') * 0.16
        return out
    bg = disc_layer(0, 0)
    ang = math.radians(-27)
    sdg = cv.sd_rrect(256, 256, 70, 214, 70, angle=ang) if small_ else cv.sd_rrect(256, 256, 54, 206, 54, angle=ang)
    # 玻璃板里的内容：沿板的法向错开，三通道错开量不同（色散）
    nxp, nyp = math.cos(ang), math.sin(ang)
    sh = np.zeros_like(bg)
    for ch, k in ((0, 0.86), (1, 1.0), (2, 1.16)):
        m = 1.5 if small_ else 1.0
        L = disc_layer(m * (-30 * k * nxp + 34 * k * nyp), m * (-30 * k * nyp - 34 * k * nxp))
        sh[..., ch] = L[..., ch]
    g = cv.cover(sdg)[..., None]
    under = bg * (1 - g) + sh * g
    h = slab(cv, sdg, thick=18, bevel=16)
    if dk:
        img = glass_layer(cv, under, sdg, h, gap=6, frost=0.0, shadow=0.35, shadow_off=(0, 12), shadow_blur=16, env_bot='#0a0e1e',
                          env_top='#e6edfb', env_pow=1.8, window=0.0, spec_k=1.4, prism_k=0.9, band_k=0.12, rim_w=1.3, exag=0.9,
                          light=(0.0, -0.9, 0.45), body=(0.22 if small_ else 0.06), body_col='#bcd0ff', rim_k=(1.8 if small_ else 1.0))
    else:
        img = glass_layer(cv, under, sdg, h, gap=6, frost=0.0, shadow=0.14, shadow_off=(0, 12), shadow_blur=16, env_bot='#dfe6f2',
                          env_top='#ffffff', env_pow=1.0, window=0.0, spec_k=1.3, prism_k=0.9, band_k=0.05, rim_w=1.3, exag=0.9,
                          light=(0.0, -0.9, 0.45), body=0.07, body_col='#ffffff')

    return finish_tile(cv, img)


def png_bytes(im):
    buf = io.BytesIO(); im.save(buf, 'PNG', optimize=True); return buf.getvalue()


def svg_wrap(im):
    b64 = base64.b64encode(png_bytes(im)).decode()
    return ('<svg xmlns="http://www.w3.org/2000/svg" xmlns:xlink="http://www.w3.org/1999/xlink" viewBox="0 0 512 512" width="512" height="512">\n'
            '<title>LiquidGlassUI</title>\n'
            '<!-- 由 tools/genlogo.py 光线追迹生成：错位：圆被厚玻璃板错开（折射 + 色散） -->\n'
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
    big = render('Zd', 3)
    small = render('Zss', 3)
    os.makedirs(os.path.join(root, 'docs'), exist_ok=True)
    open(os.path.join(root, 'docs', 'logo.svg'), 'w', encoding='utf-8', newline='\n').write(svg_wrap(to_image(big, 512)))
    open(os.path.join(root, 'docs', 'logo-small.svg'), 'w', encoding='utf-8', newline='\n').write(svg_wrap(to_image(small, 128)))
    ico = [to_image(small, s_) for s_ in (16, 20, 24, 32, 40, 48)] + [to_image(big, s_) for s_ in (64, 128, 256)]
    write_ico(os.path.join(root, 'examples', 'gallery', 'resources', 'app.ico'), ico)
    print('ok')
