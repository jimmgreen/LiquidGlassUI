# -*- coding: utf-8 -*-
"""genglassicons.py —— 液态玻璃彩色图标（24×24 SVG）生成器。

输出：
  assets/glass-icons/<name>.svg      每个图标一份 SVG（可直接用于设计稿 / 网页 / 其他程序）
  src/engine/glass_icons_data.inc    同一批 SVG 的 C++ 内嵌表，顺序与 lg::GlassIcon 一致
  include/lg/GlassIcons.h            lg::GlassIcon 枚举与绘制接口（由本脚本生成，勿手改）
  src/engine/glass_icons_accent.inc  文件夹强调色占位（亮, 中, 深）

风格（与库的玻璃材质一致）：
  * 两层：后层是饱和色「本体」（上亮下深的线性渐变），前层是半透明「玻璃片」（浅色调填充 +
    上白下深的边缘光描边），玻璃片压在本体上时透出本体颜色。
  * 玻璃片下方垫一层 0.7 视口单位下移的淡阴影，模拟悬浮。
  * 左上方一道镜面高光（白色渐隐）。
  * 只用 Direct2D SVG 子集支持的元素：path / rect / circle / ellipse / g(transform) /
    linearGradient（userSpaceOnUse）/ stop-opacity / fill-opacity / stroke-opacity；不用滤镜、遮罩、clipPath、
    gradientTransform、currentColor，保证 ID2D1SvgDocument 一次解析成功。
  * 文件夹（folder）使用一组专用占位色，lg::DrawGlassIcon 传入强调色时整体替换，实现「文件夹跟随强调色」。

用法：python tools/genglassicons.py [仓库根目录，默认为脚本上一级]
"""
import os
import sys

# ── 调色板：每个色相 (亮, 中, 深)，以及玻璃片使用的浅色调 ──────────────────────────────
PAL = {
    'blue':     ('#8CCBFF', '#2F8CFF', '#1554DB'),
    'sky':      ('#9CF2FF', '#22C3F0', '#0A7FD0'),
    'teal':     ('#8FF5DE', '#1BC4A8', '#0A8A84'),
    'green':    ('#9BEAA6', '#34C759', '#1C9446'),
    'amber':    ('#FFE58A', '#FFBA0A', '#EE8600'),
    'orange':   ('#FFC98A', '#FF8A1F', '#E0520E'),
    'red':      ('#FFA79E', '#FF4D42', '#D11F2A'),
    'pink':     ('#FFA9CF', '#FF4F9A', '#CF2470'),
    'purple':   ('#D8B0FF', '#A25BFF', '#6A2BD6'),
    'indigo':   ('#B2BBFF', '#6470FF', '#3A3FD0'),
    'graphite': ('#D3DAE4', '#8A96A8', '#556173'),
    # 文件夹专用占位色：DrawGlassIcon(tint) 按强调色替换这 3 个值（不与其它色相重复）。
    'accent':   ('#8DCCFE', '#3090FE', '#1656DA'),
}


class Icon:
    """单个图标的 SVG 构建器：收集 defs（渐变）与图形元素。"""

    def __init__(self, name):
        self.name = name
        self.defs = []
        self.body = []
        self.n = 0

    def _id(self):
        self.n += 1
        return f'{self.name.replace("_", "")}{self.n}'

    def lin(self, x1, y1, x2, y2, stops):
        """线性渐变（userSpaceOnUse），stops = [(offset, color, opacity)]。返回 url(#id)。"""
        gid = self._id()
        s = ''.join(f'<stop offset="{o:g}" stop-color="{c}"' + (f' stop-opacity="{a:g}"' if a < 1 else '') + '/>'
                    for o, c, a in stops)
        self.defs.append(f'<linearGradient id="{gid}" x1="{x1:g}" y1="{y1:g}" x2="{x2:g}" y2="{y2:g}" '
                         f'gradientUnits="userSpaceOnUse">{s}</linearGradient>')
        return f'url(#{gid})'

    def add(self, el):
        self.body.append(el)

    # ── 材质 ───────────────────────────────────────────────────────────────────────
    def solid(self, shape, hue, box, rim=True):
        """饱和色本体：上亮下深；rim = 顶部内侧一道白色边缘光。"""
        lt, md, dk = PAL[hue]
        x0, y0, x1, y1 = box
        fill = self.lin(x0, y0, x0 + (x1 - x0) * 0.35, y1, [(0, lt, 1), (0.45, md, 1), (1, dk, 1)])
        self.add(shape(f'fill="{fill}"'))
        if rim:
            st = self.lin(0, y0, 0, y1, [(0, '#FFFFFF', 0.75), (0.35, '#FFFFFF', 0.0), (1, '#000000', 0.0),])
            self.add(shape(f'fill="none" stroke="{st}" stroke-width="0.7"'))
            edge = self.lin(0, y0, 0, y1, [(0, dk, 0.0), (1, dk, 0.55)])
            self.add(shape(f'fill="none" stroke="{edge}" stroke-width="0.45"'))

    def glass(self, shape, hue, box, strength=1.0, shadow=True):
        """半透明玻璃片：淡阴影 + 浅色调填充 + 上白下深的边缘光。"""
        lt, md, dk = PAL[hue]
        x0, y0, x1, y1 = box
        if shadow:
            sh = self.lin(0, y0, 0, y1 + 1, [(0, '#0B1A33', 0.0), (1, '#0B1A33', 0.30 * strength)])
            self.add('<g transform="translate(0 0.75)">' + shape('fill="%s"' % sh) + '</g>')
        fill = self.lin(x0, y0, x1, y1, [(0, '#FFFFFF', 0.92 * strength), (0.5, lt, 0.62 * strength),
                                         (1, md, 0.42 * strength)])
        self.add(shape(f'fill="{fill}"'))
        rim = self.lin(x0, y0, x1 * 0.4 + x0 * 0.6, y1, [(0, '#FFFFFF', 1.0), (0.55, '#FFFFFF', 0.35),
                                                         (1, dk, 0.55)])
        self.add(shape(f'fill="none" stroke="{rim}" stroke-width="0.8"'))

    def shine(self, d, y0, y1, a=0.75):
        """镜面高光：白色自上而下渐隐的路径。"""
        f = self.lin(0, y0, 0, y1, [(0, '#FFFFFF', a), (1, '#FFFFFF', 0.0)])
        self.add(f'<path d="{d}" fill="{f}"/>')

    def svg(self):
        return ('<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" fill="none">'
                f'<defs>{"".join(self.defs)}</defs>{"".join(self.body)}</svg>')


