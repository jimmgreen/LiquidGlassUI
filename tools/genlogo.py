"""LiquidGlassUI 标志生成器 v5（冰川 · 等高线）—— 纯 numpy 光线追迹，只在改标志时运行，不参与构建。
依赖 numpy / scipy / Pillow。
用法：python tools/genlogo.py [仓库根目录]
输出：docs/logo.svg（512 px 内嵌 PNG）、docs/logo-small.svg（小尺寸版）、examples/gallery/resources/app.ico（16–256）。

同一个场景、同一组物理量算出：
  · 折射：视线在液滴顶面按斯涅尔定律折进玻璃，落到底下的纸面上取样（凸面 → 自然放大，边缘弯折）。
  · 色散：R / G / B 各用一个折射率（1.44 / 1.50 / 1.59），三次取样各取一个通道 → 等高线与焦散分出彩边。
  · 光感：左上一盏主光。纸面上的影子 = 光线被液滴挡住的地方；穿过液滴的光按同一套折射落到纸上
          （逐像素“撒光子”，三个通道各撒一次）→ 影子里聚出带彩边的焦散。
          玻璃表面：菲涅尔反射一个上亮下暗的环境（左上一块柔光窗 + 一颗锐利高光），右下内壁一弯焦散月牙，
          受光侧贴边一道棱镜彩边，背光侧一道细亮线。
  · 小尺寸版（16–48 px）：等高线少而粗、底色深一档、玻璃边更宽，缩到 16 px 仍认得出液滴。
"""
import base64, io, math, os, struct, sys
import numpy as np
from scipy import ndimage as ndi
from PIL import Image

def s2l(c): c = np.asarray(c, np.float32); return np.where(c <= 0.04045, c / 12.92, ((c + 0.055) / 1.055) ** 2.4)
def l2s(c): c = np.clip(c, 0, 1); return np.where(c <= 0.0031308, c * 12.92, 1.055 * c ** (1 / 2.4) - 0.055)
def hexc(h): return s2l(np.array([int(h[i:i + 2], 16) / 255 for i in (1, 3, 5)], np.float32))
def nrm(v): v = np.array(v, np.float32); return v / np.linalg.norm(v)


ASPECT = 0.50


