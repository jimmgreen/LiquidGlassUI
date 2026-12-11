// pane_glass.h（库内部）—— 盖在页面上的面的玻璃（网站 Dialog 的 PANE、Toast 的 OPTICS、弹出面的 SURFACE_CARD 同一组值）：
//   卡片的饱和度 + 60% 色（亮页白、暗页黑）；10.25px 磨砂只透 11% 锐利页面、边缘更厚（1.15）；
//   弯折贴着边（bendCurve 12、bendDepth 0.7）；0.3px 细线（亮：黑 8%，暗：白 79%）；没有自己的光、没有透镜投影。
#pragma once
#include "lg/GlassPaint.h"
#include "lg/Kit.h"
#include <algorithm>

namespace lg::pane {

inline constexpr float kTint = 0.6f;
inline constexpr float kFrostMix = 0.89f;
inline constexpr float kFrostEdge = 1.15f;
inline constexpr float kLineWidthCss = 0.3f;

inline void Paint(lg::Painter& painter, const lg::Control& owner, const lg::Rect& r, float radius, float alpha,
                  bool dark, lg::Color surface, lg::Material base, float rest_height = 48.0f,
                  const GlassOverlay* overlays = nullptr, int overlay_count = 0, const GlassLight* light = nullptr,
                  const GlassShape* neighbor = nullptr, float smooth_k = 0.0f, float neck_x = 0.0f,
                  float neck_w = 0.0f) {
    if (alpha <= 0.002f) return;
    GlassPaint p;
    p.shape = {r, radius};
    base.tint = kTint;
    base.tinted = false;
    base.color = {dark ? 0.0f : 1.0f, dark ? 0.0f : 1.0f, dark ? 0.0f : 1.0f, 0.0f};
    base.saturation = 1.5f;
    base.dispersion = 0.0f;
    base.cursor_light = false;
    base.line = dark ? lg::Color{1.0f, 1.0f, 1.0f, 0.79f * kLineWidthCss}
                     : lg::Color{0.0f, 0.0f, 0.0f, 0.08f * kLineWidthCss};
    p.material = base;
    p.dark = dark;
    p.surface = surface;
    p.alpha = alpha;
    p.has_lens = true;
    p.overlays = overlays;
    p.overlay_count = overlay_count;
    if (light) p.light = *light;   // 按下的光（GLOW），坐标相对面中心
    if (neighbor && smooth_k > 0.0f) {   // 与另一块玻璃融成一滴（取色器：面板从珠子里流出来）
        p.neighbors = neighbor;
        p.neighbor_count = 1;
        p.smooth_k = smooth_k;
        p.neck_x = neck_x;
        p.neck_w = neck_w;
    }
    kit::LayerLook look;
    look.tint = kTint;
    look.refraction = base.refraction;
    look.dispersion = 0.0f;
    look.light = 0.0f;
    look.shadow = 0.0f;
    p.lens = kit::LayerLens(rest_height, 0.0f, look);
    p.lens.blur_center = kFrostMix * base.frost_lod;
    p.lens.blur_edge = std::min(1.0f, kFrostMix * kFrostEdge) * base.frost_lod;
    p.lens.bend_curve = 12.0f;
    p.lens.bend_depth = 0.7f;
    p.lens.shadow_opacity = 0.0f;
    PaintGlass(painter, owner, p);
}

}  // namespace lg::pane
