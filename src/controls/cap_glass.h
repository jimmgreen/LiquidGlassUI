// cap_glass.h（库内部）—— 清透玻璃帽：Checkbox 的 useGlassCap 抽出来，给 RadioGroup 的滑动帽、
//   Progress 的珠子、Spinner 的圆盘共用。静止折射 = 按下折射 × 0.55（REST_BEND），按住膨胀 swell 倍；
//   形状可以不是正圆（w ≠ h：拉长的液滴）。overlays = 玻璃下方被弯折的色块（窗口 DIP）。
#pragma once
#include "lg/GlassPaint.h"
#include "lg/Kit.h"
#include <algorithm>

namespace lg::cap {

inline constexpr float kRestBend = 0.55f;

struct Spec {
    lg::Point center{};   // 窗口 DIP
    float w = 0.0f, h = 0.0f;   // 静止尺寸（DIP）
    float radius = -1.0f;       // DIP；< 0 = 胶囊（短边一半）
    float press = 0.0f;         // 膨胀弹簧值
    float swell = 1.18f;
    float alpha = 1.0f;
    bool dark = false;
    lg::Color surface{};
    lg::Material material{};
    const GlassOverlay* overlays = nullptr;
    int overlay_count = 0;
    const GlassLight* light = nullptr;
};

// 返回实际玻璃矩形（含膨胀）；画不出来（无宿主 / 特性级别不够）时 ok = false。
inline lg::Rect Paint(lg::Painter& painter, const lg::Control& owner, const Spec& s, bool* ok = nullptr) {
    const float u = std::max(s.h, 1.0f) / 100.0f;   // 设计单位：静止高度 = 100
    const float rw = s.w / u, rh = s.h / u;
    const float r_units = s.radius < 0.0f ? std::min(rw, rh) * 0.5f : s.radius / u;
    kit::Optics o = kit::ScaleOptics(kit::SliderOptics(), rh * s.swell / 120.0f);
    o.rest_refraction = o.refraction * kRestBend;
    o.corner_radius = r_units * s.swell;
    kit::Lens lens = kit::PressedLens(s.press, rw, rh, rw * s.swell, rh * s.swell, 0.0f, o);
    lens.radius = std::min(r_units * (lens.hy / (rh * 0.5f)), std::min(lens.hx, lens.hy));
    lens.unit = u;
    const lg::Rect glass{s.center.x - lens.hx * u, s.center.y - lens.hy * u, lens.hx * 2.0f * u, lens.hy * 2.0f * u};
    GlassPaint g;
    g.shape = {glass, std::min(lens.radius * u, std::min(glass.w, glass.h) * 0.5f)};
    g.material = s.material;
    g.material.optics = GlassOptics::Kit;
    g.material.tinted = false;
    g.has_lens = true;
    g.lens = lens;
    g.mode = KitMode::Refract;
    g.press = s.press;
    g.dark = s.dark;
    g.surface = s.surface;
    g.alpha = s.alpha;
    g.overlays = s.overlays;
    g.overlay_count = s.overlay_count;
    if (s.light) g.light = *s.light;
    const bool drawn = PaintGlass(painter, owner, g);
    if (ok) *ok = drawn;
    return glass;
}

}  // namespace lg::cap
