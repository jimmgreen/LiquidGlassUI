// switch.cpp —— 玻璃开关，逐项照抄 Switch.tsx / physics.ts / draw.ts。
#include "lg/Switch.h"
#include "lg/Core.h"
#include <algorithm>
#include <cmath>

namespace lg {

namespace {
constexpr uint32_t kVkReturn = 0x0D;
constexpr uint32_t kVkSpace = 0x20;
constexpr float kTrackW = 137.0f, kTrackH = 60.0f;
constexpr float kKnobW = 81.0f, kKnobH = 51.0f;
constexpr float kPad = (kTrackH - kKnobH) / 2.0f;
constexpr float kTravel = kTrackW - kKnobW - kPad * 2.0f;
constexpr float kFlickSpeed = 0.11f;   // px/ms
constexpr float kFlickWindow = 80.0f;  // ms
constexpr float kGap = 12.0f;          // gap-3
}

Switch& Switch::On(bool on) {
    if (on_ != on) {
        on_ = on;
        Animate();
    }
    return *this;
}
Switch& Switch::Label(std::wstring_view label) {
    label_ = std::wstring(label);
    RelayoutParent();
    return *this;
}
Switch& Switch::Description(std::wstring_view text) {
    description_ = std::wstring(text);
    RelayoutParent();
    return *this;
}
Switch& Switch::AccentColor(lg::Color color) {
    accent_ = color;
    Invalidate();
    return *this;
}
Switch& Switch::SizeClass(SwitchSize size) {
    size_ = size;
    RelayoutParent();
    return *this;
}
Switch& Switch::LabelLeft(bool left) {
    label_left_ = left;
    Invalidate();
    return *this;
}
Switch& Switch::LensScale(float scale) {
    lens_scale_ = std::max(1.0f, scale);
    Invalidate();
    return *this;
}
Switch& Switch::Refraction(float refraction) {
    refraction_ = std::max(0.0f, refraction);
    Invalidate();
    return *this;
}
Switch& Switch::KnobBounce(float bounce) {
    bounce_ = std::clamp(bounce, 0.0f, 0.95f);
    return *this;
}

float Switch::Unit() const noexcept {
    const float h = size_ == SwitchSize::Small ? 22.0f : (size_ == SwitchSize::Large ? 36.0f : 28.0f);
    return h / kTrackH;
}

lg::Size Switch::Measure(lg::Size, const lg::Theme&) {
    const float u = Unit();
    float w = kTrackW * u, h = kTrackH * u;
    // Switch.tsx：标签 13px medium、描述 12px neutral-500，间距 gap-3。
    text_.Set(label_, description_);
    if (!text_.Empty()) {
        const lg::Size ts = text_.Size();
        w += kGap + ts.w;
        h = std::max(h, ts.h);
    }
    return {w, h};
}

lg::Rect Switch::TrackRect() const {
    const float u = Unit();
    const float w = kTrackW * u, h = kTrackH * u;
    const float x = (label_left_ && !label_.empty()) ? absolute_.Right() - w : absolute_.x;
    return {x, absolute_.y + (absolute_.h - h) * 0.5f, w, h};
}

lg::Rect Switch::KnobRect(const kit::Lens& lens) const {
    const float u = Unit();
    const lg::Rect t = TrackRect();
    const float cx = t.x + (kPad + kKnobW * 0.5f + pos_.x * kTravel) * u;
    const float cy = t.y + t.h * 0.5f;
    return {cx - lens.hx * u, cy - lens.hy * u, lens.hx * 2.0f * u, lens.hy * 2.0f * u};
}

void Switch::PaintLabel(lg::Painter& painter, const lg::Theme& theme, bool prepare) {
    if (text_.Empty()) return;
    const lg::Rect track = TrackRect();
    const float tx = label_left_ ? absolute_.x : track.Right() + kGap;
    const float top = absolute_.y + (absolute_.h - text_.Size().h) * 0.5f;   // items-center
    lg::Color ink = IsDarkTheme(theme) ? lg::Color{1, 1, 1, 1} : neutral::k900;
    lg::Color muted = neutral::k500;
    if (!CanInteract()) {
        ink.a *= 0.54f;
        muted.a *= 0.4f;
    }
    text_.Paint(painter, tx, top, ink, muted, Surface(theme), prepare);
}

void Switch::Prepare(lg::Painter& painter, const lg::Theme& theme) { PaintLabel(painter, theme, true); }

void Switch::Draw(lg::Painter& painter, const lg::Theme& theme) {
    const bool dark = IsDarkTheme(theme);
    const float u = Unit();
    const lg::Rect track = TrackRect();
    const auto accent = !CanInteract() ? Page(theme).muted_fg : (accent_.a > 0.0f ? accent_ : tokens::kAccent);
    lg::Color track_color = dark ? tokens::kDarkTrack : tokens::kLightTrack;
    if (!CanInteract()) track_color.a *= 0.58f;
    const float fill = Clamp01(pos_.x) * (CanInteract() ? 1.0f : 0.54f);

    // 透镜（physics.ts pressedLens，sliderOptics 按 KNOB.h × lensScale / 120 缩放）。
    kit::Optics o = kit::ScaleOptics(kit::SliderOptics(), kKnobH * lens_scale_ / 120.0f);
    o.refraction = refraction_;
    o.corner_radius = 999.0f;
    kit::Lens lens = kit::PressedLens(press_.x, kKnobW, kKnobH, kKnobW * lens_scale_, kKnobH * lens_scale_, 1.0f, o);
    lens.unit = u;
    lens.frost_center = {1.0f, 1.0f, 1.0f};              // 静止的滑钮在两种主题下都是白药丸
    lens.frost_edge = {0.914f, 0.922f, 0.937f};          // #e9ebef
    const lg::Rect knob = KnobRect(lens);

    // 透镜下方：轨道 + 按位置淡入的强调色填充（draw.ts drawTrack）。
    GlassOverlay layers[2];
    layers[0] = {OverlayKind::Rect, track, track.h * 0.5f, track_color};
    int n = 1;
    if (fill > 0.0f) layers[n++] = {OverlayKind::Rect, track, track.h * 0.5f, {accent.r, accent.g, accent.b, fill}};

    // 轨道本身画在页面上（网站画在 canvas 底层），透镜再把它弯折。
    for (int i = 0; i < n; ++i) painter.FillRoundedRect(layers[i].rect, layers[i].radius, layers[i].color);

    GlassPaint g;
    g.shape = {knob, std::max(0.0f, lens.radius) * u};
    g.material = ResolveMaterial();
    g.material.optics = GlassOptics::Kit;
    g.material.tinted = false;
    g.has_lens = true;
    g.lens = lens;
    g.mode = KitMode::Refract;
    g.press = press_.x;
    g.dark = dark;
    g.surface = Surface(theme);
    g.alpha = CanInteract() ? 1.0f : 0.65f;
    g.overlays = layers;
    g.overlay_count = n;
    FillLight(g, knob, dark);
    if (!PaintGlass(painter, *this, g)) painter.FillRoundedRect(knob, knob.h * 0.5f, tokens::kKnob);

    PaintLabel(painter, theme, false);
    if (FocusVisible()) DrawFocusRing(painter, track, track.h * 0.5f, 2.0f);   // outline-2 offset-2
}

void Switch::Toggle() {
    on_ = !on_;
    Animate();
    if (toggle_) toggle_(on_);
}

void Switch::OnMouseDown(lg::Point local, uint32_t) {
    if (!CanInteract() || dragging_) return;
    dragging_ = true;
    moved_ = false;
    have_drag_pos_ = false;
    start_x_ = local.x;
    start_pos_ = on_ ? 1.0f : 0.0f;
    trail_n_ = 0;
    trail_[trail_n_++] = {local.x, Clock::now()};
    pointer_ = local;
    kit::Lens rest;
    rest.hx = kKnobW * 0.5f;
    rest.hy = kKnobH * 0.5f;
    BeginPress(local, KnobRect(rest), false);
}

void Switch::OnMouseMove(lg::Point local, uint32_t buttons) {
    GlassOf::OnMouseMove(local, buttons);
    if (!dragging_) return;
    const auto now = Clock::now();
    if (trail_n_ == 16) {
        std::copy(trail_ + 1, trail_ + 16, trail_);
        --trail_n_;
    }
    trail_[trail_n_++] = {local.x, now};
    while (trail_n_ > 2 && std::chrono::duration<float, std::milli>(now - trail_[0].t).count() > kFlickWindow) {
        std::copy(trail_ + 1, trail_ + trail_n_, trail_);
        --trail_n_;
    }
    const float dx = local.x - start_x_;
    if (!moved_ && std::fabs(dx) < 3.0f) return;
    moved_ = true;
    have_drag_pos_ = true;
    drag_pos_ = Clamp01(start_pos_ + dx / (kTravel * Unit()));
    Animate();
}

void Switch::OnMouseUp(lg::Point local, uint32_t) {
    if (!dragging_) return;
    dragging_ = false;
    EndPress();
    const Sample first = trail_[0];
    const float span = std::chrono::duration<float, std::milli>(Clock::now() - first.t).count();
    const float speed = span > 0.0f && span <= kFlickWindow * 2.0f ? (local.x - first.x) / span : 0.0f;
    const bool next = !moved_ ? !on_ : (std::fabs(speed) >= kFlickSpeed ? speed > 0.0f : (have_drag_pos_ ? drag_pos_ : 0.0f) > 0.5f);
    have_drag_pos_ = false;
    if (next != on_) Toggle();
    Animate();
}

bool Switch::OnKey(uint32_t vk) {
    if ((vk == kVkReturn || vk == kVkSpace) && CanInteract()) {
        Toggle();
        return true;
    }
    return false;
}

bool Switch::AutomationToggle() {
    if (!CanInteract()) return false;
    Toggle();
    return true;
}

float Switch::PressTarget() const {
    // 网站：穿越中（未拖动且离目标 > 0.08）透镜保持膨胀。
    const float target = have_drag_pos_ ? drag_pos_ : (on_ ? 1.0f : 0.0f);
    const bool travelling = !have_drag_pos_ && std::fabs(pos_.x - target) > 0.08f;
    return pressed_ || travelling ? 1.0f : 0.0f;
}

bool Switch::TickMotion(float dt) {
    bool moving = GlassOf::TickMotion(dt);
    const float target = have_drag_pos_ ? drag_pos_ : (on_ ? 1.0f : 0.0f);
    if (MotionScale() <= 0.0f) {
        pos_.Snap(target);
        return moving;
    }
    const kit::SpringParam sp = have_drag_pos_ ? kit::SpringParam{40.0f, 1.0f} : kit::SpringParam{15.0f, 1.0f - bounce_};
    moving = pos_.Step(target, sp, dt) || moving;
    return moving;
}

} // namespace lg