# ── 形状助手：返回接受属性串的闭包 ────────────────────────────────────────────────────
def R(x, y, w, h, r):
    return lambda a: f'<rect x="{x:g}" y="{y:g}" width="{w:g}" height="{h:g}" rx="{r:g}" {a}/>'


def C(cx, cy, r):
    return lambda a: f'<circle cx="{cx:g}" cy="{cy:g}" r="{r:g}" {a}/>'


def E(cx, cy, rx, ry):
    return lambda a: f'<ellipse cx="{cx:g}" cy="{cy:g}" rx="{rx:g}" ry="{ry:g}" {a}/>'


def P(d, extra=''):
    return lambda a: f'<path d="{d}" {extra} {a}/>'


def rr_path(x, y, w, h, r):
    """圆角矩形的路径字符串（给高光等需要 path 的地方）。"""
    return (f'M{x + r:g} {y:g}H{x + w - r:g}A{r:g} {r:g} 0 0 1 {x + w:g} {y + r:g}V{y + h - r:g}'
            f'A{r:g} {r:g} 0 0 1 {x + w - r:g} {y + h:g}H{x + r:g}A{r:g} {r:g} 0 0 1 {x:g} {y + h - r:g}'
            f'V{y + r:g}A{r:g} {r:g} 0 0 1 {x + r:g} {y:g}Z')


def white(i, shape, a=0.96):
    f = i.lin(0, 4, 0, 20, [(0, '#FFFFFF', a), (1, '#EAF2FF', a * 0.9)])
    i.add(shape(f'fill="{f}"'))


def stroke_white(i, d, w, a=0.96):
    i.add(f'<path d="{d}" stroke="#FFFFFF" stroke-opacity="{a:g}" stroke-width="{w:g}" '
          f'stroke-linecap="round" stroke-linejoin="round" fill="none"/>')


def stroke_hue(i, d, hue, w, box=(3, 3, 21, 21)):
    lt, md, dk = PAL[hue]
    g = i.lin(box[0], box[1], box[2], box[3], [(0, md, 1), (1, dk, 1)])
    i.add(f'<path d="{d}" stroke="{g}" stroke-width="{w:g}" stroke-linecap="round" stroke-linejoin="round" '
          f'fill="none"/>')


# ── 图标 ─────────────────────────────────────────────────────────────────────────────
ICONS = []  # (enum 名, 文件名, Segoe Fluent 字形, 说明, 构建函数)


def icon(enum, file, glyphs, note):
    def deco(fn):
        ICONS.append((enum, file, glyphs, note, fn))
        return fn
    return deco


