// card.cpp —— 玻璃卡片。参数照抄 glass-card.tsx：bendMode radial、bendDepth 0.7、bendCurve 12、
// saturation 1.5、refraction 1（= 0.065 × 视口）、tint 0.85 白 / 暗色 #282828 × 0.62。
#include "lg/Card.h"
#include "lg/Popup.h"
#include "lg/Draw.h"
#include "lg/Core.h"
#include <algorithm>
#include <cmath>

namespace lg {

Card::Card() {
    Padding(20.0f, 18.0f);
    Spacing(8.0f);
}

Card& Card::Material(const lg::Material& material) {
    material_ = material;
    own_material_ = true;
    Invalidate();
    return *this;
}

Card& Card::Radius(float radius) {
    radius_ = radius;
    Invalidate();
    return *this;
}

Card& Card::Coverage(float tint) {
    coverage_ = std::clamp(tint, 0.0f, 1.0f);
    Invalidate();
    return *this;
}

void Card::Draw(lg::Painter& painter, const lg::Theme& theme) {
    const lg::Rect& r = AbsoluteBounds();
    const PageColors page = PageOf(*this, theme);
    const bool dark = page.dark;
    lg::Material m = own_material_ ? material_ : HostMaterial(*this);
    GlassPaint g;
    g.shape = {r, radius_};
    g.dark = dark;
    g.surface = page.stage;
    if (m.optics == GlassOptics::Kit && !m.tinted) {
        // 卡片自己的着色：用户给的覆盖率优先，否则 0.85 白 / 0.62 暗灰；磨砂预设保持更厚。
        const float base = dark ? 0.62f : 0.85f;
        m.tint = coverage_ >= 0.0f ? coverage_ : std::max(base, own_material_ ? m.tint : base);
        if (dark && m.line.a <= 0.0f) m.line = {1.0f, 1.0f, 1.0f, 0.45f};
        if (dark && m.outline <= 0.0f) m.outline = 0.17f;   // glass-card.tsx DARK.outlineAlpha
        g.mode = KitMode::Radial;
        g.radial = 0.065f * std::max(0.0f, m.refraction);
        // 卡片的透镜：静止的按钮透镜（swell = false），按卡片高度着色。
        // glass-card.tsx CARD_OPTICS：无色散、无放大、无光（light 0）、无透镜阴影（阴影是 CSS 两层投影）。
        // 暗页上若沿用宿主材质的光，顶部反射/内光会把 #282828 洗成浅灰，白字看不清。
        kit::LayerLook look;
        look.tint = m.tint;
        look.refraction = m.refraction;
        look.dispersion = 0.0f;
        look.magnify = 0.0f;
        look.light = 0.0f;
        look.shadow = 0.0f;
        look.swell = false;
        g.has_lens = true;
        g.lens = kit::LayerLens(r.h, 0.0f, look);
        g.lens.frost = m.tint;
    }
    g.material = m;
    // LIGHT：按住处的白光（engine.ts shineOf：强度按页面亮度在 0.16..0.3 之间）。
    const float shine = kit::Saturate(light_.x);
    if (shine > 0.0f) {
        const lg::Color s = page.stage;
        const float lum = 0.2126f * s.r + 0.7152f * s.g + 0.0722f * s.b;
        const float strength = kit::Lerp(kit::kLight.strength_dark, kit::kLight.strength, kit::Smooth(0.25f, 0.6f, lum));
        g.light.light = light_at_;
        g.light.light_radius = std::clamp(kit::kLight.size * 2.0f * std::max(r.w, r.h) * 0.5f, kit::kLight.size_min,
                                          kit::kLight.size_max);
        g.light.light_white = shine * strength;
    }
    // 卡片下方的页面内容（live）：每帧重新取。
    under_buf_.clear();
    if (under_) under_(r.Inset(-24.0f, -24.0f), under_buf_);
    g.overlays = under_buf_.data();
    g.overlay_count = static_cast<int>(std::min<size_t>(under_buf_.size(), kMaxGlassOverlays));
    if (g.has_lens) {
        // glass-card.tsx SHADOW：0 16.5px 36px / 0 26.4px 55.9px，各 8% 黑（DrawGlow：spread 1 ≈ 20 DIP 模糊）。
        const lg::Color shade{0.0f, 0.0f, 0.0f, 0.08f};
        DrawBoxShadow(painter, r, radius_, 16.5f, 36.0f, shade);
        DrawBoxShadow(painter, r, radius_, 26.4f, 55.9f, shade);
    }
    PaintGlass(painter, *this, g);
    lg::StackPanel::Draw(painter, theme);
}

namespace {
// 子树里 p 所在的最深控件链上是否有可交互的控件（有自动化模式 = 按钮、开关、输入等；
// 能滚动的视口也算——否则卡片吞掉命中，滚轮冒到外层、滚动条也收不到悬停）。
bool InteractiveAt(const lg::Control& c, lg::Point p) {
    const lg::Rect& r = c.AbsoluteBounds();
    if (!c.Visible() || p.x < r.x || p.y < r.y || p.x > r.Right() || p.y > r.Bottom()) return false;
    // 带说明的文字也需要收到悬停，否则窗口的玻璃提示只能命中卡片。
    if (c.Enabled() && c.HasToolTip()) return true;
    // 下拉框、菜单等弹出控件独立处理输入，即使没有声明 UIA 模式也要把点击交给触发器。
    if (c.AutomationPatterns() != 0 || dynamic_cast<const lg::ScrollViewer*>(&c) ||
        dynamic_cast<const lg::Popup*>(&c)) return true;
    if (const lg::Panel* panel = c.AsPanel()) {
        for (size_t i = panel->ChildCount(); i-- > 0;) {
            if (InteractiveAt(panel->Child(i), p)) return true;
        }
    }
    return false;
}
}  // namespace

bool Card::CapturesOverlay(lg::Point p) const {
    for (size_t i = ChildCount(); i-- > 0;) {
        if (InteractiveAt(Child(i), p)) return false;
    }
    return true;
}

void Card::OnMouseDown(lg::Point local, uint32_t buttons) {
    lg::StackPanel::OnMouseDown(local, buttons);
    const lg::Rect& r = AbsoluteBounds();
    pressed_ = true;
    // 光停在按下的那一点，不跟手。
    light_at_ = {local.x - r.w * 0.5f, local.y - r.h * 0.5f};
    Animate();
}

void Card::OnMouseUp(lg::Point local, uint32_t buttons) {
    lg::StackPanel::OnMouseUp(local, buttons);
    pressed_ = false;
    Animate();
}

bool Card::OnAnimate(float dt_seconds) {
    const bool base = lg::StackPanel::OnAnimate(dt_seconds);
    const float dt = std::min(dt_seconds, 0.05f);
    bool moving;
    if (MotionScale() <= 0.0f) {
        light_.Snap(pressed_ ? 1.0f : 0.0f);
        moving = false;
    } else {
        moving = light_.Step(pressed_ ? 1.0f : 0.0f, pressed_ ? kit::kLight.rise : kit::kLight.fade, dt);
    }
    Invalidate();
    return base || moving;
}

} // namespace lg
