// scroll.cpp —— lg::Scroll：ScrollViewer 的滚动条换成 Slider 的玻璃滑块（磨砂药丸 ↔ 清透透镜）。
#include "lg/Scroll.h"
#include "lg/Draw.h"
#include "lg/GlassPaint.h"
#include "lg/Material.h"
#include <algorithm>
#include <cmath>

namespace lg {
namespace {

// 设计单位沿用 Slider（RangeSlider.tsx）：静止药丸高 68、按住透镜高 120，长度方向另加 PRESS 余量。
constexpr float kRestH = 68.0f;
constexpr float kLensH = 112.0f;
constexpr float kLensGrow = 56.0f;      // 透镜比药丸长出的设计单位（Slider 132 → 245 的比例收敛到细条）
constexpr float kKnob = 5.5f;           // 静止药丸粗细（DIP）
constexpr float kSwell = 0.45f;         // 靠近时从细条展开到约 8 DIP
constexpr float kTrack = 2.5f;          // 轨道粗细（DIP）
constexpr float kMinLength = 24.0f;
constexpr float kBand = 16.0f;          // 扩展命中带（DIP，从边缘量起）：盖住整颗透镜
constexpr float kMaxStretch = 0.2f;
constexpr kit::SpringParam kSwellSpring{17.0f, 0.42f};   // = kit::kHoverX：液滴式晃动

float Clamp01(float v) noexcept { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }

}  // namespace

Scroll& Scroll::Progress(lg::Color accent) {
    fill_ = accent;
    Invalidate();
    return *this;
}

Scroll& Scroll::ThumbInset(float inset) {
    inset_ = std::max(0.0f, inset);
    Invalidate();
    return *this;
}

rt::ScrollThumb Scroll::BarThumb(bool vertical, float expand) const noexcept {
    const bool both = vertical_ && horizontal_ && MaxScrollX() > 0.5f && MaxScrollY() > 0.5f;
    return rt::MakeScrollThumb(AbsoluteBounds(), vertical ? content_h_ : content_w_,
                               vertical ? scroll_y_ : scroll_x_, expand, vertical, inset_ + 2.0f,
                               both ? kBand : 0.0f, kMinLength);
}

int Scroll::BandAt(lg::Point p) const {
    const lg::Rect a = AbsoluteBounds();
    if (!a.Contains(p)) return 0;
    if (vertical_ && MaxScrollY() > 0.5f && p.x >= a.Right() - kBand) return 1;
    if (horizontal_ && MaxScrollX() > 0.5f && p.y >= a.Bottom() - kBand) return 2;
    return 0;
}

bool Scroll::CapturesOverlay(lg::Point p) const {
    return lg::ScrollViewer::CapturesOverlay(p) || BandAt(p) != 0;
}

void Scroll::OnMouseEnter() {
    lg::ScrollViewer::OnMouseEnter();
    Animate();
}

void Scroll::OnMouseDown(lg::Point local, uint32_t buttons) {
    // 扩展带里按下：把横向位置挪进 ScrollViewer 自己的轨道，拖动逻辑原样复用。
    const lg::Rect a = AbsoluteBounds();
    const int band = BandAt({a.x + local.x, a.y + local.y});
    if (band == 1) local.x = a.w - 4.0f;
    else if (band == 2) local.y = a.h - 4.0f;
    lg::ScrollViewer::OnMouseDown(local, buttons);
    Animate();
}

void Scroll::OnMouseMove(lg::Point local, uint32_t buttons) {
    lg::ScrollViewer::OnMouseMove(local, buttons);
    if (drag_axis_ != 0) Animate();   // 拖动时滑块速度 → 拉长
}

bool Scroll::StepKnob(Knob& k, bool vertical, float dt) {
    const bool axis_on = vertical ? vertical_ : horizontal_;
    if (!axis_on) return false;
    const bool dragging = drag_axis_ == (vertical ? 1 : 2);
    const float swell_to = (hovered_ || dragging) ? 1.0f : 0.0f;
    const float press_to = dragging ? 1.0f : 0.0f;
    const float offset = vertical ? scroll_y_ : scroll_x_;
    const float max = vertical ? MaxScrollY() : MaxScrollX();
    if (MotionScale() <= 0.0f || dt <= 0.0f) {
        k.swell.x = swell_to;
        k.swell.v = 0.0f;
        k.press.x = press_to;
        k.press.v = 0.0f;
        k.stretch = 0.0f;
        k.velocity = 0.0f;
        k.last_offset = offset;
        return false;
    }
    bool moving = k.swell.Step(swell_to, kSwellSpring, dt);
    moving = k.press.Step(press_to, kit::kPress, dt) || moving;
    // 滑块速度 = 内容速度 × 滑块可走距离 / 内容可走距离。
    const float raw = (offset - k.last_offset) / dt;
    k.last_offset = offset;
    const float travel = max > 0.5f ? BarThumb(vertical, expand_t_).travel / max : 0.0f;
    k.velocity += (raw * travel - k.velocity) * std::min(1.0f, dt * 20.0f);
    const float target = std::clamp(k.velocity / 2200.0f, -kMaxStretch, kMaxStretch);   // 约 440 DIP/s 拉满
    k.stretch += (target - k.stretch) * std::min(1.0f, dt * 16.0f);
    if (std::fabs(k.stretch) < 1e-4f && std::fabs(target) < 1e-4f) k.stretch = 0.0f;
    else moving = true;
    return moving;
}

bool Scroll::OnAnimate(float dt_seconds) {
    const bool base = lg::ScrollViewer::OnAnimate(dt_seconds);
    const float dt = std::min(dt_seconds, 0.05f);
    bool moving = StepKnob(kv_, true, dt);
    moving = StepKnob(kh_, false, dt) || moving;
    if (moving) Invalidate();
    return base || moving;
}

void Scroll::DrawOverlay(lg::Painter& painter, const lg::Theme& theme) {
    if (vertical_) PaintAxis(painter, theme, kv_, true);
    if (horizontal_) PaintAxis(painter, theme, kh_, false);
}

void Scroll::PaintAxis(lg::Painter& painter, const lg::Theme& theme, const Knob& k, bool vertical) {
    const float max = vertical ? MaxScrollY() : MaxScrollX();
    const lg::Rect a = AbsoluteBounds();
    const float view = vertical ? a.h : a.w;
    const float content = vertical ? content_h_ : content_w_;
    if (max <= 0.5f || content <= 0.0f || view <= 0.0f) return;
    const float alpha = Clamp01(thumb_alpha_);
    if (alpha <= 0.01f) return;
    const float offset = vertical ? scroll_y_ : scroll_x_;

    const auto thumb = BarThumb(vertical, expand_t_);
    if (!thumb.visible || thumb.travel <= 0.0f) return;
    const float start = (vertical ? a.y : a.x) + thumb.inset;
    const float length = vertical ? thumb.rect.h : thumb.rect.w;
    const float span = thumb.travel + length;

    const float swell = std::max(0.0f, k.swell.x);
    const float press = std::clamp(k.press.x, -0.12f, 1.15f);
    const float s = std::fabs(k.stretch);

    // 滑块长度：可见比例；越界压扁。
    float len = length;
    const float over = offset < 0.0f ? -offset : (offset > max ? offset - max : 0.0f);
    len *= 1.0f - std::min(0.4f, over / 160.0f);
    float pos;
    if (offset <= 0.0f) pos = start;
    else if (offset >= max) pos = start + span - len;
    else pos = vertical ? thumb.rect.y : thumb.rect.x;
    const float along_c = pos + len * 0.5f;

    // 横向：轨道、药丸、透镜共用一条中线，离边 inset + 透镜半粗。
    const float u = kKnob * (1.0f + kSwell * swell) / kRestH;   // DIP / 设计单位
    const float cross_c = (vertical ? a.Right() : a.Bottom()) - inset_ - kLensH * u * 0.5f;

    const lg::PageColors page = lg::PageOf(*this, theme);
    const bool dark = page.dark;

    // 轨道：Slider 的灰轨道，滚动时淡淡浮现，靠近时完整。
    const float track_a = alpha * (0.25f + 0.45f * Clamp01(swell));
    lg::Color track_c = dark ? tokens::kDarkTrack : tokens::kLightTrack;
    track_c.a *= track_a;
    const float tt = kTrack * (1.0f + 0.25f * Clamp01(swell));
    const lg::Rect track = vertical ? lg::Rect{cross_c - tt * 0.5f, start, tt, span}
                                    : lg::Rect{start, cross_c - tt * 0.5f, span, tt};
    GlassOverlay under[2];
    int n = 0;
    painter.FillRoundedRect(track, tt * 0.5f, track_c);
    under[n++] = {OverlayKind::Rect, track, tt * 0.5f, track_c};
    if (fill_.a > 0.0f) {
        // 进度：从起点填到滑块中心（至少一个轨道粗细，Slider drawTrack 同规则）。
        lg::Color fc = fill_;
        fc.a *= alpha;
        const float end = std::max(start + tt, along_c);
        const lg::Rect fr = vertical ? lg::Rect{track.x, start, tt, end - start} : lg::Rect{start, track.y, end - start, tt};
        painter.FillRoundedRect(fr, tt * 0.5f, fc);
        under[n++] = {OverlayKind::Rect, fr, tt * 0.5f, fc};
    }

    // 滑块透镜（设计单位）：长 = 药丸长度，高 = 68；按住长成 +kLensGrow × 112。
    kit::Optics o = kit::SliderOptics();
    const float rest_w = len / u;
    kit::Lens lens = kit::PressedLens(press, rest_w, kRestH, rest_w + kLensGrow, kLensH, 1.0f, o);
    lens.unit = u;
    // 深色背景降低白色高光，浅色背景保留烟灰轮廓。
    const auto shade = dark ? page.muted_fg : page.faint;
    const float light = (dark ? 0.25f : 0.62f) + 0.18f * Clamp01(swell);
    lens.frost_center = {kit::Lerp(shade.r, 1.0f, light), kit::Lerp(shade.g, 1.0f, light), kit::Lerp(shade.b, 1.0f, light)};
    lens.frost_edge = {shade.r, shade.g, shade.b};
    // 快滚：沿轴拉长、横向变细。
    float hl = std::min(span * 0.5f, lens.hx * (1.0f + s) * u);
    float hc = lens.hy * (1.0f - 0.45f * s) * u;
    // 中心夹在轨道里（透镜鼓起时两端不越出视口）。
    const float lo = start + std::min(hl, span * 0.5f), hi = start + span - std::min(hl, span * 0.5f);
    const float cc = std::clamp(along_c, lo, std::max(lo, hi));
    lens.hx = vertical ? hc / u : hl / u;
    lens.hy = vertical ? hl / u : hc / u;
    const lg::Rect glass = vertical ? CenterRect(cross_c, cc, hc, hl) : CenterRect(cc, cross_c, hl, hc);
    const float radius = std::min(std::max(0.0f, lens.radius) * u, std::min(hc, hl));

    // 药丸投一点影（白色磨砂在白卡片上也读得出），变清透后交给透镜自己的投影。
    const float rest_k = Clamp01(1.0f - press);
    if (rest_k > 0.01f) {
        DrawBoxShadow(painter, glass, radius, 1.0f, 5.0f, {0.0f, 0.0f, 0.0f, (dark ? 0.35f : 0.16f) * alpha * rest_k});
    }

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
    g.alpha = alpha * (0.76f + 0.24f * Clamp01(swell));
    g.overlays = under;
    g.overlay_count = n;
    if (!PaintGlass(painter, *this, g)) {
        lg::Color knob = page.foreground;
        knob.a *= g.alpha * (0.4f + 0.24f * Clamp01(swell));
        painter.FillRoundedRect(glass, radius, knob);
    }
}

}  // namespace lg
