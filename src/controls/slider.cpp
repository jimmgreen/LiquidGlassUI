// slider.cpp —— 玻璃滑块，照抄 RangeSlider.tsx（TRACK 32、LENS 245×120、REST 132×68、PRESS_LEAD 22）。
#include "lg/Slider.h"
#include "lg/Type.h"
#include "lg/Core.h"
#include <algorithm>
#include <cmath>

namespace lg {

namespace {
constexpr uint32_t kVkPrior = 0x21, kVkNext = 0x22, kVkEnd = 0x23, kVkHome = 0x24;
constexpr uint32_t kVkLeft = 0x25, kVkUp = 0x26, kVkRight = 0x27, kVkDown = 0x28;
constexpr float kTrack = 32.0f;
constexpr float kLensW = 245.0f, kLensH = 120.0f;
constexpr float kRestW = 132.0f, kRestH = 68.0f;
constexpr float kPressLead = 22.0f;
constexpr float kHeader = 19.5f, kHeaderGap = 8.0f;   // text-[13px] 行（行高 1.5）+ gap-2
constexpr float kIconGap = 16.0f;                      // gap-4
}

Slider& Slider::Value(float value) {
    value = std::clamp(value, std::min(min_, max_), std::max(min_, max_));
    if (value_ != value) {
        value_ = value;
        Animate();
    }
    return *this;
}
Slider& Slider::Range(float minimum, float maximum) {
    min_ = minimum;
    max_ = maximum;
    return Value(value_);
}
Slider& Slider::Step(float step) {
    step_ = std::max(0.0f, step);
    return *this;
}
Slider& Slider::Label(std::wstring_view label) {
    label_ = std::wstring(label);
    RelayoutParent();
    return *this;
}
Slider& Slider::ShowValue(bool show) {
    show_value_ = show;
    RelayoutParent();
    return *this;
}
Slider& Slider::AccentColor(lg::Color color) {
    accent_ = color;
    Invalidate();
    return *this;
}
Slider& Slider::SizeClass(SliderSize size) {
    size_ = size;
    RelayoutParent();
    return *this;
}
Slider& Slider::RestFrost(float frost) { rest_frost_ = Clamp01(frost); Invalidate(); return *this; }
Slider& Slider::Refraction(float r) { refraction_ = std::max(0.0f, r); Invalidate(); return *this; }
Slider& Slider::Dispersion(float d) { dispersion_ = std::max(0.0f, d); Invalidate(); return *this; }
Slider& Slider::RimIntensity(float r) { rim_ = std::max(0.0f, r); Invalidate(); return *this; }
Slider& Slider::Magnification(float m) { mag_ = std::max(0.0f, m); Invalidate(); return *this; }
Slider& Slider::MotionStretch(float s) { motion_stretch_ = std::max(0.0f, s); return *this; }

float Slider::Unit() const noexcept {
    switch (size_) {
    case SliderSize::Small: return 8.0f / kTrack;
    case SliderSize::Large: return 18.0f / kTrack;
    case SliderSize::XLarge: return 26.0f / kTrack;
    default: return 12.0f / kTrack;
    }
}

float Slider::Fraction() const noexcept {
    return max_ > min_ ? Clamp01((value_ - min_) / (max_ - min_)) : 0.0f;
}

float Slider::HeaderHeight() const noexcept {
    return (label_.empty() && !show_value_) ? 0.0f : kHeader + kHeaderGap;
}

lg::Size Slider::Measure(lg::Size available, const lg::Theme&) {
    const float w = available.w > 0.0f && available.w < 1e5f ? std::min(available.w, 448.0f) : 280.0f;   // max-w-md
    return {w, HeaderHeight() + kRestH * Unit() + 8.0f};
}

float Slider::IconSize() const noexcept { return std::max(14.0f, kTrack * Unit() + 4.0f); }

Slider& Slider::Icons(lg::Icon start, lg::Icon end) {
    start_icon_ = start;
    end_icon_ = end;
    Invalidate();
    return *this;
}

lg::Rect Slider::AreaRect() const {
    const float top = absolute_.y + HeaderHeight();
    const float lead = start_icon_ != lg::Icon::None ? IconSize() + kIconGap : 0.0f;
    const float tail = end_icon_ != lg::Icon::None ? IconSize() + kIconGap : 0.0f;
    return {absolute_.x + lead, top, std::max(1.0f, absolute_.w - lead - tail), kRestH * Unit() + 8.0f};
}

kit::Lens Slider::CurrentLens() const {
    kit::Optics o = kit::SliderOptics();
    o.refraction = refraction_;
    o.dispersion = dispersion_;
    o.rim_intensity = rim_;
    o.magnification = mag_;
    kit::Lens lens = kit::PressedLens(press_.x, kRestW, kRestH, kLensW, kLensH, rest_frost_, o);
    lens.unit = Unit();
    lens.frost_center = {1.0f, 1.0f, 1.0f};
    lens.frost_edge = {0.914f, 0.922f, 0.937f};   // #e9ebef
    return lens;
}

float Slider::GlassCenterX(const kit::Lens& lens) const {
    const float length = std::max(AreaRect().w / Unit(), 1.0f);
    const float pc = kit::Saturate(press_.x);
    const float inset = lens.hx * (1.0f - 0.44f * pc);
    return std::min(length - inset, std::max(inset, value_spring_.x * length - kPressLead * pc));
}

void Slider::PaintHeader(lg::Painter& painter, const lg::Theme& theme, bool prepare) {
    if (HeaderHeight() <= 0.0f) return;
    // RangeSlider.tsx：px-1、text-[13px] font-medium；标签 neutral-900 / 白，数值 neutral-500。
    label_run_.Set(label_, type::kCaption, type::kMedium);
    if (show_value_) {
        value_text_ = std::to_wstring(static_cast<long long>(std::lround(value_)));
        value_run_.Set(value_text_, type::kCaption, type::kMedium);
    }
    const lg::Rect row{absolute_.x + 4.0f, absolute_.y, std::max(0.0f, absolute_.w - 8.0f), kHeader};
    lg::Color ink = IsDarkTheme(theme) ? lg::Color{1, 1, 1, 1} : neutral::k900;
    lg::Color muted = neutral::k500;
    if (!Enabled()) {
        ink.a *= 0.4f;
        muted.a *= 0.4f;
    }
    const lg::Color back = Surface(theme);
    if (!label_.empty()) {
        const lg::Point at{row.x, row.y + (row.h - label_run_.Size().h) * 0.5f};
        if (prepare) label_run_.Prepare(painter, at, ink, back);
        else label_run_.Draw(painter, at, ink, back);
    }
    if (show_value_) {
        const lg::Point at{row.Right() - value_run_.Size().w, row.y + (row.h - value_run_.Size().h) * 0.5f};
        if (prepare) value_run_.Prepare(painter, at, muted, back);
        else value_run_.Draw(painter, at, muted, back);
    }
}

void Slider::Prepare(lg::Painter& painter, const lg::Theme& theme) { PaintHeader(painter, theme, true); }

void Slider::Draw(lg::Painter& painter, const lg::Theme& theme) {
    PaintHeader(painter, theme, false);
    const bool dark = IsDarkTheme(theme);
    const float u = Unit();
    const lg::Rect area = AreaRect();
    const float cy = area.y + area.h * 0.5f;
    const float th = kTrack * u;
    const lg::Rect track{area.x, cy - th * 0.5f, area.w, th};
    const lg::Color accent = accent_.a > 0.0f ? accent_ : tokens::kAccent;

    // 透镜下方：轨道 + 填充（draw.ts drawTrack：填充至少一个轨道高度）。
    const float fill_end = area.x + value_spring_.x * area.w;
    GlassOverlay layers[2];
    int n = 0;
    layers[n++] = {OverlayKind::Rect, track, th * 0.5f, dark ? tokens::kDarkTrack : tokens::kLightTrack};
    if (fill_end > area.x) {
        const float end = std::max(area.x + th, fill_end);
        layers[n++] = {OverlayKind::Rect, {area.x, track.y, end - area.x, th}, th * 0.5f, accent};
    }

    // 轨道与填充画在页面上（网站画在 canvas 底层），透镜再把它弯折。
    for (int i = 0; i < n; ++i) painter.FillRoundedRect(layers[i].rect, layers[i].radius, layers[i].color);

    kit::Lens lens = CurrentLens();
    const float sx = 1.0f + std::fabs(stretch_), sy = 1.0f - std::fabs(stretch_) * 0.45f;
    const float gx = area.x + GlassCenterX(lens) * u;
    const float hx = lens.hx * sx * u, hy = lens.hy * sy * u;
    const lg::Rect glass{gx - hx, cy - hy, hx * 2.0f, hy * 2.0f};

    GlassPaint g;
    g.shape = {glass, std::min(std::max(0.0f, lens.radius) * u, std::min(hx, hy))};
    g.material = ResolveMaterial();
    g.material.optics = GlassOptics::Kit;
    g.material.tinted = false;
    g.has_lens = true;
    g.lens = lens;
    g.mode = KitMode::Refract;
    g.press = press_.x;
    g.dark = dark;
    g.surface = Surface(theme);
    g.alpha = Enabled() ? 1.0f : 0.4f;
    g.overlays = layers;
    g.overlay_count = n;
    FillLight(g, glass, dark);
    if (!PaintGlass(painter, *this, g)) painter.FillRoundedRect(glass, glass.h * 0.5f, tokens::kKnob);
    // 两端图标在玻璃之上（relative z-10），neutral-500。
    lg::Color icon_ink = neutral::k500;
    if (!Enabled()) icon_ink.a *= 0.4f;
    const float is = IconSize();
    if (start_icon_ != lg::Icon::None) {
        DrawIcon(painter, start_icon_, {absolute_.x, cy - is * 0.5f, is, is}, icon_ink);
    }
    if (end_icon_ != lg::Icon::None) {
        DrawIcon(painter, end_icon_, {absolute_.Right() - is, cy - is * 0.5f, is, is}, icon_ink);
    }
    if (FocusVisible()) DrawFocusRing(painter, track, th * 0.5f, 4.0f);   // outline-2 offset-4
}

void Slider::SetFraction(float f) {
    const float raw = min_ + Clamp01(f) * (max_ - min_);
    Commit(step_ > 0.0f ? std::round(raw / step_) * step_ : raw);
}

void Slider::Commit(float value) {
    const float before = value_;
    Value(value);
    if (value_ != before && change_) change_(value_);
}

void Slider::OnMouseDown(lg::Point local, uint32_t) {
    if (!Enabled() || dragging_) return;
    dragging_ = true;
    moved_ = false;
    before_ = value_;
    pointer_ = local;
    const float u = Unit();
    const kit::Lens lens = CurrentLens();
    float start = Fraction();
    const lg::Rect area = AreaRect();
    const float ax = local.x - (area.x - absolute_.x);   // 相对轨道左端
    if (std::fabs(ax / u - GlassCenterX(lens)) > lens.hx + 8.0f) {
        start = ax / std::max(1.0f, area.w);
        SetFraction(start);
    }
    start_x_ = local.x;
    start_fraction_ = start;
    const float gx = area.x + GlassCenterX(lens) * u, cy = area.y + area.h * 0.5f;
    BeginPress(local, {gx - lens.hx * u, cy - lens.hy * u, lens.hx * 2 * u, lens.hy * 2 * u}, false);
}

void Slider::OnMouseMove(lg::Point local, uint32_t buttons) {
    GlassOf::OnMouseMove(local, buttons);
    if (!dragging_) return;
    const float dx = local.x - start_x_;
    if (std::fabs(dx) > 3.0f) moved_ = true;
    SetFraction(start_fraction_ + dx / std::max(1.0f, AreaRect().w));
}

void Slider::OnMouseUp(lg::Point, uint32_t) {
    if (!dragging_) return;
    dragging_ = false;
    EndPress();
}

bool Slider::OnKey(uint32_t vk) {
    if (!Enabled()) return false;
    const float step = step_ > 0.0f ? step_ : (max_ - min_) / 100.0f;
    const float large = (max_ - min_) / 10.0f;
    switch (vk) {
    case kVkLeft: case kVkDown: Commit(value_ - step); return true;
    case kVkRight: case kVkUp: Commit(value_ + step); return true;
    case kVkNext: Commit(value_ - large); return true;
    case kVkPrior: Commit(value_ + large); return true;
    case kVkHome: Commit(min_); return true;
    case kVkEnd: Commit(max_); return true;
    default: return false;
    }
}

bool Slider::AutomationSetRange(double value) {
    Commit(static_cast<float>(value));
    return true;
}

bool Slider::TickMotion(float dt) {
    bool moving = GlassOf::TickMotion(dt);
    const float f = Fraction();
    if (MotionScale() <= 0.0f) {
        value_spring_.Snap(f);
        stretch_ = 0.0f;
        return moving;
    }
    moving = value_spring_.Step(f, {30.0f, 1.0f}, dt) || moving;   // motionSmoothing 30
    const float length = std::max(AreaRect().w / Unit(), 1.0f);
    const float speed = value_spring_.v * length;
    const float target = std::clamp(speed * 3e-5f * motion_stretch_, -0.04f, 0.04f);
    stretch_ += (target - stretch_) * std::min(1.0f, dt * 18.0f);
    return moving || std::fabs(stretch_) > 1e-4f;
}

} // namespace lg
