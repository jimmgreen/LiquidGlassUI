// lg_wave.hlsl —— Sweep 的波（glass-wave-renderer.ts 的 MAIN_FRAG 逐行移植，ps_4_0）。
// 原作：Distortion Waves 0.1.0 by Jakub Antalik（libraries.dev/waves），MIT License，Copyright (c) 2026 Jakub Antalik。
// 每个像素算一次场：透过鼓起读两张页面（旧页在波前前方，新页在后方）并做渐进模糊，再叠上波前与四边的颜色。
// 坐标：p 是波自己的“点”（CSS px ÷ k），波从上 / 右来时是镜像（网站镜像整张画布）。
// 输入 0..2：旧页 锐利 / 近模糊（7 点）/ 远模糊（style.blur）；3..5：新页同样三张。都是宿主区域的像素图。
// 输出预乘：own = 画布占这个像素多少（floor = 1 时全占），颜色按 over 盖上。

#define D2D_INPUT_COUNT 6
#define D2D_INPUT0_COMPLEX
#define D2D_INPUT1_COMPLEX
#define D2D_INPUT2_COMPLEX
#define D2D_INPUT3_COMPLEX
#define D2D_INPUT4_COMPLEX
#define D2D_INPUT5_COMPLEX
#define D2D_REQUIRES_SCENE_POSITION
#include "d2d1effecthelpers.hlsli"

cbuffer Constants : register(b0) {
    float4 c_size;    // uSize.xy（点），k（CSS px / 点），dpr
    float4 c_flip;    // flipX，flipY，像素宽，像素高
    float4 c_f[5];    // uF[0..19]
    float4 c_flags;   // uContent，uRevealed，uLens，uSame
    float4 c_o1;      // uFloor，uRelease，uAmplitude，uLensWidth
    float4 c_o2;      // uAberration，uBlur，uBlurAhead，uBlurBehind
    float4 c_o3;      // uNear，uPalCount，uLead，uTail
    float4 c_o4;      // uStrength，uRimWidth，uRimSoftness，uCorner
    float4 c_o5;      // uUneven，uPulse，uHairW，uHairO
    float4 c_o6;      // uHairWhite，uRound，0，0
    float4 c_pal[9];  // OKLab
    float4 c_ahead;
    float4 c_behind;
    float4 c_lumps[7];
    float4 c_out;     // 输出矩形（像素，C++ 侧用）
};

static float2 g_scene;
static const float coverZone = 60.0;
static const float PI = 3.14159265;

float Sq(float x) { return x * x; }

float F(int i) {
    float4 v = c_f[i / 4];
    int j = i - (i / 4) * 4;
    return j == 0 ? v.x : (j == 1 ? v.y : (j == 2 ? v.z : v.w));
}

// 点 → 输入像素（反镜像）。
float2 ToPx(float2 s) {
    float2 css = s * c_size.z;
    float2 full = c_size.xy * c_size.z;
    if (c_flip.x > 0.5) css.x = full.x - css.x;
    if (c_flip.y > 0.5) css.y = full.y - css.y;
    return clamp(css * c_size.w, float2(0.5, 0.5), c_flip.zw - 0.5);
}

#define LG_TAP(n, px) InputTexture##n.SampleLevel(InputSampler##n, \
    D2DGetInputCoordinate(n).xy + ((px) - g_scene) * D2DGetInputCoordinate(n).zw, 0.0).rgb

float3 SideC(float2 s, float tn, float tf) {
    float2 px = ToPx(clamp(s, float2(0.5, 0.5), c_size.xy - 0.5));
    float3 col = LG_TAP(0, px);
    if (tn > 0.0) col = lerp(col, LG_TAP(1, px), tn);
    if (tf > 0.0) col = lerp(col, LG_TAP(2, px), tf);
    return col;
}
float3 SideR(float2 s, float tn, float tf) {
    float2 px = ToPx(clamp(s, float2(0.5, 0.5), c_size.xy - 0.5));
    float3 col = LG_TAP(3, px);
    if (tn > 0.0) col = lerp(col, LG_TAP(4, px), tn);
    if (tf > 0.0) col = lerp(col, LG_TAP(5, px), tf);
    return col;
}

