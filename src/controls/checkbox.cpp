// checkbox.cpp —— 玻璃复选框，照抄 Checkbox.tsx useGlassCap（BOX 100、CAP 1.2、REST_BEND 0.55）。
#include "lg/Checkbox.h"
#include "lg/Core.h"
#include <algorithm>

namespace lg {

namespace {
constexpr uint32_t kVkSpace = 0x20;
constexpr float kBox = 100.0f;
constexpr float kCap = 1.2f;
constexpr float kRestBend = 0.55f;
constexpr float kGap = 12.0f;
}

Checkbox& Checkbox::Checked(bool checked) {
    if (checked_ != checked) {
        checked_ = checked;
        Animate();
    }
    return *this;
}
Checkbox& Checkbox::Label(std::wstring_view label) {
    label_ = std::wstring(label);
    RelayoutParent();
    return *this;
}
Checkbox& Checkbox::Description(std::wstring_view text) {
    description_ = std::wstring(text);
    RelayoutParent();
    return *this;
}
Checkbox& Checkbox::AccentColor(lg::Color color) {
    accent_ = color;
    Invalidate();
    return *this;
}
Checkbox& Checkbox::SizeClass(CheckboxSize size) {
    size_ = size;
    RelayoutParent();
    return *this;
}
Checkbox& Checkbox::Circle(bool circle) {
    circle_ = circle;
    Invalidate();
    return *this;
}
Checkbox& Checkbox::Swell(float swell) {
    swell_ = std::max(1.0f, swell);
    Invalidate();
    return *this;
}

float Checkbox::Box() const noexcept {
    return size_ == CheckboxSize::Small ? 18.0f : (size_ == CheckboxSize::Large ? 28.0f : 22.0f);
}

lg::Size Checkbox::Measure(lg::Size, const lg::Theme&) {
    const float box = Box();
    float w = box, h = box;
    // Checkbox.tsx：标签 13px medium（leading-5）、描述 12px neutral-500；label 块 min-height = box、纵向居中。
    text_.Set(label_, description_, 20.0f);
    if (!text_.Empty()) {
        const lg::Size ts = text_.Size();
        w += kGap + ts.w;
        h = std::max(h, ts.h);
    }
    return {w, h};
}

lg::Rect Checkbox::BoxRect() const {
    const float box = Box();
    return {absolute_.x, absolute_.y, box, box};   // items-start
}

void Checkbox::PaintLabel(lg::Painter& painter, const lg::Theme& theme, bool prepare) {
    if (text_.Empty()) return;
    const float box = Box();
    const float tx = absolute_.x + box + kGap;
    // items-start；label 自身 min-height = box 且 justify-center。
    const float block = std::max(box, text_.Size().h);
    const float top = absolute_.y + (block - text_.Size().h) * 0.5f;
    lg::Color ink = IsDarkTheme(theme) ? lg::Color{1, 1, 1, 1} : neutral::k900;
    lg::Color muted = neutral::k500;
    if (!CanInteract()) {
        ink.a *= 0.54f;
        muted.a *= 0.4f;
    }
    text_.Paint(painter, tx, top, ink, muted, Surface(theme), prepare);
}

void Checkbox::Prepare(lg::Painter& painter, const lg::Theme& theme) { PaintLabel(painter, theme, true); }

void Checkbox::Draw(lg::Painter& painter, const lg::Theme& theme) {
    const bool dark = IsDarkTheme(theme);
    const float box = Box();
    const float u = box / kBox;
    const lg::Rect b = BoxRect();
    const float radius_units = circle_ ? kBox * 0.5f : 30.0f;
    const float r = radius_units * u;
    const auto accent = !CanInteract() ? Page(theme).muted_fg : (accent_.a > 0.0f ? accent_ : tokens::kAccent);
    const float p = Clamp01(fill_.x);

    // 盒子：凹陷（well）+ 按填充淡入的强调色与勾。
    GlassOverlay layers[3];
    int n = 0;
    layers[n++] = {OverlayKind::Rect, b, r, dark ? lg::Color{1, 1, 1, 0.06f} : lg::Color{0, 0, 0, 0.055f}};
    if (p > 0.0f) {
        layers[n++] = {OverlayKind::Rect, b, r, {accent.r, accent.g, accent.b, p}};
        if (p > 0.02f) {
            GlassOverlay mark{OverlayKind::Check, b, 0.0f, {1.0f, 1.0f, 1.0f, p}};
            mark.progress = p;
            layers[n++] = mark;
        }
    }

    // 玻璃帽：清透（restFrost 0），静止折射 = 按下折射 × 0.55。
    const float cap = kBox * kCap;
    kit::Optics o = kit::ScaleOptics(kit::SliderOptics(), cap * swell_ / 120.0f);
    o.rest_refraction = o.refraction * kRestBend;
    o.corner_radius = radius_units * kCap * swell_;
    kit::Lens lens = kit::PressedLens(press_.x, cap, cap, cap * swell_, cap * swell_, 0.0f, o);
    lens.radius = radius_units * (lens.hy / (kBox * 0.5f));
    lens.unit = u;
    const float cx = b.x + box * 0.5f, cy = b.y + box * 0.5f;
    const lg::Rect glass{cx - lens.hx * u, cy - lens.hy * u, lens.hx * 2.0f * u, lens.hy * 2.0f * u};

    GlassPaint g;
    g.shape = {glass, std::min(lens.radius * u, glass.h * 0.5f)};
    g.material = ResolveMaterial();
    g.material.optics = GlassOptics::Kit;
    g.material.tinted = false;
    g.has_lens = true;
    g.lens = lens;
    g.mode = KitMode::Refract;
    g.press = press_.x;
    g.dark = dark;
    g.surface = Surface(theme);
    g.alpha = CanInteract() ? 1.0f : 0.4f;
    g.overlays = layers;
    g.overlay_count = n;
    FillLight(g, glass, dark);
    if (!PaintGlass(painter, *this, g)) {
        painter.FillRoundedRect(b, r, dark ? lg::Color{1, 1, 1, 0.12f} : lg::Color{0, 0, 0, 0.1f});
        if (p > 0.0f) painter.FillRoundedRect(b, r, {accent.r, accent.g, accent.b, p});
    }

    PaintLabel(painter, theme, false);
    if (FocusVisible()) DrawFocusRing(painter, b, circle_ ? box * 0.5f : box * 0.3f, 2.0f);   // outline-2 offset-2
}

void Checkbox::Toggle() {
    checked_ = !checked_;
    Animate();
    if (change_) change_(checked_);
}

void Checkbox::OnMouseDown(lg::Point local, uint32_t) {
    if (!CanInteract()) return;
    pointer_ = local;
    BeginPress(local, BoxRect(), false);
}

void Checkbox::OnMouseUp(lg::Point local, uint32_t) {
    if (!pressed_) return;
    EndPress();
    if (LocalInside(absolute_, local)) Toggle();
}

void Checkbox::OnMouseLeave() {
    GlassOf::OnMouseLeave();
    if (pressed_) EndPress();   // 网站 onPointerLeave → 松开（不切换）
}

bool Checkbox::OnKey(uint32_t vk) {
    if (vk == kVkSpace && CanInteract()) {
        Toggle();
        return true;
    }
    return false;
}

bool Checkbox::AutomationToggle() {
    if (!CanInteract()) return false;
    Toggle();
    return true;
}

bool Checkbox::TickMotion(float dt) {
    bool moving = GlassOf::TickMotion(dt);
    const float target = checked_ ? 1.0f : 0.0f;
    if (MotionScale() <= 0.0f) {
        fill_.Snap(target);
        return moving;
    }
    return fill_.Step(target, {18.0f, 1.0f}, dt) || moving;
}

} // namespace lg
