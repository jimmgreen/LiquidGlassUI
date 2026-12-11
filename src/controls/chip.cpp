// chip.cpp —— 玻璃标签 / 筛选片：选中时强调色像墨水在玻璃里晕开；移除时收成水珠蒸发、邻居滑过来补位。
#include "lg/Chip.h"
#include "lg/Core.h"
#include <algorithm>
#include <cmath>

namespace lg {

namespace {
constexpr uint32_t kVkBack = 0x08, kVkReturn = 0x0D, kVkSpace = 0x20, kVkDelete = 0x2E;
constexpr float kPadX = 12.0f, kGap = 6.0f;
constexpr kit::SpringParam kDyeIn{11.0f, 0.95f};
constexpr kit::SpringParam kDyeOut{14.0f, 1.0f};
constexpr kit::SpringParam kCheck{16.0f, 0.7f};
constexpr kit::SpringParam kSwell{16.0f, 0.62f};
constexpr kit::SpringParam kGone{9.0f, 1.0f};
constexpr float kHoverSwell = 0.04f;

lg::Color Mix(lg::Color a, lg::Color b, float t) noexcept {
    return {kit::Lerp(a.r, b.r, t), kit::Lerp(a.g, b.g, t), kit::Lerp(a.b, b.b, t), kit::Lerp(a.a, b.a, t)};
}
float Clamp01(float v) noexcept { return std::clamp(v, 0.0f, 1.0f); }
}  // namespace

Chip::Chip(std::wstring_view text, lg::Icon icon) : text_(text), icon_(icon) { accessible_name_ = text_; }

Chip& Chip::Text(std::wstring_view text) {
    text_ = std::wstring(text);
    accessible_name_ = text_;
    RelayoutParent();
    return *this;
}

Chip& Chip::Icon(lg::Icon icon) {
    icon_ = icon;
    RelayoutParent();
    return *this;
}

Chip& Chip::Selectable(bool on) {
    selectable_ = on;
    RelayoutParent();
    return *this;
}

Chip& Chip::Selected(bool on) {
    selected_ = on;
    dye_.Snap(on ? 1.0f : 0.0f);
    check_.Snap(on && selectable_ ? 1.0f : 0.0f);
    dye_origin_ = {absolute_.w * 0.5f, absolute_.h * 0.5f};
    RelayoutParent();
    return *this;
}

Chip& Chip::Removable(bool on) {
    removable_ = on;
    RelayoutParent();
    return *this;
}

Chip& Chip::SizeClass(GlassSize size) {
    size_ = size;
    RelayoutParent();
    return *this;
}

bool Chip::AutomationToggle() {
    if (!selectable_) return false;
    Flip({absolute_.w * 0.5f, absolute_.h * 0.5f});
    return true;
}

float Chip::Height() const noexcept {
    return size_ == GlassSize::Small ? 24.0f : (size_ == GlassSize::Medium ? 28.0f : 32.0f);
}

float Chip::NaturalWidth() const {
    const float is = IconSize();
    float w = kPadX * 2.0f + run_.Size().w;
    const bool lead_icon = icon_ != lg::Icon::None;
    // 勾：有图标时勾替换图标（不改宽）；没图标时从 0 宽挤出来。
    if (lead_icon) w += is + kGap;
    else if (selectable_) w += (is + kGap) * Clamp01(check_.x);
    if (removable_) w += Height() * 0.64f + 2.0f - 4.0f;   // × 圆（0.64h）贴右边，右内边距收窄
    return w;
}

lg::Size Chip::Measure(lg::Size, const lg::Theme&) {
    run_.Set(text_, FontSize(), 500);
    const float h = Height();
    const float m = std::ceil(h * 0.12f);
    const float g = Clamp01(gone_.x);
    // 蒸发：前半程宽度收成 h（水珠），后半程连同水珠一起缩没 —— 布局宽度一路跟着收，邻居滑过来。
    const float nat = NaturalWidth();
    const float a = std::min(1.0f, g * 2.0f), b = std::max(0.0f, g * 2.0f - 1.0f);
    const float w = kit::Lerp(nat, h, a) * (1.0f - b);
    return {w + m * 2.0f * (1.0f - b), h + m * 2.0f};
}

lg::Rect Chip::Capsule() const {
    const float h = Height();
    const float g = Clamp01(gone_.x);
    const float a = std::min(1.0f, g * 2.0f), b = std::max(0.0f, g * 2.0f - 1.0f);
    const float w = kit::Lerp(NaturalWidth(), h, a);
    const float s = 1.0f - b;
    const float cx = absolute_.x + absolute_.w * 0.5f, cy = absolute_.y + absolute_.h * 0.5f;
    return CenterRect(cx, cy, w * 0.5f * s, h * 0.5f * s);
}

lg::Rect Chip::CloseRect() const {
    const lg::Rect c = Capsule();
    const float d = Height() * 0.64f;
    return {c.Right() - 4.0f - d, c.y + (c.h - d) * 0.5f, d, d};
}

bool Chip::InClose(lg::Point local) const {
    if (!removable_) return false;
    const lg::Rect r = CloseRect();
    const float x = absolute_.x + local.x, y = absolute_.y + local.y;
    return x >= r.x - 3.0f && x <= r.Right() + 3.0f && y >= r.y - 4.0f && y <= r.Bottom() + 4.0f;
}

void Chip::Flip(lg::Point origin_local) {
    if (!selectable_ || removing_) return;
    selected_ = !selected_;
    // 晕开：从按点开始；取消时缩回按点。
    dye_origin_ = origin_local;
    if (MotionScale() <= 0.0f) {
        dye_.Snap(selected_ ? 1.0f : 0.0f);
        check_.Snap(selected_ ? 1.0f : 0.0f);
    }
    Animate();
    RelayoutParent();
    if (toggle_) toggle_(selected_);
}

void Chip::StartRemove() {
    if (removing_) return;
    removing_ = true;
    if (pressed_) EndPress();
    if (MotionScale() <= 0.0f) gone_.Snap(1.0f);
    Animate();
}

void Chip::PaintContent(lg::Painter& painter, const lg::Theme& theme, bool prepare) {
    const lg::Rect c = Capsule();
    const float g = Clamp01(gone_.x);
    const float fade = Clamp01(1.0f - g * 5.0f) * (Enabled() ? 1.0f : 0.4f);
    if (fade <= 0.0f) return;
    const float dye = Clamp01(dye_.x);
    lg::Color ink = Mix(GlassInk(theme), {1, 1, 1, 1}, dye);
    ink.a *= fade;
    const lg::Color back = Surface(theme);
    const float is = IconSize();
    const float cy = c.y + c.h * 0.5f;
    float x = c.x + kPadX;
    const bool lead_icon = icon_ != lg::Icon::None;
    const float ck = selectable_ ? Clamp01(check_.x) : 0.0f;
    if (lead_icon || ck > 0.01f) {
        const lg::Rect ir{x, cy - is * 0.5f, is, is};
        if (!prepare) {
            if (lead_icon) {
                // 有图标：勾在原位替换图标（图标缩小淡出，勾放大淡入）。
                if (ck < 0.99f) {
                    lg::Color ic = ink;
                    ic.a *= 1.0f - ck;
                    DrawIcon(painter, icon_, ScaleRect(ir, 1.0f - 0.4f * ck, 1.0f - 0.4f * ck), ic);
                }
                if (ck > 0.01f) {
                    lg::Color cc = ink;
                    cc.a *= ck;
                    DrawIcon(painter, lg::Icon::Check, ScaleRect(ir, 0.6f + 0.4f * ck, 0.6f + 0.4f * ck), cc);
                }
            } else {
                lg::Color cc = ink;
                cc.a *= ck;
                DrawIcon(painter, lg::Icon::Check, ScaleRect(ir, 0.5f + 0.5f * ck, 0.5f + 0.5f * ck), cc);
            }
        }
        x += (is + kGap) * (lead_icon ? 1.0f : ck);
    }
    const lg::Point at{x, cy - run_.Size().h * 0.5f};
    if (prepare) run_.Prepare(painter, at, ink, back);
    else run_.Draw(painter, at, ink, back);
    if (removable_ && !prepare) {
        const lg::Rect cr = CloseRect();
        if (close_hot_ || close_down_) {
            const lg::Color hc = dye > 0.5f ? lg::Color{1, 1, 1, (close_down_ ? 0.32f : 0.22f) * fade}
                                               : lg::Color{ink.r, ink.g, ink.b, (close_down_ ? 0.16f : 0.1f) * fade};
            painter.FillRoundedRect(cr, cr.h * 0.5f, hc);
        }
        const float xs = std::round(cr.h * 0.62f);
        DrawIcon(painter, lg::Icon::Cancel01, CenterRect(cr.x + cr.w * 0.5f, cr.y + cr.h * 0.5f, xs * 0.5f, xs * 0.5f), ink);
    }
}

void Chip::Prepare(lg::Painter& painter, const lg::Theme& theme) {
    run_.Set(text_, FontSize(), 500);
    const lg::Rect c = Capsule();
    painter.PrepareRoundedClip(c, c.h * 0.5f);
    PaintContent(painter, theme, true);
}

void Chip::Draw(lg::Painter& painter, const lg::Theme& theme) {
    if (removed_) return;
    const bool dark = IsDarkTheme(theme);
    const lg::Rect c = Capsule();
    if (c.w < 1.0f || c.h < 1.0f) return;
    const float g = Clamp01(gone_.x);
    const float alpha = (Enabled() ? 1.0f : 0.4f) * (1.0f - std::max(0.0f, g * 2.0f - 1.0f) * 0.6f);
    const float dye = Clamp01(dye_.x);

    // 墨水：以按点为圆心的强调色圆，半径 = dye × 到最远角的距离；正常画一遍（胶囊裁切），再交给玻璃作覆盖层。
    GlassOverlay layers[2];
    int nl = 0;
    painter.PushRoundedClip(c, c.h * 0.5f);   // 墨水与内容都裁在胶囊里（Prepare 里已准备）
    if (dye > 0.001f) {
        const lg::Point o{absolute_.x + std::clamp(dye_origin_.x, 0.0f, absolute_.w),
                             absolute_.y + std::clamp(dye_origin_.y, 0.0f, absolute_.h)};
        const float reach1 = std::max(std::hypot(o.x - c.x, o.y - c.y), std::hypot(c.Right() - o.x, c.Bottom() - o.y));
        const float reach2 = std::max(std::hypot(c.Right() - o.x, o.y - c.y), std::hypot(o.x - c.x, c.Bottom() - o.y));
        const float rad = std::max(reach1, reach2) * dye + 0.5f;
        lg::Color ac = tokens::kAccent;
        ac.a *= alpha;
        const lg::Rect drop = CenterRect(o.x, o.y, rad, rad);
        painter.FillRoundedRect(drop, rad, ac);
        layers[nl].kind = OverlayKind::Rect;
        layers[nl].rect = drop;
        layers[nl].radius = rad;
        layers[nl].color = tokens::kAccent;
        ++nl;
    }
    painter.PopRoundedClip();
    const float k = 1.0f + swell_.x + 0.05f * Clamp01(press_.x);
    const lg::Rect g_r = ScaleRect(c, 1.0f + (k - 1.0f) * c.h / std::max(c.w, 1.0f) * 1.5f, k);
    GlassPaint gp;
    gp.shape = {g_r, g_r.h * 0.5f};
    gp.material = ResolveMaterial();
    gp.material.tint = kit::Lerp(gp.material.tint, 0.08f, dye);   // 墨水晕开处盖色变薄，强调色透出来
    gp.rest_height = Height();
    gp.press = press_.x;
    gp.dark = dark;
    gp.surface = Surface(theme);
    gp.alpha = alpha;
    gp.smooth_k = kit::CohesionSoftness(c.h);
    gp.overlays = layers;
    gp.overlay_count = nl;
    FillLight(gp, g_r, dark);
    PaintGlass(painter, *this, gp);
    // 字、图标、勾、× 都在玻璃上面（与 Button 一致）。
    PaintContent(painter, theme, false);
    if (FocusVisible() && !removing_) DrawFocusRing(painter, c, c.h * 0.5f, 2.0f, true);
}

lg::CursorShape Chip::CursorAt(lg::Point local) const {
    if (!Enabled() || removing_) return lg::CursorShape::Arrow;
    return selectable_ || InClose(local) ? lg::CursorShape::Hand : lg::CursorShape::Arrow;
}

void Chip::OnMouseEnter() {
    GlassOf::OnMouseEnter();
    Animate();
}

void Chip::OnMouseMove(lg::Point local, uint32_t buttons) {
    GlassOf::OnMouseMove(local, buttons);
    const bool h = InClose(local) && !removing_;
    if (h != close_hot_) {
        close_hot_ = h;
        Invalidate();
    }
}

void Chip::OnMouseLeave() {
    GlassOf::OnMouseLeave();
    close_hot_ = close_down_ = false;
    if (pressed_) EndPress();
    Animate();
}

void Chip::OnMouseDown(lg::Point local, uint32_t) {
    if (!Enabled() || removing_) return;
    pointer_ = local;
    close_down_ = InClose(local);
    if (close_down_) {
        Invalidate();
        return;
    }
    if (selectable_) BeginPress(local, Capsule(), false);
}

void Chip::OnMouseUp(lg::Point local, uint32_t) {
    if (removing_) return;
    const bool was_close = close_down_;
    close_down_ = false;
    const bool was_pressed = pressed_;
    if (pressed_) EndPress();
    if (was_close) {
        if (InClose(local)) StartRemove();
        Invalidate();
        return;
    }
    const lg::Rect c = Capsule();
    const float x = absolute_.x + local.x, y = absolute_.y + local.y;
    if (was_pressed && selectable_ && x >= c.x && x <= c.Right() && y >= c.y && y <= c.Bottom()) Flip(local);
}

bool Chip::OnKey(uint32_t vk) {
    if (!Enabled() || removing_) return false;
    if ((vk == kVkSpace || vk == kVkReturn) && selectable_) {
        Flash({0.0f, 0.0f}, Capsule(), false);
        Flip({absolute_.w * 0.5f, absolute_.h * 0.5f});
        return true;
    }
    if ((vk == kVkDelete || vk == kVkBack) && removable_) {
        StartRemove();
        return true;
    }
    return false;
}

bool Chip::TickMotion(float dt) {
    bool moving = GlassOf::TickMotion(dt);
    const bool still = MotionScale() <= 0.0f;
    const float dt_ = selected_ ? 1.0f : 0.0f;
    const float ct = selected_ && selectable_ ? 1.0f : 0.0f;
    const float st = hovered_ && Enabled() && (selectable_ || removable_) && !removing_ ? kHoverSwell : 0.0f;
    const float before = check_.x;
    if (still) {
        dye_.Snap(dt_);
        check_.Snap(ct);
        swell_.Snap(st);
    } else {
        moving = dye_.Step(dt_, selected_ ? kDyeIn : kDyeOut, dt) || moving;
        moving = check_.Step(ct, kCheck, dt) || moving;
        moving = swell_.Step(st, kSwell, dt) || moving;
    }
    bool relayout = icon_ == lg::Icon::None && selectable_ && std::fabs(check_.x - before) > 1e-4f;
    if (removing_ && !removed_) {
        if (still) gone_.Snap(1.0f);
        else moving = gone_.Step(1.0f, kGone, dt) || moving;
        relayout = true;
        if (gone_.x >= 0.995f) {
            removed_ = true;
            Visible(false);
            if (remove_) remove_();
            return false;
        }
        moving = true;
    }
    if (relayout) RelayoutParent();
    return moving;
}

}  // namespace lg
