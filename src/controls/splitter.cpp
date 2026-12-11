// splitter.cpp —— lg::Splitter：刻进玻璃的接缝 + Slider 式玻璃握柄（磨砂药丸 ↔ 拖动时的清透透镜）。
#include "lg/Splitter.h"
#include "lg/Draw.h"
#include "lg/GlassPaint.h"
#include "lg/Material.h"
#include <algorithm>
#include <cmath>

namespace lg {
namespace {

constexpr uint32_t kVkReturn = 0x0D, kVkEnd = 0x23, kVkHome = 0x24;
constexpr uint32_t kVkLeft = 0x25, kVkUp = 0x26, kVkRight = 0x27, kVkDown = 0x28;
constexpr float kRestH = 68.0f;          // Slider 设计单位：静止药丸粗 68
constexpr float kLensH = 112.0f;         // 按住透镜粗 112
constexpr float kLensGrow = 40.0f;       // 透镜比药丸长出的设计单位
constexpr float kGrip = 6.0f;            // 握柄粗（DIP）
constexpr float kGripLen = 40.0f;        // 握柄长（DIP）
constexpr float kSwell = 0.25f;
constexpr float kBand = 6.0f;            // 接缝两侧命中半宽
constexpr float kStep = 16.0f;           // 键盘步长
constexpr float kMaxStretch = 0.25f;
constexpr kit::SpringParam kSwellSpring{17.0f, 0.42f};   // = kHoverX
constexpr kit::SpringParam kSnap{13.0f, 0.55f};          // 吸附 / 复位：水滴式回弹
constexpr kit::SpringParam kFollow{38.0f, 0.95f};        // 拖动跟手

float Clamp01(float v) noexcept { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }

}  // namespace

Splitter& Splitter::Vertical(bool stacked) {
    stacked_ = stacked;
    placed_ = false;
    RelayoutParent();
    return *this;
}

Splitter& Splitter::Position(float dip, bool animate) {
    placed_ = true;
    MoveTo(dip, animate);
    return *this;
}

float Splitter::Position() const noexcept { return target_; }

Splitter& Splitter::Ratio(float ratio) {
    ratio_ = std::clamp(ratio, 0.0f, 1.0f);
    placed_ = false;
    RelayoutParent();
    return *this;
}

Splitter& Splitter::MinSizes(float first, float second) {
    min_first_ = std::max(0.0f, first);
    min_second_ = std::max(0.0f, second);
    RelayoutParent();
    return *this;
}

Splitter& Splitter::Collapsible(bool first, bool second) {
    collapse_first_ = first;
    collapse_second_ = second;
    return *this;
}

Splitter& Splitter::OnMoved(std::function<void(float)> fn) {
    moved_ = std::move(fn);
    return *this;
}

float Splitter::Length() const noexcept {
    const lg::Rect a = AbsoluteBounds();
    return stacked_ ? a.h : a.w;
}

float Splitter::Clamp(float raw) const noexcept {
    const float len = Length();
    if (len <= 0.0f) return raw;
    if (collapse_first_ && raw < min_first_ * 0.5f) return 0.0f;
    if (collapse_second_ && raw > len - min_second_ * 0.5f) return len;
    const float lo = std::min(min_first_, len * 0.5f), hi = std::max(len - min_second_, len * 0.5f);
    return std::clamp(raw, lo, hi);
}

float Splitter::SeamAt() const noexcept { return std::clamp(pos_.x, 0.0f, std::max(0.0f, Length())); }

bool Splitter::NearSeam(lg::Point p) const noexcept {
    const lg::Rect a = AbsoluteBounds();
    if (!a.Contains(p)) return false;
    const float d = stacked_ ? p.y - a.y : p.x - a.x;
    return std::fabs(d - SeamAt()) <= kBand;
}

void Splitter::MoveTo(float target, bool animate) {
    const float t = Length() > 0.0f ? Clamp(target) : target;
    const bool changed = std::fabs(t - target_) > 0.01f;
    target_ = t;
    if (!animate || MotionScale() <= 0.0f || !WindowOf()) {
        pos_.Snap(t);
        PlaceChildren();
    } else {
        moving_ = true;
        Animate();
    }
    Invalidate();
    if (changed && moved_) moved_(target_);
}

lg::Size Splitter::Measure(lg::Size available, const lg::Theme& theme) {
    const float w = available.w < 1e5f ? available.w : 640.0f;
    const float h = available.h < 1e5f ? available.h : 400.0f;
    const float len = stacked_ ? h : w;
    const float first = placed_ ? std::clamp(target_, 0.0f, len) : len * ratio_;
    for (size_t i = 0; i < ChildCount() && i < 2; ++i) {
        const float main = i == 0 ? first : len - first;
        MeasureChildAt(i, stacked_ ? lg::Size{w, main} : lg::Size{main, h}, theme);
    }
    return {w, h};
}

void Splitter::PlaceChildren() {
    const lg::Rect a = AbsoluteBounds();
    const float len = Length();
    const float s = SeamAt();
    for (size_t i = 0; i < ChildCount() && i < 2; ++i) {
        // 收起的窗格整个藏起来（尺寸 0），不再接收指针。
        lg::Rect r = i == 0 ? (stacked_ ? lg::Rect{0.0f, 0.0f, a.w, s} : lg::Rect{0.0f, 0.0f, s, a.h})
                            : (stacked_ ? lg::Rect{0.0f, s, a.w, len - s} : lg::Rect{s, 0.0f, len - s, a.h});
        r.w = std::max(0.0f, r.w);
        r.h = std::max(0.0f, r.h);
        Child(i).SetBounds(r);
        const bool show = (stacked_ ? r.h : r.w) >= 1.0f;
        if (ChildVisible(i) != show) SetChildVisibility(i, show);
        ArrangeChildAt(i);
    }
}

void Splitter::Arrange(const lg::Rect& absolute) {
    lg::Control::Arrange(absolute);
    if (!placed_ && Length() > 0.0f) {
        placed_ = true;
        target_ = Clamp(Length() * ratio_);
        pos_.Snap(target_);
    } else if (!dragging_ && !moving_) {
        target_ = Clamp(target_);
        pos_.Snap(target_);
    }
    PlaceChildren();
}

bool Splitter::CapturesOverlay(lg::Point p) const { return dragging_ || NearSeam(p); }

lg::CursorShape Splitter::CursorAt(lg::Point local) const {
    const lg::Rect a = AbsoluteBounds();
    if (dragging_ || NearSeam({a.x + local.x, a.y + local.y})) return stacked_ ? lg::CursorShape::SizeNS : lg::CursorShape::SizeWE;
    return lg::CursorShape::Arrow;
}

void Splitter::OnMouseLeave() {
    lg::PanelOf<Splitter>::OnMouseLeave();
    hover_ = false;
    Animate();
}

void Splitter::OnMouseDown(lg::Point local, uint32_t) {
    const lg::Rect a = AbsoluteBounds();
    if (!NearSeam({a.x + local.x, a.y + local.y})) return;
    dragging_ = true;
    grab_ = (stacked_ ? local.y : local.x) - SeamAt();
    Focus();
    Animate();
}

void Splitter::OnMouseMove(lg::Point local, uint32_t) {
    const lg::Rect a = AbsoluteBounds();
    const bool on_seam = NearSeam({a.x + local.x, a.y + local.y});
    if (on_seam != hover_) {
        hover_ = on_seam;
        Animate();
    }
    if (!dragging_) return;
    const float raw = (stacked_ ? local.y : local.x) - grab_;
    const float t = Clamp(raw);
    if (std::fabs(t - target_) > 0.01f) {
        target_ = t;
        if (moved_) moved_(target_);
    }
    moving_ = true;
    Animate();
}

void Splitter::OnMouseUp(lg::Point local, uint32_t buttons) {
    lg::PanelOf<Splitter>::OnMouseUp(local, buttons);
    if (!dragging_) return;
    dragging_ = false;
    Animate();
}

void Splitter::OnMouseDoubleClick(lg::Point local) {
    const lg::Rect a = AbsoluteBounds();
    if (NearSeam({a.x + local.x, a.y + local.y})) MoveTo(Length() * ratio_, true);
}

bool Splitter::OnKey(uint32_t vk) {
    const float len = Length();
    switch (vk) {
    case kVkLeft:
    case kVkUp: MoveTo(target_ - kStep, true); return true;
    case kVkRight:
    case kVkDown: MoveTo(target_ + kStep, true); return true;
    case kVkHome:
        if (collapse_first_) MoveTo(0.0f, true);
        else MoveTo(min_first_, true);
        return true;
    case kVkEnd:
        if (collapse_second_) MoveTo(len, true);
        else MoveTo(len - min_second_, true);
        return true;
    case kVkReturn: MoveTo(len * ratio_, true); return true;
    default: return false;
    }
}

bool Splitter::OnAnimate(float dt) {
    const bool base = lg::PanelOf<Splitter>::OnAnimate(dt);
    dt = std::min(dt, 0.05f);
    const bool still = MotionScale() <= 0.0f;
    bool m = false;
    const float sw = (hover_ || dragging_) ? 1.0f : 0.0f;
    const float pr = dragging_ ? 1.0f : 0.0f;
    if (still) {
        swell_.Snap(sw);
        press_.Snap(pr);
    } else {
        m = swell_.Step(sw, kSwellSpring, dt) || m;
        m = press_.Step(pr, kit::kPress, dt) || m;
    }
    if (moving_ || dragging_) {
        const float before = pos_.x;
        bool pm = false;
        if (still) pos_.Snap(target_);
        else pm = pos_.Step(target_, dragging_ ? kFollow : kSnap, dt);
        // 快拖：沿拖动方向变粗、长度变短（velocity / 2200，与 Scroll 同一手感）。
        const float v = dt > 0.0f ? (pos_.x - before) / dt : 0.0f;
        const float s_to = std::min(kMaxStretch, std::fabs(v) / 2200.0f);
        stretch_ += (s_to - stretch_) * std::min(1.0f, dt * 18.0f);
        if (std::fabs(pos_.x - before) > 0.001f) PlaceChildren();
        if (!pm && !dragging_) moving_ = false;
        m = pm || m || dragging_;
    }
    if (!moving_ && stretch_ > 0.001f) {
        stretch_ *= std::max(0.0f, 1.0f - dt * 14.0f);
        m = true;
    }
    if (m) Invalidate();
    return base || m;
}

void Splitter::DrawOverlay(lg::Painter& painter, const lg::Theme& theme) {
    const lg::Rect a = AbsoluteBounds();
    const float len = Length();
    if (len <= 0.0f) return;
    const lg::PageColors page = lg::PageOf(*this, theme);
    const bool dark = page.dark;
    const float seam = std::round((stacked_ ? a.y : a.x) + SeamAt());
    const float cross0 = stacked_ ? a.x : a.y;
    const float cross = stacked_ ? a.w : a.h;
    const float swell = std::max(0.0f, swell_.x);
    const float press = std::clamp(press_.x, -0.12f, 1.15f);

    // 接缝：暗线 + 高光线，两端渐隐；靠近时稍深。
    const float deep = 1.0f + 0.6f * Clamp01(swell);
    lg::Color shade = dark ? lg::Color{0.0f, 0.0f, 0.0f, std::min(1.0f, 0.45f * deep)} : lg::Color{0.0f, 0.0f, 0.0f, 0.10f * deep};
    lg::Color hi = dark ? lg::Color{1.0f, 1.0f, 1.0f, 0.07f * deep} : lg::Color{1.0f, 1.0f, 1.0f, 0.85f};
    const lg::Color clear{shade.r, shade.g, shade.b, 0.0f}, clear_hi{hi.r, hi.g, hi.b, 0.0f};
    const lg::Color s_stops[6] = {clear, shade, shade, shade, shade, clear};
    const lg::Color h_stops[6] = {clear_hi, hi, hi, hi, hi, clear_hi};
    const lg::Rect l1 = stacked_ ? lg::Rect{cross0, seam - 1.0f, cross, 1.0f} : lg::Rect{seam - 1.0f, cross0, 1.0f, cross};
    const lg::Rect l2 = stacked_ ? lg::Rect{cross0, seam, cross, 1.0f} : lg::Rect{seam, cross0, 1.0f, cross};
    FillGradient(painter, l1, 0.0f, s_stops, 6, !stacked_);
    FillGradient(painter, l2, 0.0f, h_stops, 6, !stacked_);

    // 握柄：Slider 的磨砂药丸，拖动时变清透透镜（弯折下面的接缝）。
    const float u = kGrip * (1.0f + kSwell * swell) / kRestH;
    const float rest_w = kGripLen / u;
    kit::Lens lens = kit::PressedLens(press, rest_w, kRestH, rest_w + kLensGrow, kLensH, 1.0f, kit::SliderOptics());
    lens.unit = u;
    lens.frost_center = {1.0f, 1.0f, 1.0f};
    lens.frost_edge = {0.914f, 0.922f, 0.937f};
    const float s = stretch_;
    const float hl = lens.hx * (1.0f - 0.45f * s) * u;   // 沿接缝的半长
    const float hc = lens.hy * (1.0f + s) * u;           // 沿拖动方向的半粗
    lens.hx = stacked_ ? hl / u : hc / u;
    lens.hy = stacked_ ? hc / u : hl / u;
    // PressedLens 的 hx 是长边：竖接缝时长边沿 y。
    const float cc = cross0 + cross * 0.5f;
    // 收起时接缝贴在边上：握柄留在控件里（不被卡片圆角裁掉一半）。
    const float m0 = (stacked_ ? a.y : a.x) + hc + 2.0f, m1 = (stacked_ ? a.Bottom() : a.Right()) - hc - 2.0f;
    const float gc = std::clamp(static_cast<float>(seam), m0, std::max(m0, m1));
    const lg::Rect glass = stacked_ ? CenterRect(cc, gc, hl, hc) : CenterRect(gc, cc, hc, hl);
    const float radius = std::min(hl, hc);
    const float rest_k = Clamp01(1.0f - press);
    if (rest_k > 0.01f) DrawBoxShadow(painter, glass, radius, 1.0f, 5.0f, {0.0f, 0.0f, 0.0f, (dark ? 0.35f : 0.16f) * rest_k});

    GlassOverlay under[2];
    under[0] = {OverlayKind::Rect, l1, 0.0f, shade};
    under[1] = {OverlayKind::Rect, l2, 0.0f, hi};
    GlassPaint g;
    g.shape = {glass, radius};
    g.material = HostMaterial(*this);
    g.material.optics = GlassOptics::Kit;
    g.material.tinted = false;
    g.has_lens = true;
    g.lens = lens;
    g.mode = KitMode::Refract;
    g.press = Clamp01(press);
    g.dark = dark;
    g.surface = page.stage;
    g.overlays = under;
    g.overlay_count = 2;
    if (!PaintGlass(painter, *this, g)) painter.FillRoundedRect(glass, radius, tokens::kKnob);
    if (FocusVisible()) DrawFocusRing(painter, glass, radius, 2.0f);
}

}  // namespace lg
