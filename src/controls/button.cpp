// button.cpp —— 玻璃按钮。形变与光照逐项照抄网站 glass-layer.tsx / engine.ts。
#include "lg/Button.h"
#include "lg/Type.h"
#include "lg/Draw.h"
#include "lg/Core.h"
#include <algorithm>
#include <cmath>

namespace lg {

namespace {
constexpr uint32_t kVkReturn = 0x0D;
constexpr uint32_t kVkSpace = 0x20;
// 安静钮的玻璃凝出：比悬停弹簧稳一些，仍带一点回弹（液滴落定）。
constexpr kit::SpringParam kCondense{15.0f, 0.62f};
constexpr float kCondenseFrom = 0.72f;   // 凝出起点（相对静止尺寸）
}

Button& Button::Text(std::wstring_view text) {
    text_ = std::wstring(text);
    RelayoutParent();
    return *this;
}

Button& Button::SizeClass(GlassSize size) {
    size_ = size;
    RelayoutParent();
    return *this;
}

Button& Button::Icon(lg::Icon icon, bool at_end) {
    icon_ = icon;
    icon_end_ = at_end;
    RelayoutParent();
    return *this;
}

Button& Button::Ink(lg::Color color) {
    ink_ = color;
    Invalidate();
    return *this;
}

Button& Button::Quiet(bool quiet) {
    if (quiet_ == quiet) return *this;
    quiet_ = quiet;
    presence_.Snap(PresenceTarget());
    Invalidate();
    return *this;
}

Button& Button::Selected(bool selected, lg::Color tint) {
    const bool tint_changed = tint.r != selected_tint_.r || tint.g != selected_tint_.g || tint.b != selected_tint_.b ||
                              tint.a != selected_tint_.a;
    if (selected_ == selected && !tint_changed) return *this;
    // 取消选中时保留原色，让那滴实色玻璃带着颜色缩回。
    if (selected || selected_tint_.a <= 0.0f) selected_tint_ = tint;
    selected_ = selected;
    if (!WindowOf() || MotionScale() <= 0.0f) {
        presence_.Snap(PresenceTarget());
        chosen_.Snap(selected_ ? 1.0f : 0.0f);
        Invalidate();
    } else {
        Animate();
    }
    return *this;
}

float Button::PresenceTarget() const noexcept {
    if (!quiet_) return 1.0f;
    return selected_ || pressed_ || (hovered_ && CanInteract()) ? 1.0f : 0.0f;
}

lg::Material Button::DrawMaterial() const {
    // 选中量过半就换成实色（凝出 / 缩回时都只有一滴，不叠两层）。
    if (chosen_.x > 0.5f) {
        if (selected_tint_.a > 0.0f) return lg::Material::Tinted(selected_tint_);
        lg::Material m = ResolveMaterial();
        return m;
    }
    if (quiet_) {
        lg::Material m = ResolveMaterial();
        if (m.tinted) m = lg::Material::Regular();
        return m;
    }
    return ResolveMaterial();
}

Button::Metrics Button::MetricsOf(GlassSize size) noexcept {
    switch (size) {
    case GlassSize::Small: return {32.0f, 16.0f, 6.0f, type::kBody, 14.0f};
    case GlassSize::Large: return {48.0f, 24.0f, 8.0f, type::kSubtitle, 18.0f};
    case GlassSize::XLarge: return {64.0f, 32.0f, 10.0f, type::kTitle, 20.0f};
    default: return {40.0f, 20.0f, 8.0f, type::kBody, 16.0f};
    }
}

lg::Size Button::Measure(lg::Size, const lg::Theme&) {
    const Metrics m = MetricsOf(size_);
    label_.Set(text_, m.font, 600);
    if (text_.empty()) return {m.h, m.h};   // 只有图标：正圆
    float w = m.px * 2.0f + label_.Size().w;
    if (icon_ != lg::Icon::None) w += m.gap + m.icon;
    return {std::max(w, m.h), m.h};
}

void Button::LayoutContent(lg::Rect& icon_box, lg::Point& text_at) const {
    const Metrics m = MetricsOf(size_);
    const float w = absolute_.w, h = absolute_.h;
    const bool has_icon = icon_ != lg::Icon::None;
    const float tw = text_.empty() ? 0.0f : label_.Size().w;
    const float th = label_.Size().h;
    const float cw = tw + (has_icon ? m.icon : 0.0f) + (has_icon && tw > 0.0f ? m.gap : 0.0f);
    float x = absolute_.x + (w - cw) * 0.5f;
    const float cy = absolute_.y + h * 0.5f;
    if (has_icon && !icon_end_) {
        icon_box = {x, cy - m.icon * 0.5f, m.icon, m.icon};
        x += m.icon + (tw > 0.0f ? m.gap : 0.0f);
    }
    text_at = {x, cy - th * 0.5f};
    x += tw;
    if (has_icon && icon_end_) {
        x += tw > 0.0f ? m.gap : 0.0f;
        icon_box = {x, cy - m.icon * 0.5f, m.icon, m.icon};
    }
}

lg::Color Button::InkColor(const lg::Theme& theme) const {
    lg::Color c = ink_;
    if (c.a <= 0.0f) {
        const lg::Material m = DrawMaterial();
        if (m.tinted && m.color.a > 0.0f) {
            const float lum = 0.2126f * m.color.r + 0.7152f * m.color.g + 0.0722f * m.color.b;
            c = lum > 0.6f ? neutral::k900 : lg::Color{1.0f, 1.0f, 1.0f, 1.0f};
        } else {
            c = GlassInk(theme);
        }
    }
    if (quiet_ && ink_.a <= 0.0f && chosen_.x <= 0.5f) c.a *= 0.86f;   // 安静钮静止时略收一点
    if (!CanInteract()) c.a *= 0.52f;
    return c;
}

lg::Rect Button::GlassRect() const {
    const float w = absolute_.w, h = absolute_.h;
    // glass-layer：k = lerp(1, min(PRESS_SCALE, maxScale), press)；悬停另加 0.08h（宽高各自的弹簧）。
    const float max_scale = 1.0f + 2.0f * kit::kMaxGrowPx / std::max(w, 1.0f);
    const float p = std::clamp(press_.x, -0.12f, 1.15f);
    const float k = kit::Lerp(1.0f, std::min(kit::kPressScale, max_scale), p);
    const float grow = h * kit::kHoverGrow;
    const float hx = (w * 0.5f) * k + grow * hover_x_.x;
    const float hy = (h * 0.5f) * k + grow * hover_y_.x;
    // PULL：跟随 + 拉长（面积守恒）。
    const float cx = absolute_.x + w * 0.5f + pull_.x.x;
    const float cy = absolute_.y + h * 0.5f + pull_.y.x;
    return CenterRect(cx, cy, hx * pull_.sx, hy * pull_.sy);
}

bool Button::TickMotion(float dt) {
    bool moving = GlassOf::TickMotion(dt);
    const float max_scale = 1.0f + 2.0f * kit::kMaxGrowPx / std::max(absolute_.w, 1.0f);
    const float target = pressed_ ? std::min(kit::kPressScale, max_scale)
                                  : (hovered_ && CanInteract() ? std::min(kit::kHoverScale, max_scale) : 1.0f);
    const float presence = PresenceTarget();
    const float chosen = selected_ ? 1.0f : 0.0f;
    if (MotionScale() <= 0.0f) {
        scale_.Snap(target);
        presence_.Snap(presence);
        chosen_.Snap(chosen);
        return moving;
    }
    moving = scale_.Step(target, kit::kPress, dt) || moving;
    moving = presence_.Step(presence, kCondense, dt) || moving;
    moving = chosen_.Step(chosen, kCondense, dt) || moving;
    if (pull_enabled_ || pressed_) {
        const float px = pointer_.x - absolute_.w * 0.5f, py = pointer_.y - absolute_.h * 0.5f;
        moving = pull_.Step(pressed_ && pull_enabled_, px, py, down_at_.x, down_at_.y, absolute_.w, absolute_.h, dt) ||
                 moving;
    }
    return moving;
}

void Button::Prepare(lg::Painter& painter, const lg::Theme& theme) {
    if (text_.empty()) return;
    lg::Rect icon_box{};
    lg::Point text_at{};
    LayoutContent(icon_box, text_at);
    // 与 Draw 压同样的变换：LumaText 按当前缩放栅格化段落，只能在 Prepare 里重排，
    // Draw 时缩放不同会直接不画（悬停 1.04 / 按下 1.08 时文字消失）。
    const int pushed = PushContent(painter);
    label_.Prepare(painter, text_at, InkColor(theme), Surface(theme));
    for (int i = 0; i < pushed; ++i) painter.PopTransform();
}

int Button::PushContent(lg::Painter& painter) const {
    // 内容随宿主一起缩放（网站对整个按钮写 CSS scale），并跟着 PULL 走：
    // 在静止位置排版，再平移 + 以静止中心缩放。静止时不压平移，保持单位变换。
    int pushed = 0;
    if (std::fabs(pull_.x.x) > 1e-3f || std::fabs(pull_.y.x) > 1e-3f) {
        painter.PushTranslate(pull_.x.x, pull_.y.x);
        ++pushed;
    }
    const lg::Point c{absolute_.x + absolute_.w * 0.5f, absolute_.y + absolute_.h * 0.5f};
    painter.PushScale(c, scale_.x * pull_.sx, scale_.x * pull_.sy);
    return pushed + 1;
}

void Button::Draw(lg::Painter& painter, const lg::Theme& theme) {
    lg::Rect r = GlassRect();
    const bool dark = IsDarkTheme(theme);
    // 安静钮：玻璃按出现量从中心凝出（尺寸 0.72 → 1，透明度跟着）；完全没出现时一笔玻璃都不画。
    const float shown = quiet_ ? std::clamp(presence_.x, 0.0f, 1.15f) : 1.0f;
    if (shown > 0.01f) {
        if (quiet_) {
            const float k = kit::Lerp(kCondenseFrom, 1.0f, shown);
            r = ScaleRect(r, k, k);
        }
        GlassPaint g;
        g.shape = {r, r.h * 0.5f};
        g.material = DrawMaterial();
        g.rest_height = absolute_.h;
        g.press = press_.x;
        g.dark = dark;
        g.surface = Surface(theme);
        g.alpha = (CanInteract() ? 1.0f : 0.4f) * std::min(1.0f, shown);
        g.smooth_k = kit::CohesionSoftness(absolute_.h);
        FillLight(g, r, dark);
        PaintGlass(painter, *this, g);
    }

    lg::Rect icon_box{};
    lg::Point text_at{};
    LayoutContent(icon_box, text_at);
    const lg::Color ink = InkColor(theme);
    const int pushed = PushContent(painter);
    if (!text_.empty()) label_.Draw(painter, text_at, ink, Surface(theme));
    if (icon_ != lg::Icon::None) DrawIcon(painter, icon_, icon_box, ink);
    for (int i = 0; i < pushed; ++i) painter.PopTransform();
    if (FocusVisible()) DrawFocusRing(painter, r, r.h * 0.5f, 2.0f, true);   // ring-2 ring-offset-2
}

void Button::OnMouseDown(lg::Point local, uint32_t) {
    if (!CanInteract()) return;
    pointer_ = local;
    down_at_ = {local.x - absolute_.w * 0.5f, local.y - absolute_.h * 0.5f};
    BeginPress(local, absolute_, true);
}

void Button::OnMouseMove(lg::Point local, uint32_t buttons) {
    GlassOf::OnMouseMove(local, buttons);
    if (pressed_) Animate();
}

void Button::OnMouseUp(lg::Point local, uint32_t) {
    if (!pressed_) return;
    EndPress();
    if (LocalInside(absolute_, local) && click_) click_();
}

bool Button::OnKey(uint32_t vk) {
    if (vk == kVkReturn || vk == kVkSpace) {
        if (CanInteract()) Flash({0.0f, 0.0f}, absolute_, false);
        return AutomationInvoke();
    }
    return false;
}

bool Button::AutomationInvoke() {
    if (!CanInteract()) return false;
    if (click_) click_();
    return true;
}

} // namespace lg