@icon('Folder', 'folder', [0xE8B7], '文件夹（可按强调色着色）')
def _folder(i):
    back = P('M2.6 7.1C2.6 5.5 3.9 4.2 5.5 4.2H9.1C9.8 4.2 10.4 4.5 10.9 5L12.5 6.6H18.5C20.1 6.6 21.4 7.9 '
             '21.4 9.5V16.8C21.4 18.4 20.1 19.7 18.5 19.7H5.5C3.9 19.7 2.6 18.4 2.6 16.8Z')
    i.solid(back, 'accent', (2.6, 4.2, 21.4, 19.7))
    front = R(2.6, 9.0, 18.8, 10.9, 2.6)
    i.glass(front, 'accent', (2.6, 9.0, 21.4, 19.9))
    i.shine('M4.6 9.9H19.4C19.9 9.9 20.2 10.1 20.3 10.4C17.5 11.2 9 11.6 3.8 11.3C3.7 10.5 4 9.9 4.6 9.9Z', 9.9, 11.6)


@icon('Desktop', 'desktop', [0xE7F4], '桌面')
def _desktop(i):
    i.glass(P('M9.6 16.6H14.4L15 20.2H9Z'), 'graphite', (9, 16.6, 15, 20.2), 0.9)
    i.glass(R(6.8, 19.4, 10.4, 1.9, 0.95), 'graphite', (6.8, 19.4, 17.2, 21.3), 0.9)
    i.solid(R(2.2, 3.6, 19.6, 13.6, 2.6), 'sky', (2.2, 3.6, 21.8, 17.2))
    i.glass(R(3.7, 5.1, 16.6, 10.6, 1.5), 'sky', (3.7, 5.1, 20.3, 15.7), 0.55, shadow=False)
    i.shine('M5.2 5.9H13.2L7.6 14.9H5.2C4.8 14.9 4.5 14.6 4.5 14.2V6.6C4.5 6.2 4.8 5.9 5.2 5.9Z', 5.9, 14.9, 0.55)


@icon('Pc', 'pc', [0xE977], '此电脑（显示器 + 主机）')
def _pc(i):
    i.solid(R(1.8, 4.2, 14.4, 10.6, 2.2), 'blue', (1.8, 4.2, 16.2, 14.8))
    i.solid(R(7.0, 15.6, 4.2, 1.4, 0.7), 'graphite', (7, 15.6, 11.2, 17), rim=False)
    i.solid(R(4.6, 17.4, 9, 1.8, 0.9), 'graphite', (4.6, 17.4, 13.6, 19.2), rim=False)
    i.shine('M4 5.4H10L5.6 13.4H4C3.5 13.4 3.2 13.1 3.2 12.6V6.2C3.2 5.7 3.5 5.4 4 5.4Z', 5.4, 13.4, 0.5)
    tower = R(13.6, 6.2, 8.6, 14.4, 2.2)
    i.glass(tower, 'graphite', (13.6, 6.2, 22.2, 20.6))
    i.add('<rect x="15.6" y="8.6" width="4.6" height="1.2" rx="0.6" fill="#556173" fill-opacity="0.55"/>')
    i.add('<rect x="15.6" y="10.8" width="4.6" height="1.2" rx="0.6" fill="#556173" fill-opacity="0.35"/>')
    i.add('<circle cx="17.9" cy="17.3" r="1.05" fill="#34C759"/>')


@icon('Drive', 'drive', [0xE7F1], '磁盘驱动器')
def _drive(i):
    i.solid(P('M6.4 5.2H17.6C18.5 5.2 19.3 5.8 19.6 6.6L21.4 12.2H2.6L4.4 6.6C4.7 5.8 5.5 5.2 6.4 5.2Z'),
            'teal', (2.6, 5.2, 21.4, 12.2))
    body = R(2.4, 11.0, 19.2, 8.4, 2.6)
    i.glass(body, 'teal', (2.4, 11, 21.6, 19.4))
    i.add('<rect x="5" y="14.6" width="8" height="1.3" rx="0.65" fill="#0A8A84" fill-opacity="0.45"/>')
    i.add('<circle cx="17.8" cy="15.2" r="1.25" fill="#34C759"/>')
    i.add('<circle cx="17.5" cy="14.9" r="0.45" fill="#FFFFFF" fill-opacity="0.85"/>')


@icon('Downloads', 'arrow_square_down', [0xE896], '下载')
def _downloads(i):
    i.solid(R(2.6, 2.6, 18.8, 18.8, 5.2), 'blue', (2.6, 2.6, 21.4, 21.4))
    i.shine('M7.4 3.6H16.6C18.6 3.6 20.2 5 20.4 7C15.2 8.3 8.8 8.3 3.6 7.2C3.8 5.1 5.4 3.6 7.4 3.6Z', 3.6, 8.3, 0.6)
    arrow = P('M10.7 6.4H13.3V12.6L15.6 10.3L17.4 12.1L12 17.5L6.6 12.1L8.4 10.3L10.7 12.6Z', 'stroke-linejoin="round"')
    i.glass(arrow, 'blue', (6.6, 6.4, 17.4, 17.5), 1.15)


