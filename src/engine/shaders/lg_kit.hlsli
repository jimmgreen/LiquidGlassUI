// lg_kit.hlsli —— 网站组件库（liquidglass.onemorethink.dev，MIT，bilalgursen/liquid-glass）
// 的玻璃光照模型移植：engine.ts FRAGMENT（按钮/徽章/卡片/Tabs 透镜）与
// controls/glass/runtime.ts FRAGMENT（Switch/Slider/Checkbox 的透镜）。
//
// 网站以“设计单位”（120 单位 = 透镜高度）计算；这里全部换算成目标像素：
//   u = 每设计单位的像素数，网站常量 N 个设计单位 → N*u 像素。
// 与 lg_optics.hlsli 一样 C++/HLSL 共用（C++ 侧用于单测与 CPU 预览）。
// 常量逐个照抄网站（“The look lives in the exact shader constants”），不要随手调。
// 由 lg_optics.hlsli 在命名空间内 include。

#ifdef __cplusplus
inline float lg_smoothstep(float e0, float e1, float x) {
    const float t = lg_saturate((x - e0) / (e1 - e0));
    return t * t * (3.0f - 2.0f * t);
}
inline float lg_len3(float3 v) { return std::sqrt(lg_dot3(v, v)); }
inline float3 lg_max3(float3 v, float m) { return {lg_max(v.x, m), lg_max(v.y, m), lg_max(v.z, m)}; }
#else
float lg_smoothstep(float e0, float e1, float x) {
    float t = saturate((x - e0) / (e1 - e0));
    return t * t * (3.0 - 2.0 * t);
}
#define lg_len3(v) length(v)
#define lg_max3(v, m) max(v, float3(m, m, m))
#endif

// 网站把线性空间的变暗系数换到 sRGB：k^(1/2.2)。
inline float LgKitDim(float k) { return lg_pow(lg_saturate(k), 1.0f / 2.2f); }
inline float3 LgKitDim3(float3 k) { return float3(LgKitDim(k.x), LgKitDim(k.y), LgKitDim(k.z)); }

// Kit 每块玻璃的参数（像素单位，由 C++ 侧 glass_host.cpp 换算）。
struct LgKitParams {
    float4 geo;      // unit_px, bevel_px, band_px(0=无), edge_band(0.35×bendDepth)
    float4 bend;     // refract_px, magnify, dispersion, bend_curve(1.6)
    float4 blur;     // blur_center_lod, blur_edge_lod, blur_shift, frost_lod（该 lod 时全用磨砂输入）
    float4 cover;    // frost(着色覆盖), edge_clear, mode(0 着色/1 边缘折射/2 径向折射), saturation
    float4 fc;       // 磨砂中心色 / 着色玻璃填充色 rgb, rim_palette(0 engine.ts / 1 runtime.ts)
    float4 fe;       // 磨砂边缘色 rgb, top_base
    float4 light;    // rim, caustic, inner, top_refl（已乘 strength）
    float4 light2;   // fresnel, rim_width, light_mix, light_angle_rad（D2D y 向下）
    float4 shadow;   // amount, softness_px, offset_px, flush
    float4 glow;     // 按压光：x, y（相对玻璃中心，px）, r_px, amount
    float4 plight;   // 指针光：x, y, r_px, white
    float4 edge_line;    // 内描边 rgb, alpha
    float4 misc;     // line_width_px, radial_x_px, radial_y_px, css_px(DIP→px)
    float4 surface;  // 页面底色 rgb, outline_alpha（外缘黑色 0.1 CSS px 细描边）
    float4 fuse;     // 融合颈部：neck_x（绝对 px）, neck_w（px，0 = 无颈部，融合半径处处相同）, 0, 0
};

// 圆角矩形距离（网站 roundRect：圆形圆角，不是 Pulse 的超椭圆）。
inline float LgKitSdRect(float2 p, float2 half_sz, float radius) {
    float r = lg_clamp(radius, 0.0f, lg_min(half_sz.x, half_sz.y));
    float2 q = lg_abs2(p) - half_sz + float2(r, r);
    float2 qp = lg_max2(q, 0.0f);
    return lg_len2(qp) + lg_min(lg_max(q.x, q.y), 0.0f) - r;
}

// 网站 melt()：多项式 smooth-min（COHESION 的融合）。
inline float LgKitMelt(float a, float b, float k) {
    float kk = lg_max(k, 1e-3f);
    float h = lg_saturate(0.5f + 0.5f * (a - b) / kk);
    return lg_lerp(a, b, h) - kk * h * (1.0f - h);
}