static const float3 spectrum[5] = {
    float3(0.571, 0.0, 0.0), float3(0.343, 0.206, 0.0), float3(0.086, 0.588, 0.086), float3(0.0, 0.206, 0.343), float3(0.0, 0.0, 0.571)
};

float3 Lensed(int which, float2 s, float2 split, float tn, float tf) {
    if (dot(split, split) < 0.0625) return which == 0 ? SideC(s, tn, tf) : SideR(s, tn, tf);
    float3 o = float3(0.0, 0.0, 0.0);
    [unroll] for (int i = 0; i < 5; i++) {
        float along = float(i) / 4.0 * 2.0 - 1.0;
        float3 c = which == 0 ? SideC(s + split * along, tn, tf) : SideR(s + split * along, tn, tf);
        o += c * spectrum[i];
    }
    return o;
}

struct Field {
    float d;
    float2 n;
    float2 q;
    float2 raw;
    float g;
};

float HeldAt(float2 p) {
    if (F(16) <= 0.0) return 1.0;
    return smoothstep(F(16) * 0.9, F(16) * 1.8, length(p - float2(F(0), F(1))));
}

Field FieldAt(float2 p) {
    float2 raw = p - float2(F(0), F(1));
    float cs = cos(F(14)), sn = sin(F(14));
    float2 q = float2(cs * raw.x + sn * raw.y, -sn * raw.x + cs * raw.y);
    float spine = F(2), radius = F(3), squash = F(4), time = F(5), swell = F(7);
    float mx = q.x * squash;
    float2 v = float2(max(abs(mx) - spine, 0.0), q.y);
    float l = max(length(v), 1e-3);
    float2 grad = float2(v.x * sign(q.x) * squash, v.y) / l;
    float g = max(length(grad), 1e-3);
    float bend;
    if (F(15) > 0.5) {
        float a = atan2(q.y, q.x);
        bend = 0.62 * sin(2.0 * a + time * 1.1) + 0.38 * sin(3.0 * a - time * 1.5 + 1.7);
    } else {
        float s = mx * 0.0058;
        bend = 0.62 * sin(s + time * 1.1) + 0.38 * sin(s * 2.1 - time * 1.5 + 1.7);
    }
    float2 n = grad / g;
    Field o;
    o.d = (l - radius) / g + swell * bend;
    o.n = float2(cs * n.x - sn * n.y, sn * n.x + cs * n.y);
    o.q = q;
    o.raw = raw;
    o.g = g;
    return o;
}

float ContinuousRectSDF(float2 p, float2 halfSize, float radius) {
    float a = min(radius * 1.528665, min(halfSize.x, halfSize.y));
    float2 q = abs(p) - (halfSize - a);
    if (q.x <= 0.0 || q.y <= 0.0) return max(abs(p.x) - halfSize.x, abs(p.y) - halfSize.y);
    const float n = 3.26;
    float2 u = q / a;
    float norm = pow(pow(u.x, n) + pow(u.y, n), 1.0 / n);
    float2 gg = pow(u / max(norm, 1e-4), float2(n - 1.0, n - 1.0));
    return (norm - 1.0) * a / max(length(gg), 1e-3);
}

float EdgeSDF(float2 p, float2 halfSize, float radius) {
    if (c_o6.y < 0.5) return ContinuousRectSDF(p, halfSize, radius);
    float r = min(radius, min(halfSize.x, halfSize.y));
    float2 q = abs(p) - (halfSize - r);
    return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;
}