@icon('Documents', 'document_text', [0xE7C3], '文档')
def _documents(i):
    i.solid(P('M8.2 2.2H15.4L19.6 6.4V16.6C19.6 17.9 18.5 19 17.2 19H8.2C6.9 19 5.8 17.9 5.8 16.6V4.6C5.8 3.3 '
              '6.9 2.2 8.2 2.2Z'), 'blue', (5.8, 2.2, 19.6, 19))
    page = P('M6.6 5H13.4L18.2 9.8V19.4C18.2 20.7 17.1 21.8 15.8 21.8H6.6C5.3 21.8 4.2 20.7 4.2 19.4V7.4C4.2 6.1 5.3 '
             '5 6.6 5Z')
    i.glass(page, 'blue', (4.2, 5, 18.2, 21.8))
    i.add('<path d="M13.4 5V8.2C13.4 9.1 14.1 9.8 15 9.8H18.2" fill="#FFFFFF" fill-opacity="0.75" stroke="#FFFFFF" '
          'stroke-width="0.6" stroke-linejoin="round"/>')
    for y, w in ((12.6, 7.6), (15.2, 7.6), (17.8, 5)):
        stroke_hue(i, f'M7.2 {y:g}H{7.2 + w:g}', 'blue', 1.5, (7, 12, 15, 18))


@icon('Pictures', 'image', [0xE91B], '图片')
def _pictures(i):
    i.solid(R(2.4, 3.4, 19.2, 17.2, 4.2), 'sky', (2.4, 3.4, 21.6, 20.6))
    i.add('<circle cx="16.4" cy="8.4" r="2.2" fill="#FFD84A"/>')
    i.add('<circle cx="15.8" cy="7.8" r="0.8" fill="#FFFFFF" fill-opacity="0.8"/>')
    i.solid(P('M2.4 16.6L8.4 10.4C9.1 9.7 10.2 9.7 10.9 10.4L17.2 16.9L18.4 15.8C19 15.2 20 15.2 20.6 15.8L21.6 '
              '16.8V16.4C21.6 18.7 19.7 20.6 17.4 20.6H6.6C4.3 20.6 2.4 18.7 2.4 16.4Z'), 'blue', (2.4, 9.9, 21.6, 20.6),
            rim=False)
    hill = P('M2.4 18.8L7.7 13.6C8.4 12.9 9.5 12.9 10.2 13.6L16.6 20H6C4 20 2.4 18.9 2.4 18.8Z')
    i.glass(hill, 'sky', (2.4, 13, 16.6, 20.6), 0.9, shadow=False)
    i.shine('M6.6 4.4H17.4C19 4.4 20.3 5.4 20.6 6.8C15 7.6 9 7.5 3.4 6.8C3.8 5.4 5.1 4.4 6.6 4.4Z', 4.4, 7.6, 0.55)


@icon('Videos', 'video', [0xE714], '视频')
def _videos(i):
    i.solid(P('M15 10.2L20.2 6.9C20.9 6.5 21.8 7 21.8 7.8V16.2C21.8 17 20.9 17.5 20.2 17.1L15 13.8Z'), 'purple',
            (15, 6.6, 21.8, 17.4))
    body = R(2.2, 5.4, 14.6, 13.2, 3.4)
    i.solid(body, 'pink', (2.2, 5.4, 16.8, 18.6))
    i.shine('M5.6 6.4H13.4C14.6 6.4 15.6 7.2 15.8 8.4C11.6 9.3 7.2 9.3 3.2 8.6C3.4 7.3 4.4 6.4 5.6 6.4Z', 6.4, 9.3, 0.55)
    lens = R(4.6, 12.6, 6.4, 3.4, 1.7)
    i.glass(lens, 'pink', (4.6, 12.6, 11, 16), 1.0)
    i.add('<circle cx="13.2" cy="14.3" r="1.1" fill="#FFFFFF" fill-opacity="0.9"/>')


@icon('Music', 'headphones', [0xE8D6], '音乐（耳机）')
def _music(i):
    stroke_hue(i, 'M4.6 15V12.2C4.6 8.1 7.9 4.8 12 4.8S19.4 8.1 19.4 12.2V15', 'graphite', 2.1, (4, 4, 20, 15))
    i.add('<path d="M5.4 11C5.9 7.9 8.5 5.6 11.6 5.4" stroke="#FFFFFF" stroke-opacity="0.7" stroke-width="0.6" '
          'stroke-linecap="round" fill="none"/>')
    i.solid(R(2.6, 12.2, 5.6, 8.6, 2.6), 'pink', (2.6, 12.2, 8.2, 20.8))
    i.solid(R(15.8, 12.2, 5.6, 8.6, 2.6), 'pink', (15.8, 12.2, 21.4, 20.8))
    i.glass(R(5.6, 13.2, 3.6, 6.6, 1.8), 'pink', (5.6, 13.2, 9.2, 19.8), 1.0)
    i.glass(R(14.8, 13.2, 3.6, 6.6, 1.8), 'pink', (14.8, 13.2, 18.4, 19.8), 1.0)


