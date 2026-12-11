// glass_effect.h —— 液态玻璃 D2D 自定义效果（双输入：锐利/磨砂背景）。库内部使用。
#pragma once
#include <d2d1_3.h>

namespace lg::engine {

// 与 lg_glass.hlsl 的 cbuffer 一一对应（每行 16 字节）。
// 前 14 行 = Pulse LiquidGlassConstants（同布局），后 14 行 = 网站 Kit（LgKitParams），再 2 行公共。
struct GlassConstants {
    // ---- Pulse ----
    float rect[4];       // x, y, w, h（目标像素）
    float shape[4];      // radius, bezel, ior, lens_scale
    float disp[4];       // dispersion_gain, frost, glare_angle_rad, refraction_pad
    float glare[4];      // glare_factor, fresnel_factor, clear_interior, feather
    float ranges[4];     // glare_range, fresnel_range, dark_mode, smooth_k
    float nb[4];         // neighbor_count, opposite_factor, tint_r, tint_g
    float tint[4];       // tint_b, tint_opacity, overall_alpha, rim_alpha
    float radii[4];
    float nb0[4];
    float nb1[4];
    float nb2[4];
    float nb3[4];
    float reference[4];  // reference_mode, reference_height, reference_dpi, blur_radius
    float controls[4];   // fresnel_hardness, glare_hardness, convergence, blur_edge
    // ---- Kit ----
    float k_geo[4];      // unit_px, bevel_px, band_px, edge_band
    float k_bend[4];     // refract_px, magnify, dispersion, bend_curve
    float k_blur[4];     // blur_center, blur_edge, blur_shift, frost_lod
    float k_cover[4];    // frost, edge_clear, mode, saturation
    float k_fc[4];       // 覆盖色/磨砂中心色 rgb, palette
    float k_fe[4];       // 磨砂边缘色 rgb, top_base
    float k_light[4];    // rim, caustic, inner, top_refl
    float k_light2[4];   // fresnel, rim_width, light_mix, light_angle
    float k_shadow[4];   // amount, softness_px, offset_px, flush
    float k_glow[4];     // x, y, r, amount
    float k_plight[4];   // x, y, r, white
    float k_line[4];     // rgb, a
    float k_misc[4];     // line_width_px, radial_x_px, radial_y_px, css_px
    float k_surface[4];  // rgb, unused
    // ---- 公共 ----
    float bounds[4];     // 输出矩形 l, t, r, b（目标像素）
    float engine[4];     // 0 Pulse / 1 Studio / 2 Kit, input_pad_px, unused, unused
};
static_assert(sizeof(GlassConstants) == 30 * 16, "cbuffer layout");

// 在 dc 上创建效果（首次按工厂注册）。设备不支持（如 9.x 特性级别）时返回 nullptr。
ID2D1Effect* CreateGlassEffect(ID2D1DeviceContext* dc);
bool SetGlassConstants(ID2D1Effect* effect, const GlassConstants& constants);

} // namespace lg::engine
