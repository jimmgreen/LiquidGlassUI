// lg/Kit.h —— 网站组件库（liquidglass.onemorethink.dev，MIT，bilalgursen/liquid-glass）的
// 弹簧、光、拉拽常量与透镜状态。数值逐个照抄 engine.ts（SPRINGS / GLOW / LIGHT / PULL / COHESION）
// 与 controls/glass/physics.ts（sliderOptics / pressedLens）；不依赖 LUMEN，单测与预览可直接用。
// “The look lives in the exact shader constants and spring values”——不要随手调。
#pragma once
#include <algorithm>
#include <cmath>

namespace lg::kit {

// 透镜光照按 120 设计单位高度设计（engine.ts DESIGN_HEIGHT）。
inline constexpr float kDesignHeight = 120.0f;

inline float Lerp(float a, float b, float t) noexcept { return a + (b - a) * t; }
inline float Saturate(float v) noexcept { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }
// 一阶指数趋近（悬停辉光、平滑滚动等）：每帧走剩余差值的 1 − e^(−speed·dt)，差值 ≤ epsilon 时吸附到位并返回 false。
// 与原 LUMEN EaseTo 数值完全一致（LumenPDF 迁移时动画手感不变）。
inline bool EaseTo(float& value, float target, float dt, float speed = 12.0f, float epsilon = 0.002f) noexcept {
    const float diff = target - value;
    if (std::fabs(diff) <= epsilon) {
        value = target;
        return false;
    }
    value += diff * (1.0f - std::exp(-speed * dt));
    return true;
}
inline float Smooth(float e0, float e1, float x) noexcept {
    if (!(e1 != e0)) return x < e0 ? 0.0f : 1.0f;   // 两端重合：阶跃（原来 0/0 = NaN）
    const float t = Saturate((x - e0) / (e1 - e0));
    return t * t * (3.0f - 2.0f * t);
}

// ---- 弹簧（engine.ts stepSpring：解析解，任意 dt 稳定）----
struct SpringParam {
    float omega;   // 速度 rad/s
    float zeta;    // 阻尼比（< 1 回弹）
};

// SwiftUI/Glass HQ 式（时长, 回弹）→ (omega, zeta)。
inline constexpr SpringParam FromDuration(float seconds, float bounce) noexcept {
    return {6.28318530718f / seconds, 1.0f - bounce};
}

inline constexpr SpringParam kPress{16.0f, 0.6f};
inline constexpr SpringParam kHoverX{17.0f, 0.42f};   // 宽高不同速且欠阻尼：像液滴一样错相晃动
inline constexpr SpringParam kHoverY{12.0f, 0.34f};
inline constexpr SpringParam kSlide{14.0f, 0.75f};    // 透镜滑向新选项
inline constexpr SpringParam kDrag{40.0f, 0.999f};    // 拖动时透镜跟手

struct Spring {
    float x = 0.0f;
    float v = 0.0f;

