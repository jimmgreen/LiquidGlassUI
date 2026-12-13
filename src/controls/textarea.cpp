// textarea.cpp —— 玻璃多行文本框：Input 的输入框玻璃（无液滴），高度随内容弹簧伸展。
#include <windows.h>
#include "lg/Type.h"
#include "lg/Textarea.h"
#include "lg/Core.h"
#include <algorithm>
#include <cmath>

namespace lg {

namespace {
// 与 input.cpp 同一组值（Search 的输入框玻璃，glass-input.tsx OPTICS）
constexpr float kTint = 0.74f;
constexpr float kOutline = 0.13f;
constexpr float kShadow = 1.74f, kShadowSoftness = 4.17f, kShadowOffset = 1.82f;
constexpr float kFrostMip = 2.6f;
constexpr float kRadius = 20.0f;
constexpr float kLensRest = 40.0f;   // 透镜按 Medium Input 的高度弯折：边缘与 Input 一样
constexpr kit::SpringParam kGrow{18.0f, 0.86f};

lg::Color WithAlpha(lg::Color c, float a) noexcept {
    c.a *= a;
    return c;
}
bool CtrlDown() noexcept { return (GetKeyState(VK_CONTROL) & 0x8000) != 0; }
}  // namespace

Textarea::Textarea() {
    Chrome(false);
    Multiline(true);
    WordWrap(true);
    Restyle();
    // 文字变了：行数可能变，重新布局（框高跟着弹簧走）。
    OnTextChanged([this](std::wstring_view) { RelayoutParent(); });
}

Textarea::Textarea(std::wstring_view placeholder, int rows) : Textarea() {
    rows_ = std::max(1, rows);
    Placeholder(placeholder);
}

Textarea::~Textarea() = default;

void Textarea::Restyle() {
    lg::TextTypography t;
    t.family = std::wstring(OverlayFontFamily());
    t.size = kFont;
    t.weight = 500;
    t.line_height = kLine;
    Typography(t);
    placeholder_run_.Set(placeholder_text_, kFont, 400);
    label_run_.Set(label_text_, type::kBody, type::kMedium);
    const float top = Band() + kPadY;
    if (std::fabs(top - laid_pad_top_) > 0.01f) {
        laid_pad_top_ = top;
        ContentPadding(top);
    }
    SelectionFill({0.196f, 0.569f, 1.0f, 0.3f});
    RelayoutParent();
    Invalidate();
}

Textarea& Textarea::Placeholder(std::wstring_view text) {
    placeholder_text_ = std::wstring(text);
    TextBox::Placeholder(text);   // 读屏名
    Restyle();
    return *this;
}

Textarea& Textarea::Label(std::wstring_view text) {
    label_text_ = std::wstring(text);
    Restyle();
    return *this;
}

Textarea& Textarea::Rows(int rows) {
    rows_ = std::max(1, rows);
    RelayoutParent();
    return *this;
}

Textarea& Textarea::MaxRows(int rows) {
    max_rows_ = std::max(0, rows);
    RelayoutParent();
    return *this;
}

Textarea& Textarea::Width(float w) {
    width_ = std::max(80.0f, w);
    RelayoutParent();
    return *this;
}

Textarea& Textarea::Limit(size_t n) {
    limit_ = n;
    MaxLength(n);
    RelayoutParent();
    return *this;
}

// ---- 布局 ----

float Textarea::WantedBoxHeight(float width) const {
    const float inner = std::max(1.0f, width - kPadX * 2.0f);
    const float content = Text().empty() ? kLine : std::max(kLine, ContentSize(inner).h);
    float lines = std::ceil(content / kLine - 0.01f);
    lines = std::max(lines, static_cast<float>(rows_));
    if (max_rows_ > 0) lines = std::min(lines, static_cast<float>(std::max(max_rows_, rows_)));
    return lines * kLine + kPadY * 2.0f + Footer();
}

lg::Size Textarea::Measure(lg::Size available, const lg::Theme&) {
    float w = width_;
    if (available.w > 1.0f && available.w < 1.0e4f) w = std::min(w, available.w);
    laid_h_ = WantedBoxHeight(w);
    if (!height_placed_) {
        height_.Snap(laid_h_);
        height_placed_ = true;
    } else if (std::fabs(height_.x - laid_h_) > 0.25f) {
        Animate();
    }
    // 收缩途中保留弹簧当前高度（OnAnimate 逐拍重新布局）；长高立即让出空间。
    return {w, Band() + std::max(laid_h_, height_.x)};
}

lg::Rect Textarea::Box() const noexcept {
    return {absolute_.x, absolute_.y + Band(), absolute_.w, std::max(kLine, height_.x)};
}

// ---- 动作 ----

bool Textarea::OnKey(uint32_t vk) {
    if (vk == VK_RETURN && CtrlDown()) {
        submit_.Emit();
        return true;
    }
    return TextBox::OnKey(vk);
}

bool Textarea::OnChar(wchar_t ch) {
    if (ch == L'\n' && CtrlDown()) return true;   // Ctrl+Enter 的 LF：已当作提交
    return TextBox::OnChar(ch);
}

bool Textarea::OnAnimate(float dt) {
    const bool base = TextBox::OnAnimate(dt);
    dt = std::min(dt, 0.05f);
    const bool still = MotionScale() <= 0.0f;
    bool moving = false;
    if (still) {
        height_.Snap(laid_h_);
        light_.Snap(holding_ ? 1.0f : 0.0f);
        aim_mix_ = hover_ ? 1.0f : 0.0f;
    } else {
        moving = height_.Step(laid_h_, kGrow, dt) || moving;
        moving = light_.Step(holding_ ? 1.0f : 0.0f, holding_ ? kit::kLight.rise : kit::kLight.fade, dt) || moving;
        const float aim = hover_ ? 1.0f : 0.0f;
        aim_mix_ += (aim - aim_mix_) * std::min(1.0f, dt * 10.0f);
        if (std::fabs(aim_mix_ - aim) < 0.002f) aim_mix_ = aim;
        else moving = true;
    }
    // 收缩时布局高度跟着弹簧一起降（Measure 取较大者），玻璃不盖到下面的控件上。
    if (height_.x > laid_h_ + 0.25f || (shrinking_ && !moving)) RelayoutParent();
    shrinking_ = moving && height_.x > laid_h_ + 0.25f;
    Invalidate();
    return base || moving;
}

void Textarea::OnMouseEnter() {
    TextBox::OnMouseEnter();
    hover_ = true;
    Animate();
}

void Textarea::OnMouseLeave() {
    TextBox::OnMouseLeave();
    hover_ = false;
    Animate();
}

void Textarea::OnMouseDown(lg::Point local, uint32_t buttons) {
    pointer_ = local;
    const lg::Rect b = Box();
    const float lx = local.x - b.w * 0.5f, ly = local.y - (Band() + b.h * 0.5f);
    light_at_ = {std::clamp(lx, -b.w * 0.5f, b.w * 0.5f), std::clamp(ly, -b.h * 0.5f, b.h * 0.5f)};
    holding_ = true;
    Animate();
    TextBox::OnMouseDown(local, buttons);
}

void Textarea::OnMouseMove(lg::Point local, uint32_t buttons) {
    pointer_ = local;
    if (hover_) Animate();
    TextBox::OnMouseMove(local, buttons);
}

void Textarea::OnMouseUp(lg::Point local, uint32_t buttons) {
    holding_ = false;
    Animate();
    TextBox::OnMouseUp(local, buttons);
}

// ---- 绘制 ----

void Textarea::PaintGlass(lg::Painter& painter, const lg::Theme& theme, const lg::Rect& box, bool dark) {
    lg::Material mat = own_material_ ? material_ : HostMaterial(*this);
    if (!mat.tinted) {
        mat.tint = kTint;
        mat.color = {dark ? 0.0f : 1.0f, dark ? 0.0f : 1.0f, dark ? 0.0f : 1.0f, 0.0f};
    }
    mat.saturation = 2.0f;
    mat.inner = 0.25f;
    mat.reflection = 0.25f;
    mat.caustic = 0.25f;
    mat.rim = 0.75f;
    mat.shadow = kShadow;
    if (!mat.tinted) mat.outline = kOutline;

    const float radius = std::min(kRadius, box.h * 0.5f);
    GlassPaint g;
    g.shape = {box, radius};
    g.material = mat;
    g.rest_height = kLensRest;
    g.dark = dark;
    g.surface = PageOf(*this, theme).stage;
    g.alpha = CanInteract() ? 1.0f : 0.4f;
    {
        kit::LayerLook look;
        look.tint = mat.tinted ? mat.tint : kTint;
        look.refraction = mat.refraction;
        look.dispersion = mat.dispersion;
        look.magnify = mat.magnify;
        look.light = mat.light;
        look.shadow = kShadow;
        look.rim = mat.rim;
        look.inner = mat.inner;
        look.reflection = mat.reflection;
        look.caustic = mat.caustic;
        look.swell = false;
        g.has_lens = true;
        g.lens = kit::LayerLens(kLensRest, 0.0f, look);
        g.lens.shadow_opacity = 0.12f * 0.55f * kShadow;
        g.lens.shadow_softness = 34.0f * 0.6f * kShadowSoftness;
        g.lens.shadow_offset = 22.0f * 0.5f * kShadowOffset;
        if (!mat.tinted) {
            g.lens.blur_center = kFrostMip;
            g.lens.blur_edge = kFrostMip;
        }
    }
    {
        const float cx = box.x + box.w * 0.5f, cy = box.y + box.h * 0.5f;
        const float dx = absolute_.x + pointer_.x - cx, dy = absolute_.y + pointer_.y - cy;
        g.light.aim = std::hypot(dx, dy) > 0.5f
                          ? std::round(std::atan2(dy, dx) * (360.0f / 3.14159265f)) * (3.14159265f / 360.0f)
                          : -1.5707963f;
        g.light.aim_mix = aim_mix_;
        const float shine = kit::Saturate(light_.x);
        if (shine > 0.0f) {
            const float side = std::max(box.w, box.h) * 0.5f;
            g.light.light = light_at_;
            g.light.light_radius = std::clamp(kit::kLight.size * 2.0f * side, kit::kLight.size_min, kit::kLight.size_max);
            g.light.light_white = shine * (dark ? kit::kLight.strength_dark : kit::kLight.strength);
        }
    }
    if (!lg::PaintGlass(painter, *this, g)) {
        painter.FillRoundedRect(box, radius, dark ? lg::Color{0.0f, 0.0f, 0.0f, 0.5f} : lg::Color{1.0f, 1.0f, 1.0f, 0.74f});
    }
}

void Textarea::PaintExtras(lg::Painter& painter, const lg::Theme& theme, bool prepare) {
    const PageColors page = PageOf(*this, theme);
    const bool dark = page.dark;
    const lg::Rect b = Box();
    lg::Color ink = dark ? lg::Color{1.0f, 1.0f, 1.0f, 1.0f} : neutral::k900;
    if (!CanInteract()) ink.a *= 0.68f;
    const lg::Color back = page.stage;

    // 占位符（第一行）
    if (Text().empty() && !Composing() && !placeholder_text_.empty()) {
        const lg::Point o{b.x + kPadX, b.y + kPadY + (kLine - placeholder_run_.Size().h) * 0.5f};
        if (prepare) placeholder_run_.Prepare(painter, o, WithAlpha(ink, 0.5f), back);
        else {
            painter.PushClip({b.x + kPadX, b.y, std::max(1.0f, b.w - kPadX * 2.0f), b.h});
            placeholder_run_.Draw(painter, o, WithAlpha(ink, 0.5f), back);
            painter.PopClip();
        }
    }
    // 标签
    if (!label_text_.empty()) {
        const lg::Point o{b.x + 16.0f, b.y - 8.0f - 20.0f + (20.0f - label_run_.Size().h) * 0.5f};
        if (prepare) label_run_.Prepare(painter, o, ink, back);
        else label_run_.Draw(painter, o, ink, back);
    }
    // 计数
    if (limit_ > 0) {
        count_run_.Set(std::to_wstring(Text().size()) + L"/" + std::to_wstring(limit_), type::kCaption, type::kMedium);
        const bool full = Text().size() >= limit_;
        lg::Color c = full ? lg::Color{0.898f, 0.282f, 0.302f, 1.0f} : neutral::k500;
        if (!CanInteract()) c.a *= 0.4f;
        const lg::Point o{b.Right() - kPadX - count_run_.Size().w, b.Bottom() - 6.0f - count_run_.Size().h};
        if (prepare) count_run_.Prepare(painter, o, c, back);
        else count_run_.Draw(painter, o, c, back);
    }
}

void Textarea::Prepare(lg::Painter& painter, const lg::Theme& theme) {
    const bool dark = PageOf(*this, theme).dark;
    if (dark_ != static_cast<int>(dark)) {
        dark_ = dark ? 1 : 0;
        Foreground(dark ? lg::Color{1.0f, 1.0f, 1.0f, 1.0f} : neutral::k900);
        TextBackdrop(dark ? lg::Color{0.16f, 0.16f, 0.18f, 1.0f} : lg::Color{0.97f, 0.97f, 0.98f, 1.0f});
    }
    TextBox::Prepare(painter, theme);
    PaintExtras(painter, theme, true);
}

void Textarea::Draw(lg::Painter& painter, const lg::Theme& theme) {
    const bool dark = PageOf(*this, theme).dark;
    const lg::Rect b = Box();
    PaintGlass(painter, theme, b, dark);
    if (FocusVisible()) DrawFocusRing(painter, b, std::min(kRadius, b.h * 0.5f), -2.0f);
    // 文字只在内边距里（上下各留 kPadY，底部再让出计数行）。
    const float top = b.y + kPadY - 2.0f, bottom = b.Bottom() - kPadY - Footer() + 2.0f;
    painter.PushClip({b.x + kPadX - 2.0f, top, std::max(1.0f, b.w - kPadX * 2.0f + 4.0f), std::max(1.0f, bottom - top)});
    TextBox::Draw(painter, theme);
    painter.PopClip();
    PaintExtras(painter, theme, false);
}

}  // namespace lg