float2 PerimeterAt(float2 p, float2 halfSize, float r) {
    float ex = max(halfSize.x - r, 0.0);
    float ey = max(halfSize.y - r, 0.0);
    float arc = 0.5 * PI * r;
    float P = 4.0 * (ex + ey + arc);
    float ax = abs(p.x), ay = abs(p.y);
    if (ax > ex && ay > ey) {
        float2 v = p - float2(sign(p.x) * ex, sign(p.y) * ey);
        float a, base;
        if (p.x >= 0.0 && p.y < 0.0) { a = atan2(v.x, -v.y); base = ex; }
        else if (p.x >= 0.0) { a = atan2(v.y, v.x); base = ex + arc + 2.0 * ey; }
        else if (p.y >= 0.0) { a = atan2(-v.x, v.y); base = 3.0 * ex + 2.0 * arc + 2.0 * ey; }
        else { a = atan2(-v.y, -v.x); base = 3.0 * ex + 3.0 * arc + 4.0 * ey; }
        return float2(base + r * clamp(a, 0.0, 0.5 * PI), P);
    }
    bool sideHit = ax > ex ? true : (ay > ey ? false : (halfSize.x - ax) < (halfSize.y - ay));
    if (sideHit) return float2(p.x >= 0.0 ? ex + arc + (p.y + ey) : 3.0 * ex + 3.0 * arc + 2.0 * ey + (ey - p.y), P);
    return float2(p.y < 0.0 ? (p.x >= 0.0 ? p.x : P + p.x) : ex + 2.0 * arc + 2.0 * ey + (ex - p.x), P);
}

float RimThickness(float s, float P) {
    float t = 0.08;
    [unroll] for (int i = 0; i < 7; i++) {
        float ds = s - c_lumps[i].x;
        ds -= P * floor(ds / P + 0.5);
        float k = ds / c_lumps[i].y;
        t += c_lumps[i].z * exp(-k * k);
    }
    return t / 1.0498;
}

float Dither(float2 p) { return frac(52.9829189 * frac(dot(p, float2(0.06711056, 0.00583715)))) - 0.5; }

float3 PaletteAt(float u) {
    int count = max(1, (int)c_o3.y);
    float x = frac(u) * float(count);
    int i = min((int)x, count - 1);
    int j = i + 1 == count ? 0 : i + 1;
    float m = frac(x);
    m = m * m * (3.0 - 2.0 * m);
    return lerp(c_pal[i].xyz, c_pal[j].xyz, m);
}

float3 OklabToSRGB(float3 c) {
    float l = c.x + 0.3963377774 * c.y + 0.2158037573 * c.z;
    float m = c.x - 0.1055613458 * c.y - 0.0638541728 * c.z;
    float s = c.x - 0.0894841775 * c.y - 1.2914855480 * c.z;
    l = l * l * l;
    m = m * m * m;
    s = s * s * s;
    float3 lin = saturate(float3(4.0767416621 * l - 3.3077115913 * m + 0.2309699292 * s,
                                 -1.2684380046 * l + 2.6097574011 * m - 0.3413193965 * s,
                                 -0.0041960863 * l - 0.7034186147 * m + 1.7076147010 * s));
    return lerp(12.92 * lin, 1.055 * pow(lin, 1.0 / 2.4) - 0.055, step(float3(0.0031308, 0.0031308, 0.0031308), lin));
}