    // 返回 true 表示仍在运动。
    bool Step(float target, SpringParam p, float dt) noexcept {
        const float d = x - target;
        const float omega = p.omega, zeta = p.zeta;
        if (zeta > 0.9995f) {
            const float b = v + omega * d;
            const float e = std::exp(-omega * dt);
            x = target + (d + b * dt) * e;
            v = (v - omega * b * dt) * e;
        } else {
            const float wd = omega * std::sqrt(1.0f - zeta * zeta);
            const float b = (v + zeta * omega * d) / wd;
            const float e = std::exp(-zeta * omega * dt);
            const float c = std::cos(wd * dt), s = std::sin(wd * dt);
            const float xx = (d * c + b * s) * e;
            x = target + xx;
            v = e * wd * (b * c - d * s) - zeta * omega * xx;
        }
        // 阈值随目标缩放，像素级弹簧不会在看不见的尾巴上空转。
        const float scale = std::max(1.0f, std::fabs(target));
        const bool settled = std::fabs(x - target) < 5e-4f * scale && std::fabs(v) < 0.005f * scale;
        if (settled) {
            x = target;
            v = 0.0f;
        }
        return !settled;
    }
    void Snap(float target) noexcept {
        x = target;
        v = 0.0f;
    }
};

// ---- 按钮（glass-layer.tsx）----
inline constexpr float kPressScale = 1.08f;
inline constexpr float kHoverScale = 1.04f;
inline constexpr float kHoverGrow = 0.08f;    // 悬停膨胀 = 高度 × 0.08（宽高各走自己的弹簧）
inline constexpr float kMaxGrowPx = 6.0f;

// ---- GLOW：按钮按下时光从按点进入玻璃（只提亮，不改色）----
struct GlowSet {
    float amount = 3.55f;
    float stack = 3.0f;
    float reach = 1.65f;     // × 控件高度
    float spread = 3.0f;     // 消退时再扩散 × 高度
    float hold = 0.2f;       // 秒
    float rise_speed = 60.0f;
    float fade_speed = 5.5f;
    float spread_speed = 5.0f;
};
inline constexpr GlowSet kGlow{};
inline constexpr GlowSet kGlowSmall{3.55f, 3.0f, 0.7f, 0.7f, 0.2f, 24.0f, 5.5f, 5.0f};
inline constexpr GlowSet kGlowBrief{3.55f, 3.0f, 1.65f, 3.0f, 0.05f, 90.0f, 11.0f, 10.0f};

// ---- LIGHT：任何玻璃被按住时，按点处白光，跟随按住时长（Glass HQ liquid-glass 0.0.2）----
struct LightSet {
    float strength = 0.3f;        // 浅色页面
    float strength_dark = 0.16f;  // 深色页面
    float size = 0.9f;            // × 较长边
    float size_min = 36.0f;
    float size_max = 180.0f;
    SpringParam rise = FromDuration(0.24f, 0.2f);
    SpringParam fade = FromDuration(0.42f, 0.0f);
};
inline constexpr LightSet kLight{};

// ---- PULL：按住拖动，按钮跟随一小段并沿拉拽方向拉长（Glass HQ）----
struct PullSet {
    float small_until = 72.0f;
    float small_reach = 4.0f;
    float small_reach_per_px = 0.15f;
    float reach = 3.0f;
    float reach_per_px = 0.04f;
    float reach_max = 10.0f;
    float resistance = 0.55f;
    float stretch = 0.5f;
    float small_stretch_max = 0.2f;
    float stretch_max = 0.12f;
    SpringParam release = FromDuration(0.5f, 0.42f);
};
inline constexpr PullSet kPull{};


// engine.ts rubberBand()：越拉越难拉。
inline float RubberBand(float offset, float limit, float resistance = 0.55f) noexcept {
    if (!(limit > 0.0f)) return 0.0f;
    const float sign = offset < 0.0f ? -1.0f : 1.0f;
    return sign * limit * (1.0f - 1.0f / ((std::fabs(offset) * resistance) / limit + 1.0f));
}

// engine.ts stepPull()：按住的指针拖着按钮走一小段，并沿拉拽方向拉长。
// 注意：sx·sy = sqrt((1+kx)(1+ky)) >= 1，并不面积守恒（照抄网站公式，视觉以它为准；见 docs/invariants.md I11）。
// 宿主漂移（drift）项在桌面控件里恒为 0。
struct PullState {
    Spring x{}, y{};
    float sx = 1.0f, sy = 1.0f;