// 融合半径的颈部（engine.ts blobSoft）：半径从 neck.x 向两侧按尖峰衰减，变细的桥先收成一根线再断开。
inline float LgKitNeckSoft(float2 scene, float k, float2 neck) {
    float kk = k;
    if (neck.y > 0.0f) {
        float n = (scene.x - neck.x) / neck.y;
        kk = kk * lg_exp(0.2f - lg_sqrt(n * n + 0.04f));
    }
    return lg_max(kk, 1e-3f);
}

// 自身 + 至多 4 个邻居的融合形状（邻居为绝对像素 cx, cy, hw, hh）。neck = LgKitParams.fuse.xy。
inline float LgKitShape(float2 scene, float2 center, float2 half_sz, float radius, int nb_count,
                        float k_in, float4 nb0, float4 nb1, float4 nb2, float4 nb3, float4 radii, float2 neck) {
    float s = LgKitSdRect(scene - center, half_sz, radius);
    float k = nb_count > 0 ? LgKitNeckSoft(scene, k_in, neck) : k_in;
    float4 nbs[4] = {nb0, nb1, nb2, nb3};
    float nr[4] = {radii.x, radii.y, radii.z, radii.w};
    LG_LOOP
    for (int i = 0; i < nb_count; ++i) {
        float d = LgKitSdRect(scene - float2(nbs[i].x, nbs[i].y), float2(nbs[i].z, nbs[i].w), nr[i]);
        s = LgKitMelt(d, s, k);
    }
    return s;
}

// 像素归属：离哪块玻璃最近由哪块画（与 Pulse LgEvalFusedSdf 的 Voronoi 判定一致），
// 融合桥与阴影都不会被两块玻璃重复叠加。
inline bool LgKitOwned(float2 scene, float2 center, float2 half_sz, float radius, int nb_count,
                       float4 nb0, float4 nb1, float4 nb2, float4 nb3, float4 radii) {
    float self_sd = LgKitSdRect(scene - center, half_sz, radius);
    float4 nbs[4] = {nb0, nb1, nb2, nb3};
    float nr[4] = {radii.x, radii.y, radii.z, radii.w};
    bool owned = true;
    LG_LOOP
    for (int i = 0; i < nb_count; ++i) {
        float2 nc = float2(nbs[i].x, nbs[i].y);
        float2 nh = float2(nbs[i].z, nbs[i].w);
        float d = LgKitSdRect(scene - nc, nh, nr[i]);
        if (!LgOwnsAgainst(self_sd, d, center, half_sz, nc, nh)) owned = false;
    }
    return owned;
}

// 斜面高度场（engine.ts height()）：0 在边缘，1 在平坦中部。
inline float LgKitHeight(float sd, float bevel) {
    float t = lg_pow(lg_saturate(-sd / bevel), 1.0f / 1.4f);
    return lg_sqrt(1.0f - (1.0f - t) * (1.0f - t));
}

// 投影（engine.ts：紧 + 环境两层，靠近玻璃，底部更重）。返回不透明度。
inline float LgKitShadowAlpha(float2 scene, float2 center, float2 half_sz, float radius, int nb_count,
                              float k, float4 nb0, float4 nb1, float4 nb2, float4 nb3, float4 radii,
                              float dist, float u, float4 sh, float2 neck) {
    if (sh.x <= 1e-4f) return 0.0f;
    float ny = (scene.y - center.y) / lg_max(half_sz.y, 0.5f);
    float v_fade = lg_smoothstep(-0.1f, 0.9f, ny) * 0.92f + 0.08f;
    float outside = lg_lerp(lg_smoothstep(-4.0f * u, 14.0f * u, dist), 1.0f, sh.w);
    float c_near = LgKitShape(scene - float2(0.0f, sh.z), center, half_sz, radius, nb_count, k, nb0, nb1, nb2, nb3, radii, neck);
    float c_far = LgKitShape(scene - float2(0.0f, sh.z * 1.6f), center, half_sz, radius, nb_count, k, nb0, nb1, nb2, nb3, radii, neck);
    float near_v = 1.0f - lg_smoothstep(-6.0f * u, sh.y, c_near);
    float far_v = 1.0f - lg_smoothstep(-10.0f * u, sh.y * 1.5f, c_far);
    float s = lg_clamp((near_v + far_v) * sh.x * v_fade * outside, 0.0f, 0.85f);
    return 1.0f - LgKitDim(1.0f - s);
}