STAR = ('M12 2.6L14.7 8.1L20.7 9L16.35 13.25L17.4 19.25L12 16.4L6.6 19.25L7.65 13.25L3.3 9L9.3 8.1Z')


def star_path(cx, cy, s, dy=0.0):
    pts = [(12, 2.6), (14.7, 8.1), (20.7, 9), (16.35, 13.25), (17.4, 19.25), (12, 16.4), (6.6, 19.25), (7.65, 13.25),
           (3.3, 9), (9.3, 8.1)]
    q = [(cx + (x - 12) * s, cy + (y - 11.4) * s + dy) for x, y in pts]
    return 'M' + 'L'.join(f'{x:.2f} {y:.2f}' for x, y in q) + 'Z'


@icon('Star', 'star', [0xE735], '收藏（星标）')
def _star(i):
    i.solid(P(STAR, 'stroke-linejoin="round"'), 'amber', (3.3, 2.6, 20.7, 19.25))
    i.glass(P(star_path(12, 11.4, 0.5, -0.2), 'stroke-linejoin="round"'), 'amber', (8, 6.5, 16, 15), 1.0)


@icon('History', 'history', [0xE823, 0xE81C], '最近使用（历史）')
def _history(i):
    # 逆时针箭头环：缺口在左上，箭头指向缺口（往回走）。
    stroke_hue(i, 'M8 5.07A8 8 0 1 1 5.07 8', 'indigo', 2.4, (3, 3, 21, 21))
    i.add('<path d="M6.3 4.1L7.4 3.5L9.5 7L8.4 7.4Z" fill="#3A3FD0"/>')
    i.add('<path d="M5.6 3.9L9.9 2.9L8.9 7.6Z" fill="#3A3FD0" stroke="#3A3FD0" stroke-width="0.6" '
          'stroke-linejoin="round"/>')
    i.solid(C(12, 12, 5.9), 'indigo', (6.1, 6.1, 17.9, 17.9))
    i.glass(C(12, 12, 4.6), 'indigo', (7.4, 7.4, 16.6, 16.6), 0.95, shadow=False)
    i.add('<path d="M12 9.4V12.3L13.9 13.6" stroke="#3A3FD0" stroke-width="1.5" stroke-linecap="round" '
          'stroke-linejoin="round" fill="none"/>')


@icon('RecycleBin', 'recycle', [0xE75C], '回收站')
def _recycle(i):
    i.solid(P('M5.2 7.6H18.8L17.6 19.4C17.5 20.6 16.5 21.6 15.2 21.6H8.8C7.5 21.6 6.5 20.6 6.4 19.4Z'), 'teal',
            (5.2, 7.6, 18.8, 21.6))
    i.glass(R(3.4, 4.4, 17.2, 3.8, 1.9), 'teal', (3.4, 4.4, 20.6, 8.2))
    i.glass(R(9.4, 2.4, 5.2, 2.6, 1.2), 'teal', (9.4, 2.4, 14.6, 5), 0.8, shadow=False)
    # 回收箭头：三段白色弧箭头
    stroke_white(i, 'M10.2 12.4L11.2 10.8C11.6 10.2 12.4 10.2 12.8 10.8L13.6 12.1', 1.25)
    stroke_white(i, 'M14.6 14.2L15.3 15.5C15.6 16.1 15.2 16.8 14.5 16.8H13', 1.25)
    stroke_white(i, 'M11 16.8H9.5C8.8 16.8 8.4 16.1 8.7 15.5L9.4 14.3', 1.25)
    i.add('<path d="M13.1 11L14.3 12.6L12.4 12.8Z" fill="#FFFFFF"/>')


@icon('Delete', 'delete', [0xE74D], '删除')
def _delete(i):
    i.solid(P('M5.4 7.6H18.6L17.5 19.2C17.4 20.5 16.3 21.6 14.9 21.6H9.1C7.7 21.6 6.6 20.5 6.5 19.2Z'), 'red',
            (5.4, 7.6, 18.6, 21.6))
    i.glass(R(3.4, 4.4, 17.2, 3.8, 1.9), 'red', (3.4, 4.4, 20.6, 8.2))
    i.glass(R(9.4, 2.4, 5.2, 2.6, 1.2), 'red', (9.4, 2.4, 14.6, 5), 0.8, shadow=False)
    stroke_white(i, 'M10.2 11.4V17.8', 1.5, 0.9)
    stroke_white(i, 'M13.8 11.4V17.8', 1.5, 0.9)


