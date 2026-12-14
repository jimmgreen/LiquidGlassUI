// crest.h —— 达成波：Sweep 换页那道四色波的控件尺度版本（内部头文件，不是公开 API）。
//   色带   沿一条轴扫过：pale 领头（最亮、很短，前沿迅速淡入）→ light → vivid（= 强调色）→ deep 拖尾、淡回底色，
//          与 Sweep 的 “pale 走在波前前面、deep 拖在后面” 同一个读法；颜色由强调色转色相 / 提亮 / 压暗得到，
//          不另引一套调色板，换了强调色也和谐。
//   时间   前沿位置走正弦缓入缓出（起步、冲过、落定），一遍约 1 s；只在“达成”的那一刻放一次
//          （进度到 100%、评到满分、走完最后一步），平时零开销。
#pragma once
#include "lg/Draw.h"
#include <algorithm>
#include <cmath>

namespace lg::crest {

struct Palette {
    lg::Color pale, light, vivid, deep;
};

inline lg::Color Mix(lg::Color a, lg::Color b, float t) noexcept {
    return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t, a.a + (b.a - a.a) * t};
}

// 色相旋转（HSL 里转，饱和度 / 亮度不变）。
inline lg::Color Hue(lg::Color c, float degrees) noexcept {
    const float mx = std::max({c.r, c.g, c.b}), mn = std::min({c.r, c.g, c.b});
    const float l = (mx + mn) * 0.5f, d = mx - mn;
    if (d < 1e-5f) return c;
    const float sat = l > 0.5f ? d / (2.0f - mx - mn) : d / (mx + mn);
    float h = mx == c.r ? (c.g - c.b) / d + (c.g < c.b ? 6.0f : 0.0f) : (mx == c.g ? (c.b - c.r) / d + 2.0f : (c.r - c.g) / d + 4.0f);
    h = std::fmod(h * 60.0f + degrees + 720.0f, 360.0f) / 360.0f;
    const float q = l < 0.5f ? l * (1.0f + sat) : l + sat - l * sat, pp = 2.0f * l - q;
    auto ch = [&](float t) {
        t = t - std::floor(t);
        if (t < 1.0f / 6.0f) return pp + (q - pp) * 6.0f * t;
        if (t < 0.5f) return q;
        if (t < 2.0f / 3.0f) return pp + (q - pp) * (2.0f / 3.0f - t) * 6.0f;
        return pp;
    };
    return {ch(h + 1.0f / 3.0f), ch(h), ch(h - 1.0f / 3.0f), c.a};
}

inline float Luma(lg::Color c) noexcept { return 0.2126f * c.r + 0.7152f * c.g + 0.0722f * c.b; }

// 领头那一侧朝更亮的邻近色相转（蓝 → 青、琥珀 → 金黄），拖尾朝反方向（蓝 → 紫、琥珀 → 橙红），
// 与 Sweep 套件调色板（青 → 蓝 → 紫）同一个读法。
inline Palette From(lg::Color accent) noexcept {
    const lg::Color white{1, 1, 1, accent.a}, black{0, 0, 0, accent.a};
    const float dir = Luma(Hue(accent, 16.0f)) >= Luma(Hue(accent, -16.0f)) ? 1.0f : -1.0f;
    return {Mix(Hue(accent, 20.0f * dir), white, 0.62f), Mix(Hue(accent, 12.0f * dir), white, 0.22f), accent,
            Mix(Mix(Hue(accent, -26.0f * dir), black, 0.08f), accent, 0.3f)};
}

// 色带上 d 处的颜色（d = (front − x) / len：0 = 前沿，1 = 尾端；带外 a = 0）。
inline lg::Color At(const Palette& p, float d) noexcept {
    auto clear = [](lg::Color c) { return lg::Color{c.r, c.g, c.b, 0.0f}; };
    constexpr float kLead = 0.05f;   // 前沿之前很短一段淡入
    if (d <= -kLead || d >= 1.0f) return clear(p.deep);
    if (d < 0.0f) return Mix(clear(p.pale), p.pale, (d + kLead) / kLead);
    if (d < 0.14f) return Mix(p.pale, p.light, d / 0.14f);
    if (d < 0.40f) return Mix(p.light, p.vivid, (d - 0.14f) / 0.26f);
    if (d < 0.70f) return Mix(p.vivid, p.deep, (d - 0.40f) / 0.30f);
    return Mix(p.deep, clear(p.deep), (d - 0.70f) / 0.30f);
}

// 波前的时间曲线：正弦缓入缓出——起步不拖（三次缓动头 200 ms 几乎不动，读成“慢半拍”），中段冲过、落定变慢。
// 珠子（评分 / 步骤）按它在色带上的位置取色：整颗珠换色比细液柱显眼得多，只染到 kBeadTint。
inline constexpr float kBeadTint = 0.72f;
inline lg::Color BeadTone(lg::Color accent, const Palette& p, float d) noexcept {
    const lg::Color c = At(p, d);
    return Mix(accent, {c.r, c.g, c.b, accent.a}, c.a * kBeadTint);
}

inline float EaseInOut(float t) noexcept {
    t = std::clamp(t, 0.0f, 1.0f);
    return 0.5f - 0.5f * std::cos(t * 3.14159265f);
}

// 把色带落在 area 里的那一段画出来（横向）：前沿在 front，带长 len；按 9 个采样点做渐变，
// 圆角取 radius（落在 area 端头时与 area 的圆角一致；带中间被圆的两端本来就淡到 0，看不出来）。
inline void Band(lg::Painter& painter, const lg::Rect& area, float radius, float front, float len, const Palette& p,
                 float alpha) {
    if (len <= 1.0f || alpha <= 0.0f) return;
    const float x0 = std::max(area.x, front - len), x1 = std::min(area.Right(), front + len * 0.05f);
    if (x1 - x0 < 0.5f) return;
    constexpr int kN = 9;
    lg::Color stops[kN];
    for (int i = 0; i < kN; ++i) {
        const float x = x0 + (x1 - x0) * static_cast<float>(i) / (kN - 1);
        lg::Color c = At(p, (front - x) / len);
        c.a *= alpha;
        stops[i] = c;
    }
    FillGradient(painter, {x0, area.y, x1 - x0, area.h}, std::min(radius, (x1 - x0) * 0.5f), stops, kN);
}

}  // namespace lg::crest
