// lg_glass.hlsl —— Direct2D 自定义效果像素着色器（ps_4_0）
// 输入 0：锐利背景（已对齐到目标像素空间，含透镜下方的局部内容层）
// 输入 1：模糊背景（同上，每块玻璃按自身需要的半径高斯模糊）
// 三套光学（c_engine.x）：
//   0 = Pulse 默认（LgShadePixel：Snell 斜面折射、三带色散、双瓣眩光、菲涅耳、唇边）
//   1 = Pulse 参考/工作室（LgShadeStudio：Liquid Glass Studio STEP 9，LCH 眩光）
//   2 = 网站 Kit（LgShadeKit：engine.ts / runtime.ts 的光照模型，组件默认）
// 光学代码全部在 lg_optics.hlsli / lg_studio.hlsli / lg_kit.hlsli（C++ 单测共用）。

#define D2D_INPUT_COUNT 2
#define D2D_INPUT0_COMPLEX
#define D2D_INPUT1_COMPLEX
#define D2D_REQUIRES_SCENE_POSITION
#include "d2d1effecthelpers.hlsli"

cbuffer Constants : register(b0) {
    // ---- Pulse LiquidGlassConstants（14 × float4，与 D:\pulse 同布局）----
    float4 c_rect;       // x, y, w, h（目标像素）
    float4 c_shape;      // radius, bezel, ior, lens_scale
    float4 c_disp;       // dispersion_gain, frost, glare_angle_rad, refraction_pad
    float4 c_glare;      // glare_factor, fresnel_factor, clear_interior, feather
    float4 c_ranges;     // glare_range, fresnel_range, dark_mode, smooth_k
    float4 c_nb;         // neighbor_count, opposite_factor, tint_r, tint_g
    float4 c_tint;       // tint_b, tint_opacity, overall_alpha, rim_alpha
    float4 c_radii;      // 邻居圆角 [0..3]
    float4 c_nb0;        // 邻居 (cx, cy, hw, hh)
    float4 c_nb1;
    float4 c_nb2;
    float4 c_nb3;
    float4 c_reference;  // reference_mode, reference_height, reference_dpi, blur_radius
    float4 c_controls;   // fresnel_hardness, glare_hardness, convergence, blur_edge
    // ---- 网站 Kit（LgKitParams，14 × float4）----
    float4 c_k_geo;
    float4 c_k_bend;
    float4 c_k_blur;
    float4 c_k_cover;
    float4 c_k_fc;
    float4 c_k_fe;
    float4 c_k_light;
    float4 c_k_light2;
    float4 c_k_shadow;
    float4 c_k_glow;
    float4 c_k_plight;
    float4 c_k_line;
    float4 c_k_misc;
    float4 c_k_surface;
    // ---- 公共 ----
    float4 c_bounds;     // 输出矩形 l, t, r, b（仅 C++ 侧使用）
    float4 c_engine;     // engine(0/1/2), unused...
};

float4 LgSampleBackdrop(float2 off, float frost_amt) {
    float4 uv0 = D2DGetInputCoordinate(0);
    float4 uv1 = D2DGetInputCoordinate(1);
    float4 res = float4(0.0, 0.0, 0.0, 0.0);
    if (frost_amt <= 0.002) {
        res = InputTexture0.SampleLevel(InputSampler0, uv0.xy + off * uv0.zw, 0.0);
    } else if (frost_amt >= 0.998) {
        res = InputTexture1.SampleLevel(InputSampler1, uv1.xy + off * uv1.zw, 0.0);
    } else {
        float4 s0 = InputTexture0.SampleLevel(InputSampler0, uv0.xy + off * uv0.zw, 0.0);
        float4 s1 = InputTexture1.SampleLevel(InputSampler1, uv1.xy + off * uv1.zw, 0.0);
        res = lerp(s0, s1, frost_amt);
    }
    return res;
}

#include "lg_optics.hlsli"

D2D_PS_ENTRY(main) {
    float2 scene = D2DGetScenePosition().xy;
    LgKitParams K;
    K.geo = c_k_geo;
    K.bend = c_k_bend;
    K.blur = c_k_blur;
    K.cover = c_k_cover;
    K.fc = c_k_fc;
    K.fe = c_k_fe;
    K.light = c_k_light;
    K.light2 = c_k_light2;
    K.shadow = c_k_shadow;
    K.glow = c_k_glow;
    K.plight = c_k_plight;
    K.edge_line = c_k_line;
    K.misc = c_k_misc;
    K.surface = c_k_surface;
    // Kit 分支不用 Pulse 的 c_disp：挪作融合颈部（neck_x, neck_w，px）。
    K.fuse = c_engine.x > 1.5 ? c_disp : float4(0.0, 0.0, 0.0, 0.0);
    int nb_count = (int)(c_nb.x + 0.5);

    float4 col = float4(0.0, 0.0, 0.0, 0.0);
    [branch]
    if (c_engine.x > 1.5) {
        col = LgShadeKit(scene, c_rect, c_shape.x, nb_count, c_ranges.w, c_radii,
                         c_nb0, c_nb1, c_nb2, c_nb3, c_tint.z, K);
    } else {
        [branch]
        if (c_engine.x > 0.5) {
            col = LgShadeStudio(scene, c_rect, c_shape, c_disp, c_glare, c_ranges, c_reference,
                                c_controls, c_nb, c_tint, c_radii, c_nb0, c_nb1, c_nb2, c_nb3);
        } else {
            col = LgShadePixel(scene, c_rect, c_shape, c_disp, c_glare, c_ranges, c_nb, c_tint,
                               c_radii, c_nb0, c_nb1, c_nb2, c_nb3);
        }
        // Pulse 光学下方叠网站的投影，让玻璃“浮”在页面上（Pulse 卡片的投影由宿主另画）。
        [branch]
        if (c_k_shadow.x > 0.0001 && col.a < 0.999) {
            float2 half_sz = c_rect.zw * 0.5;
            float2 center = c_rect.xy + half_sz;
            if (LgKitOwned(scene, center, half_sz, c_shape.x, nb_count, c_nb0, c_nb1, c_nb2, c_nb3, c_radii)) {
                float dist = LgKitShape(scene, center, half_sz, c_shape.x, nb_count, c_ranges.w,
                                        c_nb0, c_nb1, c_nb2, c_nb3, c_radii, float2(0.0, 0.0));
                float sh = LgKitShadowAlpha(scene, center, half_sz, c_shape.x, nb_count, c_ranges.w,
                                            c_nb0, c_nb1, c_nb2, c_nb3, c_radii, dist,
                                            max(c_k_geo.x, 0.05), c_k_shadow, float2(0.0, 0.0));
                col = col + float4(0.0, 0.0, 0.0, sh * c_tint.z) * (1.0 - col.a);
            }
        }
    }
    return col;
}