def render(SS=3, small=False):
    N = 512 * SS
    ys, xs = (np.mgrid[0:N, 0:N].astype(np.float32) + 0.5) / SS          # 标志坐标 0..512
    px = 1.0 / SS

    # ---------------- 液滴：两颗 metaball 融合 ----------------
    C = [((198, 306), 100), ((344, 180), 60)]; K = 1.7; T = (1 - 1 / K ** 2) ** 2
    F = sum(np.clip(1 - ((xs - cx) ** 2 + (ys - cy) ** 2) / (r * K) ** 2, 0, None) ** 2 for (cx, cy), r in C) - T
    inside = F > 0
    sd = (ndi.distance_transform_edt(inside) - ndi.distance_transform_edt(~inside)) * px
    sd = ndi.gaussian_filter(sd, 0.7 * SS)
    cover = np.clip(sd * SS + 0.5, 0, 1)                                    # 抗锯齿的覆盖率
    d = np.clip(sd, 0, None)
    # 高度：直接用 metaball 场（处处光滑，颈部自然过渡）。sqrt 让边缘竖直、像一颗表面张力撑起的水滴；
    # 每个瓣按自己的半径定高（权重 = 各自的场），大瓣、小瓣高宽比一致。
    bumps = [np.clip(1 - ((xs - cx) ** 2 + (ys - cy) ** 2) / (r * K) ** 2, 0, None) ** 2 for (cx, cy), r in C]
    wsum = sum(bumps) + 1e-6
    rad = sum(b_ * r for b_, (_, r) in zip(bumps, C)) / wsum
    Fc = float(1 - T)                                                        # 孤立一颗时中心的场值
    h = ASPECT * rad * np.sqrt(np.clip(F, 0, None) / Fc)
    h = ndi.gaussian_filter(h, 0.8 * SS)
    gy, gx = np.gradient(h, px)
    gm = np.sqrt(gx * gx + gy * gy); cap = np.minimum(1, 5.0 / np.maximum(gm, 1e-6)); gx *= cap; gy *= cap
    nz = 1 / np.sqrt(1 + gx * gx + gy * gy); nx = -gx * nz; ny = -gy * nz

    # ---------------- 纸面：冰蓝渐变 + 等高线（解析函数，折射后照样锐利） ----------------
    if small:
        SP, LW, LA = 52.0, 3.4, 0.34
        bg = [hexc('#eef6fc'), hexc('#cfe3f2'), hexc('#a6c8e3')]; ink = hexc('#2c5a8a')
    else:
        SP, LW, LA = 30.0, 1.35, 0.28
        bg = [hexc('#fdfeff'), hexc('#e9f2f8'), hexc('#d3e6f1')]; ink = hexc('#3f6f9f')

    def albedo(x, y, scale):
        t = np.clip(((x / 512) * 0.8 + (y / 512) * 1.0) / 1.8 * 1.0 + 0.05, 0, 1)[..., None]
        c = np.where(t < 0.6, bg[0] + (bg[1] - bg[0]) * (t / 0.6), bg[1] + (bg[2] - bg[1]) * ((t - 0.6) / 0.4))
        r = np.sqrt((x - 60) ** 2 + (y - 480) ** 2) - 40
        m = np.mod(r, SP); dd = np.minimum(m, SP - m)
        cov = np.clip(0.5 + (LW / 2 - dd) * scale, 0, 1) * (r > -LW)
        return c * (1 - LA * cov[..., None]) + ink * (LA * cov[..., None])

    # ---------------- 主光：纸面上的影子 + 焦散 ----------------
    L = nrm([-0.46, -0.66, 0.40])
    Lxy = math.hypot(L[0], L[1]); dl = (L[0] / Lxy, L[1] / Lxy); kz = L[2] / Lxy
    occ = np.zeros((N, N), np.float32)
    hmax = float(h.max())
    for st in np.arange(0.5, hmax / kz + 2, 0.75):
        hs = ndi.map_coordinates(h, [(ys + dl[1] * st) * SS - 0.5, (xs + dl[0] * st) * SS - 0.5], order=1, mode='constant')
        occ = np.maximum(occ, np.clip((hs - st * kz) / 2.0, 0, 1))
    occ = np.maximum(occ, cover)
    occ = ndi.gaussian_filter(occ, 2.2 * SS)                                 # 半影

    IOR = (1.44, 1.50, 1.59)
    sel = sd > -1.5
    pnx, pny, pnz = nx[sel], ny[sel], nz[sel]; ph = h[sel]; ppx, ppy = xs[sel], ys[sel]
    vi = -L                                                                  # 光线方向（向下）
    cosi = -(vi[0] * pnx + vi[1] * pny + vi[2] * pnz)
    F0 = 0.04
    fres_in = F0 + (1 - F0) * (1 - np.clip(cosi, 0, 1)) ** 5
    wgt = np.clip(cosi, 0, None) / L[2] * (1 - fres_in) / (1 - F0)
    caus = []
    for ior in IOR:
        eta = 1 / ior
        k = 1 - eta * eta * (1 - cosi * cosi)
        coef = eta * cosi - np.sqrt(np.clip(k, 0, None))
        tx = eta * vi[0] + coef * pnx; ty = eta * vi[1] + coef * pny; tz = eta * vi[2] + coef * pnz
        lx = ppx + tx / np.minimum(tz, -0.05) * -ph; ly = ppy + ty / np.minimum(tz, -0.05) * -ph
        fx = lx * SS - 0.5; fy = ly * SS - 0.5
        x0 = np.floor(fx).astype(np.int32); y0 = np.floor(fy).astype(np.int32); ax = fx - x0; ay = fy - y0
        acc = np.zeros(N * N, np.float32)
        for oy, wy in ((0, 1 - ay), (1, ay)):
            for ox, wx in ((0, 1 - ax), (1, ax)):
                xx = np.clip(x0 + ox, 0, N - 1); yy = np.clip(y0 + oy, 0, N - 1)
                np.add.at(acc, yy * N + xx, wgt * wx * wy)
        caus.append(ndi.gaussian_filter(acc.reshape(N, N), 1.8 * SS))
    caus = np.stack(caus, -1)
    # 只有被液滴挡住的地方才收到“穿过液滴的光”；透射光带一点玻璃的冷色
    glass_tint = np.array([0.93, 0.98, 1.0], np.float32)
    amb = 0.60
    direct = (1 - occ)[..., None]
    illum = amb + (1 - amb) * (direct + 0.9 * caus * glass_tint * occ[..., None])
    # 接触阴影：液滴贴着纸的那一圈
    contact = np.exp(-np.clip(-sd, 0, None) / 3.0) * (sd < 0)
    illum = illum * (1 - 0.18 * contact[..., None])
    over = np.clip(illum - 1, 0, None); illum = np.minimum(illum, 1) + over / (1 + over / 1.1)

    def ground_at(qx, qy, scale):
        a = albedo(qx, qy, scale)
        il = np.stack([ndi.map_coordinates(illum[..., c], [qy * SS - 0.5, qx * SS - 0.5], order=1, mode='nearest') for c in range(3)], -1)
        return a * il

    ground = ground_at(xs, ys, SS)

    # ---------------- 玻璃：视线折射 + 色散 ----------------
    gl = np.zeros((N, N, 3), np.float32)
    vx, vy, vz = 0.0, 0.0, -1.0
    cosv = np.clip(nz, 0, 1)
    fres = F0 + (1 - F0) * (1 - cosv) ** 5
    EX = 1.0
    sub = sd > -1.5                                                         # 含抗锯齿的半覆盖像素
    for c, ior in enumerate(IOR):
        eta = 1 / ior
        k = 1 - eta * eta * (1 - cosv * cosv)
        coef = eta * cosv - np.sqrt(np.clip(k, 0, None))
        tx = coef * nx; ty = coef * ny; tz = -eta + coef * nz
        qx = xs + EX * tx / np.minimum(tz, -0.05) * -h
        qy = ys + EX * ty / np.minimum(tz, -0.05) * -h
        qx_s, qy_s = qx[sub], qy[sub]
        col = ground_at(qx_s, qy_s, SS)[:, c]
        gl[..., c][sub] = col
    # 厚处略吸收红光（冷一点、更像玻璃）
    thick = (h / max(hmax, 1))[..., None]
    gl = gl * np.exp(-thick * np.array([0.10, 0.04, 0.0], np.float32))

    # 环境反射：上亮下暗 + 左上一块柔光窗 + 锐利主高光
    rx, ry, rz = 2 * nz * nx, 2 * nz * ny, -1 + 2 * nz * nz                  # reflect((0,0,-1), n)
    up = np.clip(0.5 - ry * 0.9, 0, 1); up = up * up * (3 - 2 * up)
    env = hexc('#4a5f80')[None, None] * (1 - up[..., None]) + hexc('#ffffff')[None, None] * up[..., None]
    W = nrm([-0.52, -0.62, 0.58])
    win = np.clip((rx * W[0] + ry * W[1] + rz * W[2] - 0.90) / 0.05, 0, 1)
    win = win * win * (3 - 2 * win)
    env = env + win[..., None] * 1.3
    Hh = nrm(L + np.array([0, 0, 1.0]))
    ndh = np.clip(nx * Hh[0] + ny * Hh[1] + nz * Hh[2], 0, 1)
    spec = ndh ** 420 * 3.0 + ndh ** 60 * 0.20
    # 背面补光（右下，带一点暖粉，给玻璃体积）
    H2 = nrm(nrm([0.6, 0.72, 0.36]) + np.array([0, 0, 1.0]))
    spec2 = np.clip(nx * H2[0] + ny * H2[1] + nz * H2[2], 0, 1) ** 50 * 0.35
    out_g = gl * (1 - fres[..., None]) + env * fres[..., None] + spec[..., None] + spec2[..., None] * hexc('#ffe4f1')

    # 体内焦散：光从左上进、在右下内壁聚成一弯亮月牙；三个通道聚在略不同的深度 → 月牙外缘偏暖、内缘偏冷
    cres = []
    for c, sh in enumerate((15.0, 18.0, 21.0) if not small else (12.0, 14.0, 16.0)):
        m_in = ndi.shift(cover, (L[1] / Lxy * sh * SS, L[0] / Lxy * sh * SS), order=1)
        cres.append(ndi.gaussian_filter(np.clip(cover - m_in, 0, 1), 6.5 * SS) * cover)
    cres = np.stack(cres, -1)
    out_g = out_g + cres * (0.30 if not small else 0.35) * np.array([1.0, 0.97, 1.0], np.float32)

    # 贴边：受光侧一道细亮线；背光侧一道棱镜彩边（R、G、B 的亮线落在不同深度 = 色散）
    ln = np.sqrt(nx * nx + ny * ny) + 1e-6; ux, uy = nx / ln, ny / ln
    facing = np.clip(-(ux * L[0] + uy * L[1]) / Lxy, 0, 1) ** 1.6
    back = np.clip((ux * L[0] + uy * L[1]) / Lxy, 0, 1) ** 1.4
    rw = 2.6 if small else 1.3
    rim = np.exp(-d / rw) * cover
    out_g = out_g + rim[..., None] * (facing[..., None] * 1.2 + 0.10)
    pr = np.stack([np.exp(-((d - o) / (1.5 if not small else 2.6)) ** 2) for o in ((2.2, 3.6, 5.0) if not small else (3.5, 5.5, 7.5))], -1)
    out_g = out_g + pr * back[..., None] * 0.55 * cover[..., None]
    # 边缘暗带（玻璃侧壁把下方环境压暗，给轮廓）
    band = np.clip((d - 1.5) / 2.5, 0, 1) * np.exp(-np.maximum(d - 4.0, 0) / (6.0 if not small else 9.0))
    out_g = out_g * (1 - (0.22 if not small else 0.38) * band[..., None] * (1 - facing[..., None] * 0.6))

    img = ground * (1 - cover[..., None]) + out_g * cover[..., None]

    # ---------------- 方块：超椭圆 + 上亮下暗的内边 ----------------
    half, n = 232.0, 5.0
    u = np.abs(xs - 256) / half; v = np.abs(ys - 256) / half
    q = (u ** n + v ** n) ** (1 / n)
    tsd = (1 - q) * half                                                     # 近似到边的距离
    tile = np.clip(tsd * SS + 0.5, 0, 1)
    edge = np.exp(-np.clip(tsd, 0, None) / 2.2)
    tv = ys / 512
    img = img + (edge * np.clip(1 - tv / 0.3, 0, 1) * 0.55)[..., None]
    img = img * (1 - (edge * np.clip((tv - 0.72) / 0.28, 0, 1) * 0.10))[..., None]
    rgba = np.concatenate([np.clip(img, 0, 1), tile[..., None]], -1)
    return rgba


