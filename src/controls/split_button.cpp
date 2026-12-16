// split_button.cpp —— 分裂按钮：主钮胶囊 + 下拉圆珠，smooth-min 融成一滴被捏住的水；菜单走 Host::HostPopupMenu。
#include "lg/SplitButton.h"
#include "lg/Type.h"
#include "lg/GlassPaint.h"
#include "lg/Material.h"
#include <algorithm>
#include <cmath>

namespace lg {

namespace {
constexpr uint32_t kVkEnter = 0x0D, kVkSpace = 0x20, kVkDown = 0x28, kVkF4 = 0x73;
constexpr float kNeck = 3.0f;                         // 两半之间的缝（融合后成颈）
constexpr kit::SpringParam kFlip{15.0f, 0.62f};       // 箭头翻转略过冲
constexpr kit::SpringParam kSink{18.0f, 0.7f};

lg::Color Fade(lg::Color c, float a) noexcept {
    c.a *= a;
    return c;
}
}  // namespace

SplitButton::SplitButton(std::wstring_view label, lg::Icon icon)
    : label_(label), icon_(icon), base_label_(label), base_icon_(icon) {}

SplitButton& SplitButton::Label(std::wstring_view label) {
    label_ = std::wstring(label);
    base_label_ = label_;
    current_ = -1;
    RelayoutParent();
    return *this;
}

SplitButton& SplitButton::Icon(lg::Icon icon) {
    icon_ = icon;
    base_icon_ = icon;
    RelayoutParent();
    return *this;
}

int SplitButton::AddItem(std::wstring_view label, std::function<void()> fn, lg::Icon icon) {
    items_.push_back({std::wstring(label), icon, std::move(fn)});
    return static_cast<int>(items_.size()) - 1;
}

SplitButton& SplitButton::Remember(bool remember) {
    remember_ = remember;
    if (!remember_ && current_ >= 0) {
        current_ = -1;
        label_ = base_label_;
        icon_ = base_icon_;
        RelayoutParent();
    }
    return *this;
}

SplitButton& SplitButton::Accent(bool accent) {
    accent_ = accent;
    Invalidate();
    return *this;
}

SplitButton& SplitButton::Large(bool large) {
    large_ = large;
    RelayoutParent();
    return *this;
}

SplitButton& SplitButton::AccentColor(lg::Color color) {
    if (color.r == accent_color_.r && color.g == accent_color_.g && color.b == accent_color_.b &&
        color.a == accent_color_.a)
        return *this;
    accent_color_ = color;
    Invalidate();
    return *this;
}

SplitButton& SplitButton::Height(float height) {
    const float h = height > 0.0f ? std::clamp(height, 24.0f, 44.0f) : 0.0f;
    if (h == height_) return *this;
    height_ = h;
    RelayoutParent();
    return *this;
}

lg::Color SplitButton::AccentTone() const noexcept {
    if (accent_color_.a <= 0.0f) return tokens::kAccent;
    return {accent_color_.r, accent_color_.g, accent_color_.b, 1.0f};
}

std::wstring SplitButton::AutomationName() const {
    return accessible_name_.empty() ? label_ : accessible_name_;
}

// ---- 动作 ----
void SplitButton::Invoke() {
    if (!Enabled()) return;
    if (current_ >= 0 && current_ < ItemCount()) {
        const int i = current_;
        if (items_[static_cast<size_t>(i)].fn) items_[static_cast<size_t>(i)].fn();
        if (pick_) pick_(i);
        return;
    }
    if (click_) click_();
}

void SplitButton::Pick(int index) {
    if (index < 0 || index >= ItemCount() || items_[static_cast<size_t>(index)].label.empty()) return;
    if (remember_ && current_ != index) {
        current_ = index;
        label_ = items_[static_cast<size_t>(index)].label;
        if (items_[static_cast<size_t>(index)].icon != lg::Icon::None) icon_ = items_[static_cast<size_t>(index)].icon;
        RelayoutParent();
        NotifyAutomation(rt::AutomationChange::Name);
    }
    if (items_[static_cast<size_t>(index)].fn) items_[static_cast<size_t>(index)].fn();
    if (pick_) pick_(index);
}

void SplitButton::OpenMenu() {
    if (!host_ || items_.empty() || menu_open_) return;
    std::vector<rt::PopupMenuItem> menu;
    for (int i = 0; i < ItemCount(); ++i) {
        rt::PopupMenuItem m;
        m.id = items_[static_cast<size_t>(i)].label.empty() ? 0 : i + 1;
        m.label = items_[static_cast<size_t>(i)].label;
        m.checked = remember_ && i == current_;
        menu.push_back(std::move(m));
    }
    menu_open_ = true;
    Animate();
    const int picked = host_->HostPopupMenu(menu, {absolute_.x + 2.0f, absolute_.y + H() + 6.0f}, menu_tone_);
    menu_open_ = false;
    hot_ = down_ = -1;
    if (pressed_) EndPress();
    Animate();
    if (picked > 0) Pick(picked - 1);
}

// ---- 布局 ----
lg::Size SplitButton::Measure(lg::Size available, const lg::Theme&) {
    run_.Set(label_, TextSize(), type::kMedium);
    const float icon = icon_ != lg::Icon::None ? (large_ ? 20.0f : 18.0f) + 8.0f : 0.0f;
    float main_w = std::ceil((large_ ? 18.0f : 16.0f) * 2.0f + icon + run_.Size().w);
    main_w = std::max(main_w, H() * 1.6f);
    float w = main_w + kNeck + H();
    natural_ = w;
    if (rt::Bounded(available.w) && available.w > 0.0f) w = std::min(w, available.w);
    return {w, H()};
}

void SplitButton::Lay() {
    const float h = H();
    const float w = std::max(natural_ > 0.0f ? std::min(absolute_.w, natural_) : absolute_.w, h * 2.0f + kNeck);
    main_ = {0.0f, 0.0f, w - h - kNeck, h};
    drop_ = {w - h, 0.0f, h, h};
}

void SplitButton::Arrange(const lg::Rect& absolute) {
    lg::Control::Arrange(absolute);
    Lay();
}

int SplitButton::HalfAt(lg::Point local) const {
    if (local.y < -2.0f || local.y > H() + 2.0f || local.x < 0.0f || local.x > drop_.Right()) return -1;
    return local.x >= drop_.x - kNeck * 0.5f ? 1 : 0;
}

lg::Rect SplitButton::HalfRect(int half) const {
    const lg::Rect& b = half == 0 ? main_ : drop_;
    const float h = H();
    const float grow = h * kit::kHoverGrow;
    const float sink = std::clamp(sink_[half].x, -0.15f, 1.15f);
    float hw = b.w * 0.5f + grow * hx_[half].x;
    float hh = b.h * 0.5f + grow * hy_[half].x;
    // 下沉：高度收 6%、宽度收 3%（像手指按进水面）
    hw *= 1.0f - 0.03f * sink;
    hh *= 1.0f - 0.06f * sink;
    // 被另一半牵动：主钮鼓起时下拉珠往外让一点，反之亦然（颈部的张力）。
    float cx = absolute_.x + b.x + b.w * 0.5f;
    const int other = 1 - half;
    const float push = grow * 0.5f * hx_[other].x;
    cx += half == 0 ? -push : push;
    return CenterRect(cx, absolute_.y + b.y + b.h * 0.5f, hw, hh);
}

lg::Color SplitButton::Ink(const lg::Theme& theme) const {
    lg::Color c = accent_ && Enabled() ? lg::Color{1.0f, 1.0f, 1.0f, 1.0f} : GlassInk(theme);
    if (!Enabled()) c.a *= 0.52f;
    return c;
}

lg::Point SplitButton::TextAt() const {
    const float pad = large_ ? 18.0f : 16.0f;
    const float icon = icon_ != lg::Icon::None ? (large_ ? 20.0f : 18.0f) + 8.0f : 0.0f;
    const float content = icon + run_.Size().w;
    const float x0 = absolute_.x + main_.x + std::max(pad, (main_.w - content) * 0.5f);
    return {std::round(x0 + icon), std::round(absolute_.y + (H() - run_.Size().h) * 0.5f)};
}

// ---- 指针 / 键盘 ----
void SplitButton::OnMouseDown(lg::Point local, uint32_t) {
    if (!Enabled()) return;
    pointer_ = local;
    down_ = HalfAt(local);
    if (down_ < 0) return;
    Lay();
    const lg::Rect b = down_ == 0 ? main_ : drop_;
    BeginPress(local, {absolute_.x + b.x, absolute_.y + b.y, b.w, b.h}, true);
    Animate();
    if (down_ == 1) OpenMenu();   // 下拉在按下时就打开（与系统分裂按钮一致）
}

void SplitButton::OnMouseUp(lg::Point local, uint32_t) {
    const int was = down_;
    down_ = -1;
    if (pressed_) EndPress();
    Animate();
    if (was == 0 && HalfAt(local) == 0) Invoke();
}

void SplitButton::OnMouseMove(lg::Point local, uint32_t buttons) {
    GlassOf::OnMouseMove(local, buttons);
    const int h = HalfAt(local);
    if (h != hot_) {
        hot_ = h;
        Animate();
    }
}

void SplitButton::OnMouseLeave() {
    GlassOf::OnMouseLeave();
    hot_ = -1;
    if (!menu_open_) down_ = -1;
    Animate();
}

bool SplitButton::OnKey(uint32_t vk) {
    if (!Enabled()) return false;
    if (vk == kVkEnter || vk == kVkSpace) {
        Lay();
        Flash({0.0f, 0.0f}, {absolute_.x + main_.x, absolute_.y, main_.w, main_.h}, false);
        Invoke();
        return true;
    }
    if (vk == kVkDown || vk == kVkF4) {
        OpenMenu();
        return true;
    }
    return false;
}

bool SplitButton::TickMotion(float dt) {
    bool moving = GlassOf::TickMotion(dt);
    const bool still = MotionScale() <= 0.0f;
    for (int i = 0; i < 2; ++i) {
        const float hover = (hot_ == i && down_ < 0) || (i == 1 && menu_open_) ? 1.0f : 0.0f;
        const float sink = (down_ == i && hot_ == i) ? 1.0f : 0.0f;
        if (still) {
            hx_[i].Snap(hover);
            hy_[i].Snap(hover);
            sink_[i].Snap(sink);
            continue;
        }
        moving = hx_[i].Step(hover, kit::kHoverX, dt) || moving;
        moving = hy_[i].Step(hover, kit::kHoverY, dt) || moving;
        moving = sink_[i].Step(sink, kSink, dt) || moving;
    }
    const float open = menu_open_ ? 1.0f : 0.0f;
    if (still) {
        flip_.Snap(open);
        lit_.Snap(open);
    } else {
        moving = flip_.Step(open, kFlip, dt) || moving;
        moving = lit_.Step(open, kit::kPress, dt) || moving;
    }
    return moving;
}

// ---- 绘制 ----
void SplitButton::Prepare(lg::Painter& painter, const lg::Theme& theme) {
    Lay();
    if (label_.empty()) return;
    run_.Set(label_, TextSize(), type::kMedium);
    run_.Prepare(painter, TextAt(), Ink(theme), Surface(theme));
}

void SplitButton::Draw(lg::Painter& painter, const lg::Theme& theme) {
    Lay();
    const bool dark = IsDarkTheme(theme);
    menu_tone_ = dark ? 2 : 1;   // 菜单跟页面明暗
    const float alpha = Enabled() ? 1.0f : 0.4f;
    const lg::Rect r[2] = {HalfRect(0), HalfRect(1)};
    lg::Material m = ResolveMaterial();
    // 禁用的强调色钮：清透玻璃压在 40% 的强调色上（变淡），不再是满色的染色玻璃。
    if (accent_ && Enabled()) {
        m.tinted = true;
        m.color = AccentTone();
    }
    // 两半互为邻居：smooth-min 半径取缝的 3 倍左右，颈部收细但不断。
    for (int i = 0; i < 2; ++i) {
        if (accent_) painter.FillRoundedRect(r[i], r[i].h * 0.5f, Fade(AccentTone(), alpha));
        const GlassShape nb{r[1 - i], r[1 - i].h * 0.5f};
        GlassPaint g;
        g.shape = {r[i], r[i].h * 0.5f};
        g.material = m;
        g.rest_height = H();
        g.press = down_ == i ? press_.x : 0.0f;
        g.dark = dark;
        g.surface = Surface(theme);
        g.alpha = alpha;
        g.neighbors = &nb;
        g.neighbor_count = 1;
        g.smooth_k = kNeck * 3.2f;
        if (down_ == i || (i == 1 && lit_.x > 0.01f)) FillLight(g, r[i], dark);
        if (!PaintGlass(painter, *this, g)) {
            painter.FillRoundedRect(r[i], r[i].h * 0.5f, dark ? lg::Color{1, 1, 1, 0.1f * alpha} : lg::Color{1, 1, 1, 0.6f * alpha});
        }
    }
    // 菜单打开时下拉珠里留一层淡淡的亮（不是边框，是玻璃自己透出来的光）。
    if (lit_.x > 0.01f) {
        const lg::Color glow = accent_ ? lg::Color{1, 1, 1, 0.16f} : (dark ? lg::Color{1, 1, 1, 0.07f} : lg::Color{1, 1, 1, 0.35f});
        painter.FillRoundedRect(r[1], r[1].h * 0.5f, Fade(glow, kit::Saturate(lit_.x) * alpha));
    }

    // 内容（在全部玻璃之后：融合的玻璃会盖住邻近内容）
    const lg::Color ink = Ink(theme);
    if (icon_ != lg::Icon::None) {
        const float s = large_ ? 20.0f : 18.0f;
        const lg::Point t = TextAt();
        const float x = label_.empty() ? absolute_.x + main_.x + (main_.w - s) * 0.5f : t.x - s - 8.0f;
        DrawIcon(painter, icon_, {std::round(x), std::round(absolute_.y + (H() - s) * 0.5f), s, s}, ink);
    }
    if (!label_.empty()) run_.Draw(painter, TextAt(), ink, Surface(theme));
    {
        const float s = large_ ? 18.0f : 16.0f;
        const lg::Point c{r[1].x + r[1].w * 0.5f, absolute_.y + H() * 0.5f};
        painter.PushRotate(c, 180.0f * flip_.x);
        DrawIcon(painter, lg::Icon::KitChevronDown, CenterRect(c.x, c.y + 0.5f, s * 0.5f, s * 0.5f), Fade(ink, 0.9f));
        painter.PopTransform();
    }
    if (FocusVisible()) {
        const lg::Rect all{absolute_.x, absolute_.y, drop_.Right(), H()};
        DrawFocusRing(painter, all, H() * 0.5f, 2.0f, true);
    }
}

}  // namespace lg
