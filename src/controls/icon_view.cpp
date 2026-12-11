// icon_view.cpp —— lg::IconView：库图标的三种玻璃形态（Glyph 刻痕 / Bead 清透珠 / Tile 着色瓦片）。
#include "lg/IconView.h"
#include "lg/Draw.h"
#include "lg/GlassPaint.h"
#include <algorithm>
#include <cmath>

namespace lg {
namespace {
constexpr uint32_t kVkReturn = 0x0D, kVkSpace = 0x20;
}

IconView& IconView::Glyph(lg::Icon icon) {
    if (icon_ == icon) return *this;
    icon_ = icon;
    Invalidate();
    return *this;
}

IconView& IconView::IconSize(float size) {
    size = std::max(1.0f, size);
    if (size_ == size) return *this;
    size_ = size;
    RelayoutParent();
    Invalidate();
    return *this;
}

IconView& IconView::Stroke(float stroke) {
    stroke_ = stroke;
    Invalidate();
    return *this;
}

IconView& IconView::Tone(LabelTone tone) {
    tone_ = tone;
    Invalidate();
    return *this;
}

IconView& IconView::Ink(lg::Color color) {
    ink_ = color;
    Invalidate();
    return *this;
}

IconView& IconView::Engrave(bool value) {
    engrave_ = value;
    Invalidate();
    return *this;
}

IconView& IconView::Bead(float pad) {
    style_ = IconStyle::Bead;
    pad_ = std::max(0.0f, pad);
    RelayoutParent();
    Invalidate();
    return *this;
}

IconView& IconView::Tile(lg::Color tint, float pad, float radius) {
    style_ = tint.a > 0.0f ? IconStyle::Tile : IconStyle::Glyph;
    tile_ = tint;
    pad_ = std::max(0.0f, pad);
    tile_radius_ = radius;
    RelayoutParent();
    Invalidate();
    return *this;
}

IconView& IconView::OnClick(std::function<void()> fn) {
    click_ = std::move(fn);
    return *this;
}

float IconView::Box() const noexcept { return style_ == IconStyle::Glyph ? size_ : size_ + pad_ * 2.0f; }

lg::Size IconView::Measure(lg::Size, const lg::Theme&) {
    const float s = std::ceil(Box());
    return {s, s};
}

lg::Rect IconView::Rest() const {
    const lg::Rect r = AbsoluteBounds();
    const float b = Box();
    return {std::round(r.x + (r.w - b) * 0.5f), std::round(r.y + (r.h - b) * 0.5f), b, b};
}

float IconView::Scale() const noexcept {
    const float p = std::clamp(press_.x, -0.12f, 1.15f);
    return kit::Lerp(1.0f, kit::kPressScale, p);
}

lg::Color IconView::InkOf(const lg::Theme& theme) const {
    if (ink_.a > 0.0f) return ink_;
    const lg::PageColors p = lg::PageOf(*this, theme);
    lg::Color c;
    if (style_ == IconStyle::Tile) {
        c = lg::Color{1.0f, 1.0f, 1.0f, 1.0f};   // 实色玻璃上的白图标
    } else if (style_ == IconStyle::Bead && tone_ == LabelTone::Primary) {
        c = GlassInk(theme);                       // 清透玻璃上的字色（data-glass-tone）
    } else {
        switch (tone_) {
        case LabelTone::Secondary: c = p.muted_fg; break;
        case LabelTone::Tertiary: c = p.faint; break;
        case LabelTone::Accent: c = p.ring; break;
        case LabelTone::Success: c = lg::Color::Hex(p.dark ? 0x4ADE80 : 0x16A34A); break;
        case LabelTone::Warning: c = lg::Color::Hex(p.dark ? 0xFBBF24 : 0xB45309); break;
        case LabelTone::Danger: c = lg::Color::Hex(p.dark ? 0xF87171 : 0xDC2626); break;
        case LabelTone::Primary:
        default: c = p.foreground; break;
        }
    }
    if (!Enabled()) c.a *= 0.45f;
    return c;
}

void IconView::OnMouseDown(lg::Point local, uint32_t) {
    if (style_ == IconStyle::Glyph || !Enabled()) return;
    BeginPress(local, Rest(), true);   // 光从按点进入（GLOW），透镜鼓起
}

void IconView::OnMouseUp(lg::Point local, uint32_t) {
    if (!pressed_) return;
    EndPress();
    if (LocalInside(absolute_, local) && click_) click_();
}

bool IconView::OnKey(uint32_t vk) {
    if (!click_ || (vk != kVkReturn && vk != kVkSpace)) return false;
    if (Enabled() && style_ != IconStyle::Glyph) Flash({0.0f, 0.0f}, Rest(), false);
    return AutomationInvoke();
}

bool IconView::AutomationInvoke() {
    if (!Enabled()) return false;
    if (click_) click_();
    return true;
}

void IconView::Draw(lg::Painter& painter, const lg::Theme& theme) {
    if (icon_ == lg::Icon::None) return;
    const lg::Rect rest = Rest();
    const lg::Color ink = InkOf(theme);

    if (style_ == IconStyle::Glyph) {
        const lg::Rect ir = rest;
        // 刻痕：图标下方 1px 的白色高光，与 Divider 的接缝同一语言（深页高光不可见，省掉）。
        if (engrave_ && !IsDarkTheme(theme) && ink.a > 0.0f) {
            lg::DrawIcon(painter, icon_, {ir.x, ir.y + 1.0f, ir.w, ir.h}, {1.0f, 1.0f, 1.0f, 0.75f * ink.a}, stroke_);
        }
        lg::DrawIcon(painter, icon_, ir, ink, stroke_);
        if (FocusVisible()) DrawFocusRing(painter, ir, 4.0f, 2.0f);
        return;
    }

    // Bead / Tile：与按钮同一套外形动画——按压整体放大（1 → 1.08），悬停宽高各自的欠阻尼弹簧再鼓 0.08 边长。
    const bool dark = IsDarkTheme(theme);
    const float b = rest.w, k = Scale();
    const float grow = b * kit::kHoverGrow;
    const float hx = b * 0.5f * k + grow * hover_x_.x;
    const float hy = b * 0.5f * k + grow * hover_y_.x;
    const lg::Rect glass = CenterRect(rest.x + b * 0.5f, rest.y + b * 0.5f, hx, hy);
    const float radius = style_ == IconStyle::Bead ? std::min(hx, hy)
                                                   : (tile_radius_ >= 0.0f ? tile_radius_ : b * 0.28f) * (hy / (b * 0.5f));

    GlassPaint g;
    g.shape = {glass, radius};
    g.material = ResolveMaterial();
    if (style_ == IconStyle::Tile) {
        g.material.tinted = true;
        g.material.color = tile_;
    }
    g.rest_height = b;
    g.press = press_.x;
    g.dark = dark;
    g.surface = Surface(theme);
    g.alpha = Enabled() ? 1.0f : 0.4f;
    FillLight(g, glass, dark);
    if (!PaintGlass(painter, *this, g)) {
        const lg::Color fb = style_ == IconStyle::Tile ? tile_ : (dark ? lg::Color{1.0f, 1.0f, 1.0f, 0.10f} : lg::Color{1.0f, 1.0f, 1.0f, 0.6f});
        painter.FillRoundedRect(glass, radius, fb);
    }

    // 图标随玻璃一起放大（珠子里的东西被透镜放大），中心不动。
    const float is = size_ * (hy / (b * 0.5f));
    const lg::Rect ir{glass.x + (glass.w - is) * 0.5f, glass.y + (glass.h - is) * 0.5f, is, is};
    lg::DrawIcon(painter, icon_, ir, ink, stroke_);
    if (FocusVisible()) DrawFocusRing(painter, rest, radius, 2.0f, style_ == IconStyle::Bead);
}

}  // namespace lg