inline float3 LgKitSaturation(float3 c, float amount) {
    float l = lg_dot3(c, float3(0.2126f, 0.7152f, 0.0722f));
    return lg_max3(lg_lerp3(float3(l, l, l), c, amount), 0.0f);
}

#ifdef __cplusplus
template <class SampleFn>
#endif
inline float4 LgShadeKit(float2 scene, float4 rect, float radius, int nb_count, float smooth_k,
                         float4 radii, float4 nb0, float4 nb1, float4 nb2, float4 nb3,
                         float overall_alpha, LgKitParams K
#ifdef __cplusplus
                         , SampleFn&& sample_fn
#endif
) {
    float2 half_sz = float2(rect.z * 0.5f, rect.w * 0.5f);
    float2 center = float2(rect.x, rect.y) + half_sz;
    float2 p = scene - center;
    float u = lg_max(K.geo.x, 0.05f);
    float k = smooth_k;

    float2 neck = float2(K.fuse.x, K.fuse.y);
    float dist = LgKitShape(scene, center, half_sz, radius, nb_count, k, nb0, nb1, nb2, nb3, radii, neck);
    bool owned = LgKitOwned(scene, center, half_sz, radius, nb_count, nb0, nb1, nb2, nb3, radii);
    if (!owned) return float4(0.0f, 0.0f, 0.0f, 0.0f);   // 归邻居画（玻璃与它那侧的阴影）

    float sh_a = LgKitShadowAlpha(scene, center, half_sz, radius, nb_count, k, nb0, nb1, nb2, nb3, radii, dist, u, K.shadow, neck);
    float4 outside_col = float4(0.0f, 0.0f, 0.0f, sh_a);
    float mask = 1.0f - lg_smoothstep(-0.75f, 0.75f, dist);
    if (mask <= 0.0f) return outside_col * overall_alpha;

    float ny = p.y / lg_max(half_sz.y, 0.5f);
    float nx = p.x / lg_max(half_sz.x, 0.5f);
    float bevel = lg_max(K.geo.y, 2.0f * u);

    // 表面法线（来自斜面高度场）与指向外侧的距离梯度。
    float e = 1.25f * u;
    float d_x = LgKitShape(scene + float2(e, 0.0f), center, half_sz, radius, nb_count, k, nb0, nb1, nb2, nb3, radii, neck);
    float d_y = LgKitShape(scene + float2(0.0f, e), center, half_sz, radius, nb_count, k, nb0, nb1, nb2, nb3, radii, neck);
    float h = LgKitHeight(dist, bevel);
    float2 grad = float2(LgKitHeight(d_x, bevel) - h, LgKitHeight(d_y, bevel) - h) / e;
    float3 nrm = float3(-grad.x * u * 42.0f, -grad.y * u * 42.0f, 1.0f);
    nrm = nrm * (1.0f / lg_len3(nrm));
    float depth = lg_saturate(1.0f - h);
    float edge = 1.0f - lg_smoothstep(0.0f, bevel * K.geo.w, -dist);
    float2 dir = lg_norm2(float2(d_x - dist, d_y - dist) + float2(1e-6f, 1e-6f));

    float mode = K.cover.z;
    float3 glass = float3(0.0f, 0.0f, 0.0f);
    LG_BRANCH
    if (mode < 0.5f) {
        // 着色玻璃：中部自身颜色，向边缘变薄。
        glass = lg_lerp3(LG_RGB(K.surface), LG_RGB(K.fc), 1.0f - edge * K.cover.y);
    } else if (mode < 1.5f) {
        // 折射：中部放大，边缘向内弯折，轻微色散（engine.ts / runtime.ts 同一公式）。
        // 方角透镜（band>0）的弯折沿一个圆角至少为 band 的“场”走，避免对角线折痕。
        float bend_edge = edge;
        float2 bend_dir = dir;
        if (K.geo.z > 0.0f) {
            float fr = lg_max(radius, K.geo.z);
            float fd = LgKitSdRect(p, half_sz, fr);
            float fx = LgKitSdRect(p + float2(e, 0.0f), half_sz, fr);
            float fy = LgKitSdRect(p + float2(0.0f, e), half_sz, fr);
            bend_dir = lg_norm2(float2(fx - fd, fy - fd) + float2(1e-6f, 1e-6f));
            bend_edge = 1.0f - lg_smoothstep(0.0f, K.geo.z, -fd);
        }
        float2 magnified = p / (K.bend.y * h + 1.0f);
        float2 bend = bend_dir * (-K.bend.x * lg_pow(bend_edge, K.bend.w));
        float split = K.bend.z * 0.35f;
        float lod = lg_max(lg_lerp(K.blur.x, K.blur.y, lg_pow(bend_edge, 1.3f)) + K.blur.z, 0.0f);
        float frost_mix = lg_saturate(lod / lg_max(K.blur.w, 1e-3f));
        float2 at = center + magnified - scene;   // 相对当前像素的采样偏移
        float4 tg = LG_SAMPLE(at + bend, frost_mix);
        LG_BRANCH
        if (tg.w < 0.999f) tg = float4(LgTapOver(tg, LG_RGB(LG_SAMPLE(float2(0.0f, 0.0f), frost_mix))), 1.0f);
        float3 sg = LG_RGB(tg);
        float3 sr = LgTapOver(LG_SAMPLE(at + bend * (1.0f + split), frost_mix), sg);
        float3 sb = LgTapOver(LG_SAMPLE(at + bend * (1.0f - split), frost_mix), sg);
        glass = float3(sr.x, sg.y, sb.z);
        glass = LgKitSaturation(glass, K.cover.w);
    } else {
        // 径向弯折（卡片，旧 SVG 卡片的边缘）：边缘处每点看向中心，(1 - d/(0.7×半径))^12 衰减，再磨砂。
        float ratio = lg_saturate(1.0f - lg_abs(dist) / (lg_min(half_sz.x, half_sz.y) * K.geo.w / 0.35f));
        float css = lg_max(K.misc.w, 0.25f);
        float kk = lg_pow(ratio, K.bend.w) * lg_smoothstep(1.5f * css, -0.5f * css, dist);
        float2 cdir = p * (1.0f / lg_max(lg_len2(p), 1e-4f));
        float2 rb = float2(-cdir.x * kk * K.misc.y, -cdir.y * kk * K.misc.z);
        float split = K.bend.z * 0.35f;
        float4 tg = LG_SAMPLE(rb, 1.0f);
        LG_BRANCH
        if (tg.w < 0.999f) tg = float4(LgTapOver(tg, LG_RGB(LG_SAMPLE(float2(0.0f, 0.0f), 1.0f))), 1.0f);
        float3 sg = LG_RGB(tg);
        float3 sr = LgTapOver(LG_SAMPLE(rb * (1.0f + split), 1.0f), sg);
        float3 sb = LgTapOver(LG_SAMPLE(rb * (1.0f - split), 1.0f), sg);
        glass = float3(sr.x, sg.y, sb.z);
        glass = LgKitSaturation(glass, K.cover.w);
    }

    // 顶部反射。
    float top = (1.0f - lg_smoothstep(-0.05f, 0.75f, ny)) * (1.0f - nx * 0.12f) * K.light.w * 0.6f + K.fe.w;
    float3 top_dim = LgKitDim3(float3(1.0f - top, 1.0f - top, 1.0f - 0.72f * top));
    glass = glass * top_dim;

    // 磨砂静止态 / 着色覆盖：clear 按钮 tint 0.6 = 60% 覆盖色；runtime 透镜为中心→边缘渐变。
    if (mode > 0.5f) {
        float3 cover_col = lg_lerp3(LG_RGB(K.fc), LG_RGB(K.fe), lg_pow(depth, 1.6f));
        glass = lg_lerp3(glass, cover_col, K.cover.x);
    }

    // 内部阴影：边缘内侧一圈、左侧宽带、深环。
    float up = lg_saturate(-dir.y);
    float right = lg_saturate(dir.x);
    float left = lg_saturate(-dir.x);
    float down = lg_saturate(dir.y);
    float inner = K.light.z;
    float inner_band = lg_smoothstep(bevel * -0.19f, bevel * -0.024f, dist);
    glass = glass * LgKitDim(1.0f - inner_band * (up + left * 0.6f + right * 0.3f + down * 0.15f) * inner * 2.2f);
    float deep_band = lg_smoothstep(bevel * -0.73f, bevel * -0.13f, dist);
    glass = glass * LgKitDim(1.0f - deep_band * left * inner * 2.0f);
    float hx = (dist + bevel * 0.45f) / (bevel * 0.26f);
    float ring = lg_exp(-hx * hx);
    glass = glass * LgKitDim(1.0f - ring * (right * 0.9f + up * 0.5f + left * 0.4f + down * 0.3f) * inner * 1.5f);

    // 边缘光 + 菲涅耳；有指针时略向指针倾斜（只倾斜 0.4：全转向显得假）。
    float fresnel = lg_pow(lg_saturate(1.0f - nrm.z), 6.0f);
    float rim_w = lg_max(1.1f, u) * K.light2.y;
    float rim_line = 1.0f - lg_smoothstep(0.0f, rim_w * 1.6f, lg_abs(dist + rim_w * 1.8f));
    float fall_y = p.y / (30.0f * u);
    float fall = lg_exp(-fall_y * fall_y);
    float studio = right * right * fall * 0.9f + down * down * 0.2f + left * left * 0.55f;
    float2 light_dir = float2(lg_cos(K.light2.w), lg_sin(K.light2.w));
    float light_cos = lg_dot2(dir, light_dir);
    float facing = lg_saturate(light_cos);
    float away = lg_saturate(-light_cos);
    float aimed = facing * facing * 0.9f + away * away * 0.55f;
    float lean = K.light2.z * 0.4f;
    float rim_dir = lg_lerp(studio, aimed, lean);
    float front = lg_lerp(right, facing, lean);
    float back = lg_lerp(left, away, lean);
    float3 rim_col = float3(1.0f, 1.0f, 1.0f);
    if (K.fc.w > 0.5f) {
        // runtime.ts：底部冷/暖反弹，背光侧蓝色反弹。
        float warm = lg_smoothstep(0.1f, -0.5f, nx);
        float3 bounce_low = lg_lerp3(float3(0.82f, 0.9f, 1.08f), float3(1.2f, 0.95f, 0.78f), warm);
        rim_col = lg_lerp3(rim_col, bounce_low, down * 0.6f);
        rim_col = lg_lerp3(rim_col, float3(0.12f, 0.6f, 1.2f), back * 0.85f);
    } else {
        // engine.ts：远侧由周围反弹照亮（无环境图时为白色 × 0.6）。
        rim_col = lg_lerp3(rim_col, float3(0.6f, 0.6f, 0.6f), back * 0.85f);
    }
    float rim_on = K.light.x > 0.001f ? 1.0f : 0.0f;
    glass = glass + rim_col * (rim_line * rim_dir * K.light.x + fresnel * front * K.light2.x * rim_on);

    // 按压光（GLOW）：亮度 L → L^(1/(1+amount))，不改颜色，黑仍是黑、白仍是白。
    if (K.glow.w > 0.0f) {
        float2 gd = (p - float2(K.glow.x, K.glow.y)) / lg_max(K.glow.z, 1.0f);
        float glow_here = K.glow.w * lg_exp(-lg_dot2(gd, gd));
        float gl = lg_max(lg_dot3(glass, float3(0.2126f, 0.7152f, 0.0722f)), 1e-4f);
        glass = glass * (lg_pow(gl, 1.0f / (1.0f + glow_here)) / gl);
    }
    // 指针光（LIGHT）：按下点最白，均匀衰减到半径处为 0。
    if (K.plight.w > 0.0f) {
        float white = K.plight.w * lg_max(1.0f - lg_len2(p - float2(K.plight.x, K.plight.y)) / lg_max(K.plight.z, 1e-3f), 0.0f);
        glass = lg_lerp3(glass, float3(1.0f, 1.0f, 1.0f), lg_min(white, 1.0f));
    }
    // 焦散：底边内侧聚集的暖光。
    glass = glass + float3(1.0f, 0.92f, 0.86f) * (lg_smoothstep(0.72f, 0.98f, depth) * down * K.light.y);
    // 内描边（深色卡片的白线等）。
    // engine.ts：有外描边时，内描边加宽外描边那么多（外描边盖住它的最外一截）。
    float outline_w = K.surface.w > 0.0f ? 0.1f * K.misc.w : 0.0f;
    if (K.edge_line.w > 0.0f) {
        float lw = K.misc.x + outline_w;
        glass = lg_lerp3(glass, LG_RGB(K.edge_line), lg_smoothstep(-lw - 0.75f, -lw + 0.75f, dist) * K.edge_line.w);
    }
    // 外描边：玻璃最外缘一条黑色细线（暗色卡片 17%）。
    if (K.surface.w > 0.0f) {
        glass = glass * (1.0f - lg_smoothstep(-outline_w - 0.75f, -outline_w + 0.75f, dist) * K.surface.w);
    }

    float4 inside = float4(lg_saturate3(glass), 1.0f);
    float4 col = lg_lerp4(outside_col, inside, mask);
    return col * overall_alpha;
}