@icon('Network', 'globe', [0xE968], '网络（地球）')
def _network(i):
    i.solid(C(12, 12, 9.4), 'blue', (2.6, 2.6, 21.4, 21.4))
    for d in ('M12 2.8C9.4 5.4 8.2 8.6 8.2 12S9.4 18.6 12 21.2', 'M12 2.8C14.6 5.4 15.8 8.6 15.8 12S14.6 18.6 12 21.2',
              'M3 12H21', 'M4.4 7.4H19.6', 'M4.4 16.6H19.6', 'M12 2.8V21.2'):
        i.add(f'<path d="{d}" stroke="#FFFFFF" stroke-opacity="0.55" stroke-width="0.95" fill="none" '
              'stroke-linecap="round"/>')
    i.shine('M6.2 6C8.8 3.6 12.8 2.9 16 4.3C12.4 5 8.8 7 6.6 9.8C5.8 8.6 5.6 7.2 6.2 6Z', 3.4, 9.8, 0.7)


@icon('VisualSearch', 'search_visual', [0xE721], '视觉搜索（取景框）')
def _search_visual(i):
    for d in ('M3.4 8.6V6.4C3.4 4.7 4.7 3.4 6.4 3.4H8.6', 'M15.4 3.4H17.6C19.3 3.4 20.6 4.7 20.6 6.4V8.6',
              'M20.6 15.4V17.6C20.6 19.3 19.3 20.6 17.6 20.6H15.4', 'M8.6 20.6H6.4C4.7 20.6 3.4 19.3 3.4 17.6V15.4'):
        stroke_hue(i, d, 'sky', 2.2)
    i.add('<circle cx="7.6" cy="7.6" r="1.25" fill="#22C3F0"/>')
    i.solid(C(12.8, 12.8, 4.3), 'blue', (8.5, 8.5, 17.1, 17.1))
    i.glass(C(12.2, 12.2, 2.2), 'blue', (10, 10, 14.4, 14.4), 0.9, shadow=False)


@icon('Search', 'search', [], '搜索（地址栏）')
def _search(i):
    stroke_hue(i, 'M15.8 15.8L20.4 20.4', 'blue', 3.0)
    i.glass(C(10.4, 10.4, 6.4), 'sky', (4, 4, 16.8, 16.8), 0.8)
    stroke_hue(i, 'M10.4 3.6A6.8 6.8 0 1 1 10.39 3.6Z', 'sky', 2.2, (3.6, 3.6, 17.2, 17.2))
    i.add('<path d="M6.6 9.2C7.1 7.4 8.6 6.2 10.4 6" stroke="#FFFFFF" stroke-width="1.3" stroke-linecap="round" '
          'fill="none" stroke-opacity="0.95"/>')


@icon('Tag', 'tag', [0xE8EC], '标签')
def _tag(i):
    i.solid(P('M3 5.2V10.6C3 11.4 3.3 12.1 3.9 12.7L11.3 20.1C12.5 21.3 14.5 21.3 15.7 20.1L20.1 15.7C21.3 14.5 21.3 '
              '12.5 20.1 11.3L12.7 3.9C12.1 3.3 11.4 3 10.6 3H5.2C4 3 3 4 3 5.2Z'), 'orange', (3, 3, 21, 21))
    i.glass(C(7.8, 7.8, 2.1), 'orange', (5.7, 5.7, 9.9, 9.9), 1.1)
    i.shine('M5.4 3.9H10.4C11 3.9 11.6 4.1 12 4.5L14.6 7.1C11 7.4 7.2 9.6 4 12.4V5.4C4 4.6 4.6 3.9 5.4 3.9Z', 3.9,
            12.4, 0.45)


@icon('Copy', 'copy', [0xE8C8, 0xE8EF], '复制')
def _copy(i):
    i.solid(R(8.4, 2.4, 13.2, 14.6, 3), 'blue', (8.4, 2.4, 21.6, 17))
    i.glass(R(2.6, 7.0, 13.2, 14.6, 3), 'blue', (2.6, 7, 15.8, 21.6))


@icon('Cut', 'cut', [0xE8C6], '剪切')
def _cut(i):
    stroke_hue(i, 'M8.6 15.6L17.2 3.4', 'graphite', 2.0, (8, 3, 18, 16))
    stroke_hue(i, 'M15.4 15.6L6.8 3.4', 'blue', 2.0, (6, 3, 16, 16))
    for cx in (7.2, 16.8):
        i.solid(C(cx, 17.6, 3.6), 'blue', (cx - 3.6, 14, cx + 3.6, 21.2))
        i.glass(C(cx, 17.6, 2.0), 'blue', (cx - 2, 15.6, cx + 2, 19.6), 1.0, shadow=False)
    i.add('<circle cx="12" cy="11.2" r="1" fill="#FFFFFF" stroke="#556173" stroke-width="0.6"/>')