D2D_PS_ENTRY(main) {
    g_scene = D2DGetScenePosition().xy;
    // 输出像素中心 → CSS px → 镜像 → 点
    float2 css = (g_scene) / c_size.w;
    float2 full = c_size.xy * c_size.z;
    if (c_flip.x > 0.5) css.x = full.x - css.x;
    if (c_flip.y > 0.5) css.y = full.y - css.y;
    float2 p = css / c_size.z;
    float2 frag = g_scene;
    float2 uSize = c_size.xy;

    Field w = FieldAt(p);
    float energy = F(6), gravity = F(10);
    float held = HeldAt(p);

    // ─── 两张页面，透过鼓起（waveLens）───
    float2 s = p;
    float2 split = float2(0.0, 0.0);
    if (c_flags.z > 0.5) {
        float u = w.d / (c_o1.w * (w.d > 0.0 ? 0.85 : 1.5));
        float lift = exp(-u * u);
        float r = max(length(w.raw), 1.0);
        float2 swollen = w.n * energy * c_o1.z * lift * held;
        float2 inward = w.raw / r;
        s = p - swollen + inward * gravity * exp(-r / 900.0) * held;
        split = (swollen - inward * gravity * exp(-r / 240.0) * held) * c_o2.x;
    }
    // 渐进模糊（waveBlurMask）
    float bu = w.d / (w.d > 0.0 ? c_o2.z : c_o2.w);
    float radius = energy * c_o2.y * exp(-bu * bu) * held;
    float uNear = c_o3.x;
    float tn = saturate(radius / max(uNear, 1e-3));
    tn = tn * tn * (3.0 - 2.0 * tn);
    float tf = saturate((radius - uNear) / max(c_o2.y - uNear, 1e-3));
    tf = tf * tf * (3.0 - 2.0 * tf);

    float cover = 1.0;
    if (c_flags.x > 0.5 && F(17) > 0.5) cover = smoothstep(-coverZone, coverZone, w.d);
    if (c_flags.x < 0.5) cover = 0.0;

    float own = c_o1.x;
    if (own < 1.0) {
        float moved = max(smoothstep(0.03, 0.4, length(s - p)), smoothstep(0.03, 0.4, length(split)));
        own = max(own, max(moved, smoothstep(0.0, 0.6, radius)));
        float uRelease = c_o1.y;
        float kept = uRelease > 0.0 ? smoothstep(-uRelease - 40.0, -uRelease, w.d) : 1.0;
        if (c_flags.w < 0.5 && c_flags.x > 0.5) own = max(own, (1.0 - smoothstep(0.9, 1.0, cover)) * kept);
    }

    float3 col = float3(0.0, 0.0, 0.0);
    if (own > 0.0) {
        if (c_flags.w > 0.5) {
            col = Lensed(0, s, split, tn, tf);
        } else {
            bool showRevealed = c_flags.y > 0.5 && w.d <= coverZone + 6.0 && cover < 1.0;
            if (showRevealed) col = Lensed(1, s, split, tn, tf);
            if (cover > 0.0) col = lerp(col, Lensed(0, s, split, tn, tf), cover);
        }
    }

    // ─── 颜色（waveBand）───
    float d = w.d, time = F(5), glow = F(11), rim = F(13);
    float2 c = p - uSize * 0.5;
    float uCorner = c_o4.w, uRimWidth = c_o4.y, uRimSoftness = c_o4.z, uUneven = c_o5.x, uPulse = c_o5.y;
    float uHairW = c_o5.z, uHairO = c_o5.w, uLead = c_o3.z, uTail = c_o3.w;
    float inset = max(-EdgeSDF(c, uSize * 0.5, uCorner), 0.0);
    bool nearEdge = rim > 0.0 && inset < max(uRimWidth * 2.2 * (1.0 + 1.9 * uUneven), uHairW * 0.5 + 0.75);
    if (glow <= 0.0 && !nearEdge) return float4((col + Dither(frag) / 255.0) * own, own);
    bool ring = F(15) > 0.5;
    float turn = atan2(w.q.y, w.q.x);
    float along = w.q.x * 0.0068;
    float lobes = ring ? 0.5 + 0.5 * sin(2.0 * turn + time * 1.4) * cos(turn - time * 0.7 + 1.2)
                       : 0.5 + 0.5 * sin(along * 1.3 + time * 1.4) * cos(along * 0.6 - time * 0.7 + 1.2);
    float bandA = 0.0;
    if (glow > 0.0 && d < uLead) {
        if (d >= 0.0) {
            float k = 1.0 - d / uLead;
            bandA = k * k * k * (k * (k * 6.0 - 15.0) + 10.0);
        } else {
            bandA = pow(max(1.0 - saturate(-d / (uTail * lerp(0.6, 1.3, lobes))), 1e-6), 2.3);
        }
        bandA *= glow * c_o4.x * lerp(0.6, 1.0, exp(-inset / 140.0)) * held;
    }
    float aroundA = atan2(c.y / uSize.y, c.x / uSize.x);
    float rimA = 0.0;
    float hairA = 0.0;
    float shimmer = 0.5;
    if (nearEdge) {
        float2 edge = PerimeterAt(c, uSize * 0.5, uCorner);
        float thickness = 1.0;
        if (uUneven > 0.0) thickness = max(1.0 + (RimThickness(edge.x, edge.y) - 1.0) * uUneven, 0.04);
        float hk = inset / (uRimWidth * thickness);
        float hug = exp(-hk * hk);
        float reached = 1.0 - smoothstep(-uLead * 0.7, uLead * 0.5, d);
        float kept = smoothstep(-uRimSoftness, uRimSoftness, d + (F(3) - F(12)) / w.g);
        shimmer = 0.5 + 0.5 * sin(time * 3.4 - edge.x / edge.y * 4.0 * PI);
        rimA = hug * reached * kept * rim * lerp(1.0, 0.7 + 0.3 * shimmer, uPulse);
        if (uHairW > 0.0) {
            float hairLine = 1.0 - smoothstep(uHairW * 0.5, uHairW * 0.5 + 0.75, inset);
            float hairKept = smoothstep(-uRimSoftness, uRimSoftness, d + (F(3) - F(18)) / w.g);
            hairA = hairLine * reached * hairKept * rim * uHairO * lerp(0.5, 1.0, smoothstep(0.1, 1.5, thickness)) *
                    lerp(1.0, 0.55 + 0.45 * shimmer, uPulse);
        }
    }
    float a = 1.0 - (1.0 - bandA) * (1.0 - rimA);
    float total = 1.0 - (1.0 - a) * (1.0 - hairA);
    if (total <= 0.0005) return float4((col + Dither(frag) / 255.0) * own, own);
    float flow = 0.62 + (ring ? turn / (2.0 * PI) : along * 0.2) + time * 0.13 + d * 0.0015 +
                 (ring ? 0.0 : 0.05 * sin(w.q.y * 0.009 + time));
    float3 lab = PaletteAt(flow);
    lab = lerp(lab, c_ahead.xyz, 0.5 * exp(-Sq((d - 30.0) / 50.0)));
    lab = lerp(lab, c_behind.xyz, 0.5 * exp(-Sq((d + 84.0) / 72.0)));
    lab.yz *= 1.22;
    lab = lerp(lab, float3(0.99, 0.0, 0.0), 0.7 * exp(-Sq((d + 8.0) / 26.0)));
    float3 rimLab = PaletteAt(aroundA / (2.0 * PI) + time * (0.12 + 0.25 * uPulse) + inset * 0.0012);
    rimLab.yz *= 1.1;
    lab = lerp(lab, rimLab, rimA / (rimA + bandA + 1e-4));
    float3 rgb = OklabToSRGB(lab);
    if (hairA > 0.0) {
        float3 hair = lerp(OklabToSRGB(rimLab), float3(1.0, 1.0, 1.0), c_o6.x * (0.5 + 0.5 * shimmer));
        rgb = (rgb * a * (1.0 - hairA) + hair * hairA) / total;
    }
    float noise = Dither(frag) * 2.0 / 255.0;
    float over = saturate(total + noise);
    return float4(col * own * (1.0 - over) + saturate(rgb + noise) * over, 1.0 - (1.0 - own) * (1.0 - over));
}