def to_image(rgba, size):
    N = rgba.shape[0]
    a = rgba[..., 3:4]
    prem = rgba[..., :3] * a
    def down(ch): return np.asarray(Image.fromarray(ch.astype(np.float32), 'F').resize((size, size), Image.BOX))
    P = np.stack([down(prem[..., c]) for c in range(3)], -1); A = down(a[..., 0])[..., None]
    rgb = l2s(np.where(A > 1e-4, P / np.maximum(A, 1e-4), 0))
    return Image.fromarray(np.concatenate([(rgb * 255 + 0.5), (A * 255 + 0.5)], -1).astype(np.uint8), 'RGBA')


def png_bytes(im):
    buf = io.BytesIO(); im.save(buf, 'PNG', optimize=True); return buf.getvalue()


def svg_wrap(im):
    b64 = base64.b64encode(png_bytes(im)).decode()
    return ('<svg xmlns="http://www.w3.org/2000/svg" xmlns:xlink="http://www.w3.org/1999/xlink" viewBox="0 0 512 512" width="512" height="512">\n'
            '<title>LiquidGlassUI</title>\n'
            '<!-- 由 tools/genlogo.py 光线追迹生成：冰川等高线上的一颗液态玻璃（折射 + 色散 + 焦散） -->\n'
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
    big = render(3, False)
    small = render(2, True)
    os.makedirs(os.path.join(root, 'docs'), exist_ok=True)
    open(os.path.join(root, 'docs', 'logo.svg'), 'w', encoding='utf-8', newline='\n').write(svg_wrap(to_image(big, 512)))
    open(os.path.join(root, 'docs', 'logo-small.svg'), 'w', encoding='utf-8', newline='\n').write(svg_wrap(to_image(small, 128)))
    ico = [to_image(small, s_) for s_ in (16, 20, 24, 32, 40, 48)] + [to_image(big, s_) for s_ in (64, 128, 256)]
    write_ico(os.path.join(root, 'examples', 'gallery', 'resources', 'app.ico'), ico)
    print('ok')