@icon('Paste', 'clipboard_paste', [0xE77F], '粘贴')
def _paste(i):
    i.solid(R(3.4, 4.2, 14, 17.4, 3), 'blue', (3.4, 4.2, 17.4, 21.6))
    i.glass(R(9.2, 9.4, 11.8, 12.6, 2.6), 'blue', (9.2, 9.4, 21, 22))
    for y in (13.4, 16, 18.6):
        stroke_hue(i, f'M12 {y:g}H{18.2 if y < 18 else 16:g}', 'blue', 1.3, (11, 13, 18, 19))
    i.solid(R(6.6, 2.4, 7.6, 3.6, 1.8), 'amber', (6.6, 2.4, 14.2, 6))


@icon('Rename', 'rename', [0xE8AC], '重命名')
def _rename(i):
    i.glass(R(2.4, 6.4, 19.2, 11.2, 3.2), 'blue', (2.4, 6.4, 21.6, 17.6), 0.85)
    for y in (12,):
        stroke_hue(i, f'M5.6 {y:g}H11.6', 'blue', 1.6, (5, 11, 12, 13))
    i.solid(R(14.6, 4.2, 2.6, 15.6, 1.3), 'blue', (14.6, 4.2, 17.2, 19.8), rim=False)
    i.solid(R(12.4, 2.6, 7, 2.4, 1.2), 'blue', (12.4, 2.6, 19.4, 5), rim=False)
    i.solid(R(12.4, 19, 7, 2.4, 1.2), 'blue', (12.4, 19, 19.4, 21.4), rim=False)


@icon('Apps', 'apps', [0xE8A9], '应用')
def _apps(i):
    i.solid(R(2.8, 2.8, 8, 8, 2.4), 'blue', (2.8, 2.8, 10.8, 10.8))
    i.solid(R(2.8, 13.2, 8, 8, 2.4), 'purple', (2.8, 13.2, 10.8, 21.2))
    i.solid(R(13.2, 13.2, 8, 8, 2.4), 'teal', (13.2, 13.2, 21.2, 21.2))
    i.glass(P('M17.2 2.2L22.2 7.2L17.2 12.2L12.2 7.2Z', 'stroke-linejoin="round"'), 'sky', (12.2, 2.2, 22.2, 12.2), 1.1)


@icon('Workspace', 'workspace', [0xF5BE], '工作区')
def _workspace(i):
    i.solid(R(2.4, 3.4, 19.2, 17.2, 3.4), 'indigo', (2.4, 3.4, 21.6, 20.6))
    i.add('<circle cx="5.4" cy="6.2" r="0.85" fill="#FFFFFF" fill-opacity="0.9"/>')
    i.add('<circle cx="8" cy="6.2" r="0.85" fill="#FFFFFF" fill-opacity="0.7"/>')
    i.glass(R(4.4, 8.8, 5.6, 9.8, 1.6), 'indigo', (4.4, 8.8, 10, 18.6), 1.0)
    i.glass(R(11.6, 8.8, 8, 4.2, 1.6), 'indigo', (11.6, 8.8, 19.6, 13), 1.0)
    i.glass(R(11.6, 14.4, 8, 4.2, 1.6), 'indigo', (11.6, 14.4, 19.6, 18.6), 0.75)


def _panel_base(i):
    i.glass(R(2.2, 4.0, 19.6, 16, 3.4), 'sky', (2.2, 4, 21.8, 20), 0.7)
    i.solid(R(13.8, 5.6, 6.4, 12.8, 2), 'blue', (13.8, 5.6, 20.2, 18.4))


@icon('PanelRight', 'panel_right', [0xE8A0], '打开右侧面板')
def _panel_right(i):
    _panel_base(i)


@icon('PanelRightClose', 'panel_right_contract', [0xE89F], '收起右侧面板')
def _panel_right_close(i):
    _panel_base(i)
    stroke_hue(i, 'M5.4 12H11.2M8.8 9.4L11.4 12L8.8 14.6', 'amber', 1.8, (5, 9, 12, 15))


@icon('AddCircle', 'add_circle', [0xE710], '新建（加号）')
def _add_circle(i):
    i.solid(C(12, 12, 9.4), 'green', (2.6, 2.6, 21.4, 21.4))
    i.shine('M6.2 6C8.8 3.6 12.8 2.9 16 4.3C12.4 5 8.8 7 6.6 9.8C5.8 8.6 5.6 7.2 6.2 6Z', 3.4, 9.8, 0.65)
    i.glass(P('M10.8 6.8H13.2V10.8H17.2V13.2H13.2V17.2H10.8V13.2H6.8V10.8H10.8Z', 'stroke-linejoin="round"'), 'green',
            (6.8, 6.8, 17.2, 17.2), 1.2)


# ── 输出 ─────────────────────────────────────────────────────────────────────────────
def build():
    out = []
    for enum, file, glyphs, note, fn in ICONS:
        i = Icon(file)
        fn(i)
        out.append((enum, file, glyphs, note, i.svg()))
    return out


