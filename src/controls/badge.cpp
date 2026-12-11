// badge.cpp —— 玻璃徽章。透镜参数照抄 glass-badge.tsx（OPTION_UNITS 80，OPTICS 0.9）。
#include <windows.h>   // 先于 LUMEN：GetCursorPos / GetDpiForWindow
#include "lg/Type.h"
#include "lg/Badge.h"
#include "lg/Core.h"
#include <algorithm>
#include <cmath>

namespace lg {

namespace {
constexpr float kOptionUnits = 80.0f;
constexpr float kOptics = kOptionUnits * 1.35f / 120.0f;
constexpr float kHoverSpeed = 3.5f;
constexpr float kHoverAccel = 1.6f;
constexpr float kFont = type::kCaption;
}

Badge& Badge::Text(std::wstring_view text) {
    text_ = std::wstring(text);
    Invalidate();
    return *this;
}
Badge& Badge::Paint(lg::Color paint) {
    paint_ = paint;
    Invalidate();
    return *this;
}
Badge& Badge::Ink(lg::Color ink) {
    ink_ = ink;
    Invalidate();
    return *this;
}
Badge& Badge::DotColor(lg::Color dot) {
    dot_ = dot;
    Invalidate();
    return *this;
}
Badge& Badge::Speed(float loops_per_second) {
    speed_ = std::max(0.0f, loops_per_second);
    Animate();
    return *this;
}
Badge& Badge::Coverage(float tint) {
    coverage_ = std::clamp(tint, 0.0f, 1.0f);
    Invalidate();
    return *this;
}
Badge& Badge::Width(float width) {
    width_ = std::max(22.0f, width);
    RelayoutParent();
    return *this;
}
Badge& Badge::Over(const lg::Control& target, lg::Color color, float radius) {
    over_ = &target;
    over_color_ = color;
    over_radius_ = std::max(0.0f, radius);
    Invalidate();
    return *this;
}

lg::Size Badge::Measure(lg::Size, const lg::Theme&) { return {width_, 22.0f}; }

// 网站只认鼠标（pointerType === 'mouse'）悬停在定位父元素上。徽章自己不接收指针，
// 所以直接问光标：客户区 DIP 落在目标的绝对矩形里（与 LUMEN 命中测试同一坐标）。
bool Badge::PointerOver() const {
    HWND hwnd = static_cast<HWND>(NativeWindow());
    if (!hwnd) return false;
    POINT screen{};
    if (!GetCursorPos(&screen)) return false;
    HWND under = WindowFromPoint(screen);
    if (under != hwnd && !IsChild(hwnd, under)) return false;   // 被别的窗口挡住
    POINT pt = screen;
    if (!ScreenToClient(hwnd, &pt)) return false;
    const UINT dpi = GetDpiForWindow(hwnd);
    const float s = dpi > 0 ? static_cast<float>(dpi) / 96.0f : 1.0f;
    const lg::Point p{static_cast<float>(pt.x) / s, static_cast<float>(pt.y) / s};
    const lg::Control& t = over_ ? *over_ : static_cast<const lg::Control&>(*this);
    return t.AbsoluteBounds().Contains(p);
}

bool Badge::TickMotion(float dt) {
    bool moving = GlassOf::TickMotion(dt);
    if (MotionScale() <= 0.0f || speed_ <= 0.0f) return moving;
    rate_ += ((PointerOver() ? kHoverSpeed : 1.0f) - rate_) * std::min(1.0f, dt * kHoverAccel);
    offset_ = std::fmod(offset_ + dt * speed_ * rate_, 1000.0f);
    return true;   // 文字一直在流动
}

void Badge::Draw(lg::Painter& painter, const lg::Theme& theme) {
    if (!AnimationListed() && MotionScale() > 0.0f && speed_ > 0.0f) Animate();
    const lg::Rect& a = absolute_;
    const float w = a.w, h = a.h;
    const lg::Color paint = tint_.a > 0.0f ? lg::Color{tint_.r, tint_.g, tint_.b, 1.0f} : paint_;
    const lg::Color dot = dot_.a > 0.0f ? dot_ : ink_;
    const bool still = MotionScale() <= 0.0f || speed_ <= 0.0f;

    // 玻璃下方：底色（tint 不透明度）+ 流动的文字与小方点。
    GlassOverlay layers[kMaxGlassOverlays];
    int n = 0;
    const float pad_x = 6.0f, pad_top = 8.0f, pad_bottom = std::round(h * 0.9f + 6.0f);
    // 背后的东西（网站 drawDom 抓拍徽章背后的内容）：声明了的瓦片/卡片色块。
    if (over_ && over_color_.a > 0.0f) {
        const lg::Rect& t = over_->AbsoluteBounds();
        layers[n++] = {OverlayKind::Rect, t, std::min(over_radius_, std::min(t.w, t.h) * 0.5f), over_color_};
    }
    layers[n++] = {OverlayKind::Rect, {a.x - pad_x, a.y - pad_top, w + 2 * pad_x, h + pad_top + pad_bottom}, 0.0f,
                   lg::Color{paint.r, paint.g, paint.b, coverage_}};
    const float mid = a.y + h * 0.5f + 0.5f;
    if (still) {
        GlassOverlay t{OverlayKind::Text, {a.x, a.y, w, h}, 0.0f, ink_};
        t.text = text_;
        t.font_size = kFont;
        t.font_weight = 600;
        layers[n++] = t;
    } else {
        // 网站：measureText(children).width + 12，字体同玻璃下的文字（Geist 12 / 600）。
        measure_.Set(text_, kFont, 600);
        const float tw = std::max(8.0f, measure_.Size().w + 12.0f);
        for (float x = -std::fmod(offset_, 1.0f) * tw - tw; x < w + tw && n + 2 <= kMaxGlassOverlays; x += tw) {
            if (x + tw < -pad_x || x - 2.0f > w + pad_x) continue;   // 完全在透镜外：省下叠层名额
            GlassOverlay t{OverlayKind::Text, {a.x + x, a.y, tw, h}, 0.0f, ink_};
            t.text = text_;
            t.font_size = kFont;
            t.font_weight = 600;
            layers[n++] = t;
            layers[n++] = {OverlayKind::Rect, {a.x + x - 2.0f, mid - 2.0f, 4.0f, 4.0f}, 0.0f, dot};
        }
    }

    // 透镜（设计单位：80 = 徽章高度）。
    kit::Lens lens;
    lens.unit = h / kOptionUnits;
    lens.bevel = kOptionUnits * 0.42f;
    lens.refract = 22.0f * kOptics;
    lens.mag = 0.1f;
    lens.disp = 0.12f;
    lens.blur_center = 0.0f;
    lens.blur_edge = 2.2f;
    lens.frost = 0.0f;
    lens.rim = 0.55f;
    lens.caustic = 0.08f;
    lens.inner = 0.1f;
    lens.top_refl = 0.3f;
    lens.top_base = 0.02f;
    lens.fresnel = 0.02f;
    lens.shadow_opacity = 0.1f;
    lens.shadow_softness = 30.0f * kOptics;
    lens.shadow_offset = 12.0f * kOptics;
    lens.edge_clear = 0.0f;
    lens.runtime_palette = false;

    const bool dark = IsDarkTheme(theme);
    GlassPaint g;
    g.shape = {a, h * 0.5f};
    g.material = ResolveMaterial();
    g.material.tinted = false;
    g.has_lens = true;
    g.lens = lens;
    g.mode = KitMode::Refract;
    g.dark = dark;
    g.surface = Surface(theme);
    g.overlays = layers;
    g.overlay_count = n;
    FillLight(g, a, dark);
    if (!PaintGlass(painter, *this, g)) {
        // 兜底：实色胶囊 + 居中文字（网站的 CSS 外观）。
        painter.FillRoundedRect(a, h * 0.5f, paint);
        painter.DrawText(text_, a, lg::TextRole::CaptionStrong, ink_, lg::Align::Center);
    }
}

} // namespace lg
