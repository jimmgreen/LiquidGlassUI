// stepper.cpp —— 玻璃数字步进器：清透胶囊（Button 同款玻璃），数值像里程表一样滚动，到头时胶囊被拉一下。
#include "lg/Stepper.h"
#include "lg/Type.h"
#include "lg/Core.h"
#include <algorithm>
#include <cmath>

namespace lg {

namespace {
constexpr uint32_t kVkEnd = 0x23, kVkHome = 0x24, kVkLeft = 0x25, kVkUp = 0x26, kVkRight = 0x27, kVkDown = 0x28,
                   kVkPrior = 0x21, kVkNext = 0x22;
constexpr float kLabelGap = 16.0f;
constexpr kit::SpringParam kRoll{22.0f, 0.62f};    // 新数滑进来、稍冲过头
constexpr kit::SpringParam kNudge{18.0f, 0.45f};   // 到头时的拉伸回弹
constexpr float kNudgeKick = 150.0f;               // DIP/s
constexpr float kHoldDelay = 0.4f;
constexpr float kRollTravel = 0.75f;               // 滚动行程 = 高 × 0.75

lg::Color WithAlpha(lg::Color c, float a) noexcept {
    c.a *= a;
    return c;
}
}  // namespace

Stepper::Stepper(int value, int minimum, int maximum) {
    min_ = std::min(minimum, maximum);
    max_ = std::max(minimum, maximum);
    value_ = std::clamp(value, min_, max_);
}

Stepper& Stepper::Value(int value) {
    value_ = std::clamp(value, min_, max_);
    roll_.Snap(0.0f);
    Invalidate();
    return *this;
}

Stepper& Stepper::Range(int minimum, int maximum) {
    min_ = std::min(minimum, maximum);
    max_ = std::max(minimum, maximum);
    value_ = std::clamp(value_, min_, max_);
    Invalidate();
    return *this;
}

Stepper& Stepper::Step(int step) {
    step_ = std::max(1, step);
    return *this;
}

Stepper& Stepper::Suffix(std::wstring_view suffix) {
    suffix_ = std::wstring(suffix);
    Invalidate();
    return *this;
}

Stepper& Stepper::Label(std::wstring_view label, std::wstring_view description) {
    label_ = std::wstring(label);
    description_ = std::wstring(description);
    RelayoutParent();
    return *this;
}

Stepper& Stepper::SizeClass(GlassSize size) {
    size_ = size;
    RelayoutParent();
    return *this;
}

Stepper& Stepper::Width(float w) {
    width_ = std::max(0.0f, w);
    RelayoutParent();
    return *this;
}

float Stepper::Height() const noexcept {
    return size_ == GlassSize::Small ? 28.0f : (size_ == GlassSize::Large || size_ == GlassSize::XLarge ? 44.0f : 36.0f);
}

float Stepper::CapsuleWidth() const noexcept {
    if (width_ > 0.0f) return std::max(width_, Height() * 2.6f);
    return size_ == GlassSize::Small ? 104.0f : (size_ == GlassSize::Large || size_ == GlassSize::XLarge ? 152.0f : 128.0f);
}

lg::Size Stepper::Measure(lg::Size, const lg::Theme&) {
    const float h = Height(), w = CapsuleWidth();
    const float m = std::ceil(h * 0.14f);   // 膨胀 + 拉伸的余量
    float lw = 0.0f, lh = 0.0f;
    if (!label_.empty()) {
        label_block_.Set(label_, description_, 20.0f);
        lw = label_block_.Size().w + kLabelGap;
        lh = label_block_.Size().h;
    }
    return {lw + w + m * 2.0f, std::max(lh, h + m * 2.0f)};
}

lg::Rect Stepper::Capsule() const {
    const float h = Height(), w = CapsuleWidth();
    const float m = std::ceil(h * 0.14f);
    const float lw = label_.empty() ? 0.0f : label_block_.Size().w + kLabelGap;
    return {absolute_.x + lw + m, absolute_.y + (absolute_.h - h) * 0.5f, w, h};
}

int Stepper::SideAt(lg::Point local) const {
    const lg::Rect r = Capsule();
    const float x = absolute_.x + local.x, y = absolute_.y + local.y;
    if (y < r.y - 4.0f || y > r.Bottom() + 4.0f || x < r.x - 4.0f || x > r.Right() + 4.0f) return 0;
    if (x < r.x + r.h * 1.15f) return -1;
    if (x > r.Right() - r.h * 1.15f) return 1;
    return 0;
}

bool Stepper::Bump(int dir, int steps) {
    const long long target = static_cast<long long>(value_) + static_cast<long long>(dir) * step_ * std::max(1, steps);
    const int nv = static_cast<int>(std::clamp<long long>(target, min_, max_));
    if (nv == value_) {
        // 到头了：胶囊朝那一侧被拉一下再弹回，数值不动。
        if (MotionScale() > 0.0f) nudge_.v += static_cast<float>(dir) * kNudgeKick;
        Animate();
        return false;
    }
    old_text_ = std::to_wstring(value_) + suffix_;
    roll_dir_ = nv > value_ ? 1 : -1;
    value_ = nv;
    if (MotionScale() > 0.0f) roll_.Snap(1.0f);
    else roll_.Snap(0.0f);
    Animate();
    Invalidate();
    if (change_) change_(value_);
    return true;
}

void Stepper::PaintContent(lg::Painter& painter, const lg::Theme& theme, bool prepare) {
    const lg::Rect r = Capsule();
    const float h = r.h;
    const float alpha = Enabled() ? 1.0f : 0.4f;
    const lg::Color ink = GlassInk(theme);
    const lg::Color back = Surface(theme);
    if (!label_.empty()) {
        lg::Color li = IsDarkTheme(theme) ? lg::Color{1, 1, 1, 1} : neutral::k900;
        lg::Color mu = neutral::k500;
        li.a *= alpha;
        mu.a *= alpha;
        const float top = absolute_.y + (absolute_.h - label_block_.Size().h) * 0.5f;
        label_block_.Paint(painter, absolute_.x, top, li, mu, back, prepare);
    }
    const float font = h >= 44.0f ? type::kSubtitle : (h <= 28.0f ? type::kCaption : type::kBody);
    now_run_.Set(std::to_wstring(value_) + suffix_, font, 600);
    const lg::Rect mid{r.x + h, r.y, std::max(1.0f, r.w - h * 2.0f), h};
    // 里程表：新数从 roll_dir 那一侧滑进来（+ 从下面），旧数朝另一侧滑走。
    const float t = roll_.x;
    const float travel = h * kRollTravel;
    const float dir = static_cast<float>(roll_dir_);
    const lg::Point base = now_run_.CenterIn(mid);
    const lg::Point at_new{base.x, base.y + dir * t * travel};
    const float a_new = 1.0f - 0.6f * std::clamp(t, 0.0f, 1.0f);
    const bool show_old = t > 0.01f && !old_text_.empty();
    lg::Point at_old{};
    if (show_old) {
        old_run_.Set(old_text_, font, 600);
        const lg::Point ob = old_run_.CenterIn(mid);
        at_old = {ob.x, ob.y + dir * (t - 1.0f) * travel};
    }
    if (prepare) {
        now_run_.Prepare(painter, at_new, WithAlpha(ink, a_new * alpha), back);
        if (show_old) old_run_.Prepare(painter, at_old, WithAlpha(ink, std::clamp(t, 0.0f, 1.0f) * alpha), back);
        return;
    }
    painter.PushClip(mid);
    now_run_.Draw(painter, at_new, WithAlpha(ink, a_new * alpha), back);
    if (show_old) old_run_.Draw(painter, at_old, WithAlpha(ink, std::clamp(t, 0.0f, 1.0f) * alpha), back);
    painter.PopClip();
    // − 与 +：到头的一侧变淡。
    const float is = std::round(h * 0.44f);
    const float a_minus = (value_ > min_ ? 1.0f : 0.3f) * alpha, a_plus = (value_ < max_ ? 1.0f : 0.3f) * alpha;
    DrawIcon(painter, lg::Icon::Minus, {r.x + (h - is) * 0.5f + 2.0f, r.y + (h - is) * 0.5f, is, is}, WithAlpha(ink, a_minus));
    DrawIcon(painter, lg::Icon::Plus, {r.Right() - h + (h - is) * 0.5f - 2.0f, r.y + (h - is) * 0.5f, is, is},
             WithAlpha(ink, a_plus));
}

void Stepper::Prepare(lg::Painter& painter, const lg::Theme& theme) { PaintContent(painter, theme, true); }

void Stepper::Draw(lg::Painter& painter, const lg::Theme& theme) {
    const bool dark = IsDarkTheme(theme);
    const lg::Rect r = Capsule();
    // 到头的拉伸：朝那一侧伸长 |n|、竖向略收（体积不变）。
    const float n = nudge_.x;
    const float stretch = std::fabs(n);
    const float hk = 1.0f - std::min(0.12f, stretch / std::max(r.w, 1.0f) * 0.6f);
    const lg::Rect g_r{r.x + std::min(0.0f, n), r.y + r.h * (1.0f - hk) * 0.5f, r.w + stretch, r.h * hk};
    GlassPaint g;
    g.shape = {g_r, g_r.h * 0.5f};
    g.material = ResolveMaterial();
    g.rest_height = r.h;
    g.press = press_.x;
    g.dark = dark;
    g.surface = Surface(theme);
    g.alpha = Enabled() ? 1.0f : 0.4f;
    g.smooth_k = kit::CohesionSoftness(r.h);
    FillLight(g, g_r, dark);
    PaintGlass(painter, *this, g);
    PaintContent(painter, theme, false);
    if (FocusVisible()) DrawFocusRing(painter, r, r.h * 0.5f, 2.0f, true);
}

lg::CursorShape Stepper::CursorAt(lg::Point local) const {
    const int s = SideAt(local);
    if (s == 0 || !Enabled()) return lg::CursorShape::Arrow;
    return (s < 0 ? value_ > min_ : value_ < max_) ? lg::CursorShape::Hand : lg::CursorShape::Arrow;
}

void Stepper::OnMouseDown(lg::Point local, uint32_t) {
    if (!Enabled()) return;
    pointer_ = local;
    const int side = SideAt(local);
    if (side == 0) return;
    held_ = side;
    hold_t_ = repeat_t_ = 0.0f;
    repeats_ = 0;
    BeginPress(local, Capsule(), true);
    Bump(side, 1);
}

void Stepper::OnMouseUp(lg::Point, uint32_t) {
    held_ = 0;
    if (pressed_) EndPress();
}

void Stepper::OnMouseMove(lg::Point local, uint32_t buttons) {
    GlassOf::OnMouseMove(local, buttons);
    if (pressed_) Animate();
}

void Stepper::OnMouseLeave() {
    GlassOf::OnMouseLeave();
    held_ = 0;
    if (pressed_) EndPress();
}

bool Stepper::OnKey(uint32_t vk) {
    if (!Enabled()) return false;
    switch (vk) {
    case kVkUp:
    case kVkRight: Bump(1, 1); return true;
    case kVkDown:
    case kVkLeft: Bump(-1, 1); return true;
    case kVkPrior: Bump(1, 10); return true;
    case kVkNext: Bump(-1, 10); return true;
    case kVkHome: Bump(-1, value_ > min_ ? (value_ - min_ + step_ - 1) / step_ : 1); return true;
    case kVkEnd: Bump(1, value_ < max_ ? (max_ - value_ + step_ - 1) / step_ : 1); return true;
    default: return false;
    }
}

bool Stepper::TickMotion(float dt) {
    bool moving = GlassOf::TickMotion(dt);
    if (MotionScale() <= 0.0f) {
        roll_.Snap(0.0f);
        nudge_.Snap(0.0f);
    } else {
        moving = roll_.Step(0.0f, kRoll, dt) || moving;
        moving = nudge_.Step(0.0f, kNudge, dt) || moving;
    }
    // 按住：0.4 s 后连续步进，间隔从 0.11 s 每步缩 10%，最快 0.045 s；到头就停。
    if (held_ != 0 && pressed_) {
        hold_t_ += dt;
        if (hold_t_ >= kHoldDelay) {
            repeat_t_ += dt;
            const float interval = std::max(0.045f, 0.11f * std::pow(0.9f, static_cast<float>(repeats_)));
            if (repeat_t_ >= interval) {
                repeat_t_ -= interval;
                ++repeats_;
                if (!Bump(held_, 1)) held_ = 0;
            }
        }
        moving = true;
    }
    return moving;
}

}  // namespace lg