def cxx_str(s):
    return s.replace('\\', '\\\\').replace('"', '\\"')


def main():
    root = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')
    icons = build()
    adir = os.path.join(root, 'assets', 'glass-icons')
    os.makedirs(adir, exist_ok=True)
    for _, file, _, _, svg in icons:
        with open(os.path.join(adir, file + '.svg'), 'w', encoding='utf-8', newline='\n') as f:
            f.write(svg + '\n')
    acc = PAL['accent']
    h = ['// lg/GlassIcons.h —— 液态玻璃彩色图标：文件夹、位置、驱动器与常用命令的全彩图标（24×24 SVG）。',
         '// 由 tools/genglassicons.py 生成，勿手改；源文件在 assets/glass-icons/*.svg，可直接用于设计稿或其他程序。',
         '//   材质     饱和色本体 + 半透明玻璃片（边缘光、悬浮阴影、镜面高光），浅色与深色背景通用',
         '//   绘制     Direct2D SVG（ID2D1DeviceContext5，Windows 10 1703+）；文档按设备与着色缓存，静止时零开销',
         '//   着色     Folder 可传强调色整体换色（文件夹跟随强调色）；其它图标忽略 tint',
         '//   字形映射 GlassIconForGlyph 把 Segoe Fluent 字形（如 Pulse 侧栏的 \\xE8B7）换成对应的玻璃图标',
         '#pragma once', '#include "Core.h"', '#include <cstdint>', '#include <string_view>', '',
         'namespace lg {', '', 'enum class GlassIcon : uint16_t {', '    None,']
    for enum, file, glyphs, note, _ in icons:
        h.append(f'    {enum},  // {note}（{file}.svg）')
    h += ['    Count', '};', '',
          '// 画图标：rect 为当前变换下的 DIP，图标按短边缩放并居中。opacity 0..1。',
          '// 返回是否画出（设备不支持 SVG、icon 无效、rect 为空时返回 false，宿主可回退到字形）。',
          'bool DrawGlassIcon(lg::Painter& painter, GlassIcon icon, const lg::Rect& rect, float opacity = 1.0f);',
          '// 带强调色：只对 Folder 生效（亮 / 中 / 深三档由 tint 推出），其它图标与上面相同。',
          'bool DrawGlassIcon(lg::Painter& painter, GlassIcon icon, const lg::Rect& rect, lg::Color tint,',
          '                   float opacity = 1.0f);',
          '',
          '// 文件名（不含 .svg，如 "folder"）；None / 越界返回空。',
          'std::string_view GlassIconName(GlassIcon icon) noexcept;',
          '// 内嵌的 SVG 源（UTF-8，与 assets/glass-icons/<名>.svg 相同）。',
          'std::string_view GlassIconSvg(GlassIcon icon) noexcept;',
          '// 按文件名查找；找不到返回 None。',
          'GlassIcon GlassIconFromName(std::string_view name) noexcept;',
          '// Segoe Fluent Icons 字形 → 玻璃图标；没有对应时返回 None。',
          'GlassIcon GlassIconForGlyph(wchar_t glyph) noexcept;',
          '', '} // namespace lg', '']
    os.makedirs(os.path.join(root, 'include', 'lg'), exist_ok=True)
    with open(os.path.join(root, 'include', 'lg', 'GlassIcons.h'), 'w', encoding='utf-8', newline='\n') as f:
        f.write('\n'.join(h))
    c = ['// glass_icons_data.inc —— 由 tools/genglassicons.py 生成，勿手改。',
         '// { 名称, SVG 源, 对应的 Segoe Fluent 字形（0 结尾，最多 3 个） }，顺序与 lg::GlassIcon 一致（下标 0 = None）。',
         f'// 强调色占位：亮 {acc[0]} 中 {acc[1]} 深 {acc[2]}（DrawGlassIcon 的 tint 替换它们）。',
         '{nullptr, nullptr, {0, 0, 0, 0}},']
    for enum, file, glyphs, note, svg in icons:
        g = ', '.join(f'0x{x:04X}' for x in glyphs[:3])
        g = (g + ', ' if g else '') + '0'
        c.append(f'{{"{file}", "{cxx_str(svg)}", {{{g}}}}},  // {enum}')
    with open(os.path.join(root, 'src', 'engine', 'glass_icons_data.inc'), 'w', encoding='utf-8', newline='\n') as f:
        f.write('\n'.join(c) + '\n')
    with open(os.path.join(root, 'src', 'engine', 'glass_icons_accent.inc'), 'w', encoding='utf-8', newline='\n') as f:
        f.write('// glass_icons_accent.inc —— 由 tools/genglassicons.py 生成：文件夹强调色占位（亮, 中, 深）。\n'
                f'"{acc[0]}", "{acc[1]}", "{acc[2]}"\n')
    print(len(icons), 'icons')


if __name__ == '__main__':
    main()