    // held：指针按住；(px, py) = 指针相对控件静止中心；(ax, ay) = 按下时的位置（同坐标系）。
    bool Step(bool held, float px, float py, float ax, float ay, float w, float h, float dt) noexcept {
        const PullSet& P = kPull;
        const float size = std::max(std::max(w, h), 1.0f);
        const bool is_small = size <= P.small_until;
        float tx = 0.0f, ty = 0.0f;
        if (held) {
            const float dx = is_small ? px - ax : px - std::clamp(px, -w * 0.5f, w * 0.5f);
            const float dy = is_small ? py - ay : py - std::clamp(py, -h * 0.5f, h * 0.5f);
            const float limit = is_small ? P.small_reach + P.small_reach_per_px * size
                                      : std::min(P.reach_max, P.reach + P.reach_per_px * size);
            tx = RubberBand(dx, limit, P.resistance);
            ty = RubberBand(dy, limit, P.resistance);
        }
        const SpringParam sp = held ? SpringParam{6.28318530718f / (0.18f + 5e-4f * size), 1.0f} : P.release;
        bool moving = x.Step(tx, sp, dt);
        moving = y.Step(ty, sp, dt) || moving;
        const float most = is_small ? P.small_stretch_max : P.stretch_max;
        const float kx = std::min(most, P.stretch * std::fabs(x.x) / std::max(w, 1.0f) + 7e-5f * std::fabs(x.v));
        const float ky = std::min(most, P.stretch * std::fabs(y.x) / std::max(h, 1.0f) + 7e-5f * std::fabs(y.v));
        sx = (1.0f + kx) / std::sqrt(1.0f + ky);
        sy = (1.0f + ky) / std::sqrt(1.0f + kx);
        return held || moving;
    }
};

// ---- COHESION：两块按钮玻璃靠近时像两滴液体融成一体 ----
inline float CohesionSoftness(float height) noexcept {
    return std::clamp(1.2f * height, 2.0f, 6.0f);
}

// ---- 透镜状态（设计单位；unit = 每设计单位多少 DIP）----
struct Rgb {
    float r = 1.0f, g = 1.0f, b = 1.0f;
};

struct Lens {
    float hx = 0, hy = 0, radius = 0;
    float bevel = 0, refract = 0, mag = 0, disp = 0;
    float blur_center = 0, blur_edge = 0, frost = 0;
    float rim = 0, caustic = 0, inner = 0, top_refl = 0, top_base = 0.02f;
    float fresnel = 0.02f;
    float shadow_opacity = 0, shadow_softness = 0, shadow_offset = 0;
    float band = 0;                 // 方角透镜的弯折带（设计单位，0 = 无）
    float bend_curve = 0.0f;        // 弯折曲线指数（0 = 自动：清透 1.6、卡片 12；弹出面 CARD.bendCurve 12）
    float bend_depth = 0.0f;        // 弯折带深度 × 0.35（0 = 自动：清透 1、卡片 0.7）
    float edge_clear = 0.0f;
    Rgb frost_center{0.98f, 0.98f, 0.99f};
    Rgb frost_edge{0.89f, 0.89f, 0.91f};
    bool runtime_palette = true;    // true = runtime.ts 边缘光配色（冷暖/蓝色反弹），false = engine.ts
    float unit = 1.0f;              // DIP / 设计单位
};

// physics.ts GlassOptics：滑块（hero slider）默认值，开关/勾选/滑块共用。
struct Optics {
    float refraction = 37.0f;
    float rest_refraction = 6.0f;
    float bevel_width = 62.0f;
    float corner_radius = 126.0f;
    float magnification = 0.0f;
    float dispersion = 0.12f;
    float blur_center = 0.35f;
    float blur_edge = 2.2f;
    float frost_blur = 4.0f;
    float rim_intensity = 0.55f;
    float top_reflection = 0.3f;
    float inner_shading = 0.1f;
    float caustic_strength = 0.08f;
    float shadow_opacity = 0.12f;
    float shadow_softness = 34.0f;
    float shadow_offset = 22.0f;
};

inline Optics SliderOptics() noexcept { return {}; }

// 把为 120 单位透镜设计的空间量缩放到另一透镜高度。
inline Optics ScaleOptics(Optics o, float k) noexcept {
    o.refraction *= k;
    o.rest_refraction *= k;
    o.bevel_width *= k;
    o.shadow_softness *= k;
    o.shadow_offset *= k;
    return o;
}

// 小的静止药丸 ↔ 按住时的大透镜（physics.ts pressedLens）。press 可随弹簧过冲。
inline Lens PressedLens(float press, float rest_w, float rest_h, float lens_w, float lens_h,
                        float frost_at_rest, const Optics& o) noexcept {
    const float p = std::clamp(press, -0.12f, 1.15f);
    const float pc = Saturate(press);
    Lens l;
    l.hx = Lerp(rest_w * 0.5f, lens_w * 0.5f, p);
    l.hy = Lerp(rest_h * 0.5f, lens_h * 0.5f, p);
    const float frost = frost_at_rest * (1.0f - pc);
    const float clear = 1.0f - frost;
    l.radius = std::min(Lerp(rest_h * 0.5f, o.corner_radius, pc), std::min(l.hx, l.hy) - 1.0f);
    l.bevel = std::max(Lerp(rest_h * 0.42f, o.bevel_width, pc), 2.0f);
    l.refract = Lerp(o.rest_refraction, o.refraction, pc) * Lerp(0.06f, 1.0f, clear);
    l.mag = o.magnification * pc;
    l.disp = o.dispersion * clear;
    l.blur_center = Lerp(o.blur_center, o.frost_blur, frost);
    l.blur_edge = Lerp(o.blur_edge, o.frost_blur, frost);
    l.frost = frost;
    l.rim = o.rim_intensity * Lerp(0.04f, 1.0f, clear);
    l.caustic = o.caustic_strength * clear;
    l.inner = o.inner_shading * clear;          // 全磨砂（白）药丸是平的：无内阴影、无顶部变暗
    l.top_refl = o.top_reflection * clear;
    l.shadow_opacity = o.shadow_opacity * Lerp(0.55f, 1.0f, pc) * clear;   // 只有清透玻璃投影
    l.shadow_softness = o.shadow_softness * Lerp(0.6f, 1.0f, pc);
    l.shadow_offset = o.shadow_offset * Lerp(0.5f, 1.0f, pc);
    l.top_base = 0.0f;              // runtime.ts 着色器没有 uTopBase
    l.fresnel = 0.02f;
    l.runtime_palette = true;
    return l;
}

// glass-layer.tsx：按钮/按钮组/徽章等“图层玻璃”的透镜（engine.ts 光照）。
// h_dip = 静止高度；press 为按压弹簧；tint = clear 玻璃覆盖率（默认 0.6）。
struct LayerLook {
    float tint = 0.6f;
    float refraction = 1.0f;   // × 折射
    float dispersion = 0.12f;
    float magnify = 0.0f;
    float light = 1.0f;        // strength：边缘光/内阴影/顶部反射/焦散的总强度（0 = 平的液体）
    float shadow = 1.0f;
    float rim = 1.0f, fresnel = 1.0f, inner = 1.0f, reflection = 1.0f, caustic = 1.0f;
    float bevel = 1.0f;
    float clear_blur = 0.35f, clear_blur_edge = 2.2f;
    bool swell = true;         // false = 卡片：不随指针变化，阴影减半
};

inline Lens LayerLens(float h_dip, float press, const LayerLook& o) noexcept {
    const float pc = Saturate(press);
    const float strength = std::max(std::clamp(o.light, 0.0f, 3.0f), 1e-4f);
    Lens l;
    l.unit = h_dip / kDesignHeight;
    l.bevel = Lerp(kDesignHeight * 0.42f, 62.0f, pc) * std::max(0.05f, o.bevel);
    l.refract = Lerp(44.0f, 37.0f, pc) * std::max(0.0f, o.refraction);
    l.mag = std::max(0.0f, o.magnify);
    l.disp = std::max(0.0f, o.dispersion);
    l.blur_center = std::max(0.0f, o.clear_blur);
    l.blur_edge = std::max(0.0f, o.clear_blur_edge);
    l.frost = Saturate(o.tint);
    // engine.ts：uShadow = shadow × strength，而 glass-layer 先除以 strength，二者独立。
    l.shadow_opacity = 0.12f * Lerp(0.55f, 1.0f, pc) * std::max(0.0f, o.shadow);
    l.shadow_softness = 34.0f * Lerp(0.6f, 1.0f, pc);
    l.shadow_offset = 22.0f * Lerp(0.5f, 1.0f, pc);
    l.band = l.bevel * 0.35f;   // 仅方角透镜使用（宿主在 radius 小于半高时启用）
    l.rim = 0.55f * strength * o.rim;
    l.caustic = 0.08f * strength * o.caustic;
    l.inner = 0.1f * strength * o.inner;
    l.top_refl = 0.3f * strength * o.reflection;
    l.top_base = 0.02f * strength * o.reflection;
    l.fresnel = 0.02f * o.fresnel;
    l.edge_clear = 0.2f;
    l.runtime_palette = false;
    return l;
}

} // namespace lg::kit
