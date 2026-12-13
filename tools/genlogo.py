"""LiquidGlassUI 标志生成器：输出 docs/logo.svg（大图）与 docs/logo-small.svg（16–32 px 用）。
用法：python tools/genlogo.py（需要 numpy、scikit-image；只在改标志时运行，不参与构建）。
app.ico 由两张图渲染后合成：16/20/24/32 取 small，其余取大图。"""
import math, os
OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'docs')
# ---- 超椭圆圆角方块（macOS 式连续圆角）----
def squircle(cx,cy,half,n=5.0,steps=96):
    pts=[]
    for i in range(steps):
        t=2*math.pi*i/steps
        c,s=math.cos(t),math.sin(t)
        x=cx+half*math.copysign(abs(c)**(2/n),c); y=cy+half*math.copysign(abs(s)**(2/n),s)
        pts.append((x,y))
    return smooth(pts)
# ---- 两颗液滴的等势面（metaball，紧支撑核 (1-d²/R²)²，颈部圆润不尖）----
C=[((198,306),100),((344,180),60)]
K=1.7
T=(1-1/K**2)**2
def field(x,y):
    import numpy as np
    v=0
    for (cx,cy),r in C:
        R=r*K; d2=((x-cx)**2+(y-cy)**2)/(R*R)
        v=v+np.clip(1-d2,0,None)**2
    return v
