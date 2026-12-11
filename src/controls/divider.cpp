// divider.cpp —— lg::Divider：刻进玻璃的接缝（暗线 + 高光），两端渐隐；可带一颗融合的玻璃胶囊标签。
#include "lg/Divider.h"
#include "lg/Type.h"
#include "lg/GlassPaint.h"
#include "lg/Kit.h"
#include <algorithm>
#include <cmath>

namespace lg {
namespace {

constexpr float kCapH = 24.0f;        // 胶囊高
constexpr float kCapPadX = 11.0f;
constexpr float kFont = type::kCaption;
constexpr float kThread = 3.0f;       // 玻璃细丝粗细
constexpr float kThreadLen = 26.0f;   // 细丝长度（两侧各一段）
constexpr float kFuse = 9.0f;         // 细丝与胶囊的融合半径
constexpr float kFadeMax = 32.0f;
constexpr float kFadeFrac = 0.18f;
constexpr float kTuck = 10.0f;       // 刻痕伸进细丝下面再淡掉的长度

lg::Color Clear(lg::Color c) noexcept { return {c.r, c.g, c.b, 0.0f}; }

}  // namespace

Divider& Divider::Vertical(bool value) {
    if (vertical_ == value) return *this;
    vertical_ = value;
    RelayoutParent();
    Invalidate();
    return *this;
}

Divider& Divider::Inset(float value) {
    inset_ = std::max(0.0f, value);
    Invalidate();
    return *this;
}

Divider& Divider::Strong(bool value) {
    strong_ = value;
    Invalidate();
    return *this;
}

Divider& Divider::Fade(bool value) {
    fade_ = value;
    Invalidate();
    return *this;
}

Divider& Divider::Ink(lg::Color color) {
    ink_ = color;
    Invalidate();
    return *this;
}

Divider& Divider::Text(std::wstring_view text) {
    text_ = std::wstring(text);
    RelayoutParent();
    Invalidate();
    return *this;
}

lg::Size Divider::Measure(lg::Size, const lg::Theme&) {
    if (HasLabel()) {
        run_.Set(text_, kFont, 500);
        return {std::ceil(run_.Size().w) + kCapPadX * 2.0f + kThreadLen * 2.0f, kCapH};
    }
    return vertical_ ? lg::Size{2.0f, 0.0f} : lg::Size{0.0f, 2.0f};
}

lg::Rect Divider::Capsule() const {
    const lg::Rect r = AbsoluteBounds();
    const float w = std::ceil(run_.Size().w) + kCapPadX * 2.0f;
    return {std::round(r.x + (r.w - w) * 0.5f), std::round(r.y + (r.h - kCapH) * 0.5f), w, kCapH};
}

void Divider::Groove(lg::Painter& painter, float from, float to, float at, bool fade_lo, bool fade_hi, lg::Color shade,
                     lg::Color light) const {
    const float len = to - from;
    if (len <= 0.5f) return;
    const float f = fade_ ? std::min(kFadeMax, len * kFadeFrac) : 0.0f;
    // 不渐隐的一端接着玻璃细丝：也收一小段（藏在细丝下面），避免硬接处冒出亮点。
    const float lo = fade_lo ? f : std::min(kTuck, len * 0.5f), hi = fade_hi ? f : std::min(kTuck, len * 0.5f);
    // 两条 1px：暗线在前（上 / 左），高光紧贴其后。
    for (int line = 0; line < 2; ++line) {
        const lg::Color c = line == 0 ? shade : light;
        if (c.a <= 0.0f) continue;
        const float o = at + static_cast<float>(line);
        auto seg = [&](float a, float b) -> lg::Rect {
            return vertical_ ? lg::Rect{o, a, 1.0f, b - a} : lg::Rect{a, o, b - a, 1.0f};
        };
        if (lo > 0.5f) {
            const lg::Color st[2] = {Clear(c), c};
            FillGradient(painter, seg(from, from + lo), 0.0f, st, 2, vertical_);
        }
        if (to - hi > from + lo) painter.FillRect(seg(from + lo, to - hi), c);
        if (hi > 0.5f) {
            const lg::Color st[2] = {c, Clear(c)};
            FillGradient(painter, seg(to - hi, to), 0.0f, st, 2, vertical_);
        }
    }
}

void Divider::Prepare(lg::Painter& painter, const lg::Theme& theme) {
    if (!HasLabel()) return;
    const lg::PageColors p = lg::PageOf(*this, theme);
    run_.Set(text_, kFont, 500);
    run_.Prepare(painter, run_.CenterIn(Capsule()), p.muted_fg, p.stage);
}

void Divider::Draw(lg::Painter& painter, const lg::Theme& theme) {
    const lg::Rect r = AbsoluteBounds();
    const lg::PageColors p = lg::PageOf(*this, theme);
    const bool dark = p.dark;
    const float k = strong_ ? 1.6f : 1.0f;
    lg::Color shade = ink_.a > 0.0f ? ink_ : (dark ? lg::Color{0.0f, 0.0f, 0.0f, 0.45f} : lg::Color{0.0f, 0.0f, 0.0f, 0.10f});
    if (ink_.a <= 0.0f) shade.a = std::min(1.0f, shade.a * k);
    const lg::Color light = dark ? lg::Color{1.0f, 1.0f, 1.0f, std::min(1.0f, 0.07f * k)}
                                 : lg::Color{1.0f, 1.0f, 1.0f, std::min(1.0f, 0.85f * k)};

    if (vertical_) {
        const float x = std::floor(r.x + r.w * 0.5f) - 1.0f;
        Groove(painter, r.y + inset_, r.Bottom() - inset_, x, true, true, shade, light);
        return;
    }
    const float y = std::floor(r.y + r.h * 0.5f) - 1.0f;
    if (!HasLabel()) {
        Groove(painter, r.x + inset_, r.Right() - inset_, y, true, true, shade, light);
        return;
    }

    // 标签：刻痕在细丝外端停下（不渐隐，接上玻璃），细丝与胶囊融成一滴。
    const lg::Rect cap = Capsule();
    const float cy = cap.y + cap.h * 0.5f;
    const lg::Rect left{cap.x - kThreadLen, cy - kThread * 0.5f, kThreadLen + kCapH * 0.5f, kThread};
    const lg::Rect right{cap.Right() - kCapH * 0.5f, cy - kThread * 0.5f, kThreadLen + kCapH * 0.5f, kThread};
    Groove(painter, r.x + inset_, left.x + kTuck, y, true, false, shade, light);
    Groove(painter, right.Right() - kTuck, r.Right() - inset_, y, false, true, shade, light);

    const GlassShape shapes[3] = {{cap, kCapH * 0.5f}, {left, kThread * 0.5f}, {right, kThread * 0.5f}};
    GlassPaint g;
    g.material = HostMaterial(*this);
    g.dark = dark;
    g.surface = p.stage;
    g.rest_height = kCapH;
    g.smooth_k = kFuse;
    // 胶囊：两侧细丝都是邻居；细丝：只与胶囊融合。光的落点相对各自中心，这里都用默认（正上方）。
    const GlassShape threads[2] = {shapes[1], shapes[2]};
    g.shape = shapes[0];
    g.neighbors = threads;
    g.neighbor_count = 2;
    const bool real = PaintGlass(painter, *this, g);
    for (int i = 1; i < 3; ++i) {
        GlassPaint t = g;
        t.shape = shapes[i];
        t.neighbors = &shapes[0];
        t.neighbor_count = 1;
        PaintGlass(painter, *this, t);
    }
    if (!real) {
        // 没有宿主：半透明白胶囊 + 细描边（网站 CSS 兜底同一语言）。
        painter.FillRoundedRect(cap, kCapH * 0.5f, dark ? lg::Color{1.0f, 1.0f, 1.0f, 0.08f} : lg::Color{1.0f, 1.0f, 1.0f, 0.7f});
        painter.StrokeRoundedRect(cap, kCapH * 0.5f, p.border, 1.0f);
    }
    run_.Draw(painter, run_.CenterIn(cap), p.muted_fg, p.stage);
}

}  // namespace lg