def blob():
    import numpy as np
    from skimage import measure
    ys,xs=np.mgrid[0:512:0.5,0:512:0.5]
    F=field(xs,ys)
    cs=measure.find_contours(F,T)
    c=max(cs,key=len)
    pts=[(x*0.5,y*0.5) for y,x in c]
    # 均匀抽稀到 ~140 点
    step=max(1,len(pts)//140)
    pts=pts[::step]
    if pts[0]==pts[-1]: pts=pts[:-1]
    return smooth(pts)
def smooth(p):
    # 闭合 Catmull-Rom → 三次贝塞尔
    n=len(p); d="M%.2f %.2f"%p[0]
    for i in range(n):
        p0,p1,p2,p3=p[i-1],p[i],p[(i+1)%n],p[(i+2)%n]
        c1=(p1[0]+(p2[0]-p0[0])/6,p1[1]+(p2[1]-p0[1])/6); c2=(p2[0]-(p3[0]-p1[0])/6,p2[1]-(p3[1]-p1[1])/6)
        d+=" C%.1f %.1f %.1f %.1f %.1f %.1f"%(c1+c2+p2)
    return d+"Z"
tile=squircle(256,256,224)
drop=blob()
svg=f'''<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 512 512" width="512" height="512">
  <title>LiquidGlassUI</title>
  <!-- LiquidGlassUI 标志：深蓝玻璃方块里，两颗液态玻璃融成一滴（等势面 metaball）。
       液滴里是被折射、放大的背景色斑；左上受光、右下背光；边缘一圈细色散。 -->
  <defs>
    <linearGradient id="bg" x1="0.1" y1="0" x2="0.9" y2="1">
      <stop offset="0" stop-color="#2a6dff"/>
      <stop offset="0.55" stop-color="#1238a8"/>
      <stop offset="1" stop-color="#0a1440"/>
    </linearGradient>
    <radialGradient id="glowA" cx="0.5" cy="0.5" r="0.5">
      <stop offset="0" stop-color="#5ee7ff" stop-opacity="0.95"/>
      <stop offset="1" stop-color="#5ee7ff" stop-opacity="0"/>
    </radialGradient>
    <radialGradient id="glowB" cx="0.5" cy="0.5" r="0.5">
      <stop offset="0" stop-color="#b57bff" stop-opacity="0.9"/>
      <stop offset="1" stop-color="#b57bff" stop-opacity="0"/>
    </radialGradient>
    <radialGradient id="glowC" cx="0.5" cy="0.5" r="0.5">
      <stop offset="0" stop-color="#ff8ac8" stop-opacity="0.7"/>
      <stop offset="1" stop-color="#ff8ac8" stop-opacity="0"/>
    </radialGradient>
    <linearGradient id="tileSheen" x1="0" y1="0" x2="0" y2="1">
      <stop offset="0" stop-color="#ffffff" stop-opacity="0.22"/>
      <stop offset="0.35" stop-color="#ffffff" stop-opacity="0"/>
    </linearGradient>
    <linearGradient id="body" x1="0.15" y1="0.1" x2="0.85" y2="0.95">
      <stop offset="0" stop-color="#ffffff" stop-opacity="0.34"/>
      <stop offset="0.5" stop-color="#ffffff" stop-opacity="0.08"/>
      <stop offset="1" stop-color="#ffffff" stop-opacity="0.16"/>
    </linearGradient>
    <linearGradient id="rim" x1="0.1" y1="0.05" x2="0.9" y2="0.95">
      <stop offset="0" stop-color="#ffffff" stop-opacity="0.95"/>
      <stop offset="0.45" stop-color="#ffffff" stop-opacity="0.15"/>
      <stop offset="0.75" stop-color="#ffffff" stop-opacity="0.05"/>
      <stop offset="1" stop-color="#ffffff" stop-opacity="0.55"/>
    </linearGradient>
    <path id="tile" d="{tile}"/>
    <path id="drop" d="{drop}"/>
    <clipPath id="tileClip"><use href="#tile"/></clipPath>
    <clipPath id="dropClip"><use href="#drop"/></clipPath>
    <filter id="soft" x="-30%" y="-30%" width="160%" height="160%"><feGaussianBlur stdDeviation="14"/></filter>
    <filter id="blur6" x="-30%" y="-30%" width="160%" height="160%"><feGaussianBlur stdDeviation="6"/></filter>
    <filter id="blur3" x="-30%" y="-30%" width="160%" height="160%"><feGaussianBlur stdDeviation="3"/></filter>
    <filter id="blur1" x="-30%" y="-30%" width="160%" height="160%"><feGaussianBlur stdDeviation="1.2"/></filter>
    <!-- 背景色斑：方块和液滴共用；液滴里放大、偏移后再画一次 = 折射 -->
    <g id="scene">
      <rect x="0" y="0" width="512" height="512" fill="url(#bg)"/>
      <circle cx="372" cy="356" r="150" fill="url(#glowB)"/>
      <circle cx="150" cy="150" r="140" fill="url(#glowA)"/>
      <circle cx="300" cy="430" r="110" fill="url(#glowC)"/>
    </g>
  </defs>

  <g clip-path="url(#tileClip)">
    <use href="#scene"/>
    <use href="#tile" fill="url(#tileSheen)"/>
    <!-- 液滴落在玻璃上的影子 -->
    <use href="#drop" transform="translate(10 22)" fill="#020820" opacity="0.45" filter="url(#soft)"/>
    <!-- 液滴：折射的背景（球透镜：倒像、缩小 0.82） -->
    <g clip-path="url(#dropClip)">
      <use href="#scene" transform="translate(236 262) rotate(180) scale(0.82) translate(-236 -262)"/>
      <use href="#drop" fill="#ffffff" opacity="0.06"/>
      <use href="#drop" fill="url(#body)"/>
      <!-- 右下背光的厚边：向内的暗环 -->
      <use href="#drop" fill="none" stroke="#04103a" stroke-opacity="0.28" stroke-width="16" filter="url(#blur6)" transform="translate(-3 -4)"/>
      <!-- 左上受光的内缘 -->
      <use href="#drop" fill="none" stroke="#ffffff" stroke-opacity="0.5" stroke-width="10" filter="url(#blur6)" transform="translate(5 7)"/>
    </g>
    <!-- 焦散：光穿过液滴后在背光一侧聚成一弯亮斑 -->
    <g clip-path="url(#dropClip)">
      <ellipse cx="236" cy="372" rx="62" ry="22" transform="rotate(-34 236 372)" fill="#bff6ff" opacity="0.55" filter="url(#blur6)"/>
      <ellipse cx="368" cy="222" rx="28" ry="10" transform="rotate(-40 368 222)" fill="#bff6ff" opacity="0.45" filter="url(#blur3)"/>
    </g>
    <!-- 细色散：青在左上、品红在右下，各偏 1.5 -->
    <use href="#drop" fill="none" stroke="#7ff3ff" stroke-opacity="0.55" stroke-width="1.6" transform="translate(-1.6 -1.2)" filter="url(#blur1)"/>
    <use href="#drop" fill="none" stroke="#ff7ad9" stroke-opacity="0.45" stroke-width="1.6" transform="translate(1.6 1.2)" filter="url(#blur1)"/>
    <!-- 边缘一圈亮线：左上亮、中段淡、右下回光 -->
    <use href="#drop" fill="none" stroke="url(#rim)" stroke-width="2.4"/>
    <!-- 镜面高光：大滴一道弧形长光，小滴一点 -->
    <path d="M124 300 C 124 252, 150 222, 194 212" fill="none" stroke="#ffffff" stroke-width="16" stroke-linecap="round" opacity="0.95" filter="url(#blur3)"/>
    <ellipse cx="330" cy="150" rx="16" ry="9" transform="rotate(-38 330 150)" fill="#ffffff" opacity="0.85" filter="url(#blur3)"/>
  </g>
  <!-- 方块自身的玻璃边 -->
  <use href="#tile" fill="none" stroke="#ffffff" stroke-opacity="0.28" stroke-width="2"/>
</svg>
'''
open(os.path.join(OUT,'logo.svg'),'w',encoding='utf-8',newline='\n').write(svg)
print(len(svg))
# 小尺寸版（16–32 px）：去掉色散与焦散，液滴提亮、亮边加粗，缩小后仍认得出两颗融合的液滴
import re
sm=svg.replace('<title>LiquidGlassUI</title>','<title>LiquidGlassUI (small)</title>')
sm=re.sub(r'    <!-- 焦散.*?</g>\n','',sm,flags=re.S)
sm=re.sub(r'    <!-- 细色散.*?\n(    <use[^\n]*\n){2}','',sm,flags=re.S)
sm=sm.replace('<use href="#drop" fill="#ffffff" opacity="0.06"/>','<use href="#drop" fill="#ffffff" opacity="0.3"/>')
sm=sm.replace('<use href="#drop" fill="none" stroke="url(#rim)" stroke-width="2.4"/>','<use href="#drop" fill="none" stroke="#ffffff" stroke-opacity="0.38" stroke-width="12"/>\n    <use href="#drop" fill="none" stroke="url(#rim)" stroke-width="14"/>')
sm=sm.replace('stroke-width="16" stroke-linecap="round" opacity="0.95" filter="url(#blur3)"','stroke-width="26" stroke-linecap="round" opacity="1"')
sm=sm.replace('rx="16" ry="9"','rx="22" ry="13"')
open(os.path.join(OUT,'logo-small.svg'),'w',encoding='utf-8',newline='\n').write(sm)
print(len(sm))
