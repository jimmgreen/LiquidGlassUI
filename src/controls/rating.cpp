// rating.cpp —— 评分：一排珠位，水位经过时凝出琥珀色实色玻璃珠（回弹），相邻满珠融出细颈，像一串连着的水珠。
#include "lg/Rating.h"
#include "lg/Type.h"
#include "lg/Core.h"
#include "crest.h"
#include <algorithm>
#include <cmath>
#include <cwchar>

namespace lg {

namespace {
constexpr uint32_t kVkEnd = 0x23, kVkHome = 0x24, kVkLeft = 0x25, kVkUp = 0x26, kVkRight = 0x27, kVkDown = 0x28;
constexpr kit::SpringParam kLevel{13.0f, 0.66f};
constexpr kit::SpringParam kLevelPreview{20.0f, 0.74f};   // 悬停预览：水位跟手更紧（提交 / 键盘仍走 kLevel）
constexpr kit::SpringParam kCondense{16.0f, 0.5f};
constexpr lg::Color kAmber = lg::Color::Hex(0xF5A524);
constexpr float kCrestTime = 1.0f;    // 满分波一遍（s）
constexpr float kCrestLen = 2.6f;     // 色带长（珠）
constexpr float kPop = 5.5f;          // 波前经过时给珠的凝出弹簧一脚（速度，1/s）

lg::Color Fade(lg::Color c, float a) noexcept {
    c.a *= a;
    return c;
}
}  // namespace

Rating::Rating(float value, int count) {
    count_ = std::clamp(count, 1, 12);
    value_ = std::clamp(value, 0.0f, static_cast<float>(count_));
    beads_.resize(static_cast<size_t>(count_));
}

Rating& Rating::Value(float value) {
    value = std::clamp(value, 0.0f, static_cast<float>(count_));
    if (value != value_) {
        value_ = value;
        Animate();
        Invalidate();
    }
    return *this;
}
Rating& Rating::Count(int count) {
    count_ = std::clamp(count, 1, 12);
    beads_.resize(static_cast<size_t>(count_));
    value_ = std::min(value_, static_cast<float>(count_));
    placed_ = false;
    RelayoutParent();
    return *this;
}
Rating& Rating::SizeClass(GlassSize size) {
    size_ = size;
    RelayoutParent();
    return *this;
}
Rating& Rating::AccentColor(lg::Color color) {
    accent_ = color;
    Invalidate();
    return *this;
}
Rating& Rating::ReadOnly(bool read_only) {
    read_only_ = read_only;
    preview_ = -1.0f;
    Invalidate();
    return *this;
}
Rating& Rating::AllowHalf(bool half) {
    half_ = half;
    return *this;
}
Rating& Rating::AllowClear(bool clear) {
    clear_ = clear;
    return *this;
}

std::wstring Rating::AutomationName() const {
    if (!accessible_name_.empty()) return accessible_name_;
    wchar_t buf[48];
    std::swprintf(buf, 48, L"%g of %d", static_cast<double>(value_), count_);
    return buf;
}

float Rating::Bead() const noexcept {
    return size_ == GlassSize::Small ? 22.0f : (size_ == GlassSize::Large || size_ == GlassSize::XLarge ? 36.0f : 28.0f);
}

lg::Size Rating::Measure(lg::Size, const lg::Theme&) {
    const float b = Bead(), m = Margin();
    return {count_ * b + (count_ - 1) * Gap() + m * 2.0f, b + m * 2.0f};
}

float Rating::ValueAt(lg::Point local) const {
    const float b = Bead(), step = b + Gap();
    const float x = local.x - Margin();
    const int idx = std::clamp(static_cast<int>(std::floor(x / step)), 0, count_ - 1);
    const float frac = (x - idx * step) / b;
    const float v = half_ && frac < 0.5f ? idx + 0.5f : idx + 1.0f;
    return std::clamp(v, half_ ? 0.5f : 1.0f, static_cast<float>(count_));
}

void Rating::Commit(float value) {
    const float step = half_ ? 0.5f : 1.0f;
    value = std::clamp(std::round(value / step) * step, 0.0f, static_cast<float>(count_));
    if (value == value_) return;
    const float was = value_;
    value_ = value;
    const float full = static_cast<float>(count_);
    if (value_ >= full && was < full && wave_on_ && count_ > 1 && MotionScale() > 0.0f) {
        crest_ = 0.0f;
        popped_ = 0;
    } else if (value_ < full) {
        crest_ = -1.0f;
    }
    Animate();
    Invalidate();
    NotifyAutomation(rt::AutomationChange::Range);
    if (change_) change_(value_);
}

Rating& Rating::CompleteWave(bool on) {
    wave_on_ = on;
    if (!on) crest_ = -1.0f;
    Invalidate();
    return *this;
}

float Rating::CrestFront() const noexcept {
    // 从第一颗左边一点起步，冲过最后一颗、整条色带都离开后结束。
    return -0.8f + (static_cast<float>(count_) - 1.0f + 0.8f + kCrestLen) * crest::EaseInOut(crest_);
}

void Rating::Draw(lg::Painter& painter, const lg::Theme& theme) {
    const bool dark = IsDarkTheme(theme);
    const float alpha = Enabled() ? 1.0f : 0.4f;
    const float b = Bead(), m = Margin(), step = b + Gap();
    const lg::Color accent = accent_.a > 0.0f ? accent_ : kAmber;
    if (!placed_) {
        level_.Snap(Shown());
        for (int i = 0; i < count_; ++i) beads_[static_cast<size_t>(i)].Snap(std::clamp(Shown() - i, 0.0f, 1.0f));
        placed_ = true;
    }
    const float cy = absolute_.y + m + b * 0.5f;
    auto cx = [&](int i) { return absolute_.x + m + i * step + b * 0.5f; };

    // 空位：淡凹坑 + 细线星。
    const lg::Color well = dark ? lg::Color{1, 1, 1, 0.08f} : lg::Color{0, 0, 0, 0.05f};
    const lg::Color line = dark ? lg::Color{1, 1, 1, 0.42f} : lg::Color{0, 0, 0, 0.32f};
    const float star = b * 0.56f;
    for (int i = 0; i < count_; ++i) {
        const float s = beads_[static_cast<size_t>(i)].x;
        if (s >= 0.98f) continue;
        painter.FillRoundedRect(CenterRect(cx(i), cy, b * 0.5f, b * 0.5f), b * 0.5f, Fade(well, alpha));
        DrawIcon(painter, lg::Icon::Star, CenterRect(cx(i), cy, star * 0.5f, star * 0.5f), Fade(line, alpha), 1.6f);
    }

    // 满珠与正在凝出的珠：实色底 + 实色玻璃，相邻满珠融出细颈。
    const int pressed_at = down_value_ > 0.0f ? static_cast<int>(std::ceil(down_value_)) - 1 : -1;
    lg::Rect rects[12];
    float amount[12];
    for (int i = 0; i < count_; ++i) {
        const float s = std::clamp(beads_[static_cast<size_t>(i)].x, 0.0f, 1.18f);
        amount[i] = s;
        const float swell = i == pressed_at ? 1.0f + 0.08f * std::clamp(press_.x, 0.0f, 1.0f) : 1.0f;
        const float r = b * 0.5f * (0.35f + 0.65f * s) * swell;
        rects[i] = CenterRect(cx(i), cy, r, r);
    }
    lg::Material mat = ResolveMaterial();
    mat.tinted = true;
    const crest::Palette pal = crest::From(accent);
    const float front = crest_ >= 0.0f ? CrestFront() : 0.0f;
    for (int i = 0; i < count_; ++i) {
        const float s = amount[i];
        if (s <= 0.02f) continue;
        const float a = alpha * kit::Smooth(0.0f, 0.3f, s);
        const lg::Rect& r = rects[i];
        // 满分波：珠的颜色按它在色带上的位置取（pale 领头 → 琥珀 → deep 拖尾，带外就是琥珀本色）
        lg::Color tone = accent;
        if (crest_ >= 0.0f) {
            tone = crest::BeadTone(accent, pal, (front - static_cast<float>(i)) / kCrestLen);
        }
        mat.color = tone;
        painter.FillRoundedRect(r, r.h * 0.5f, Fade(tone, a));
        GlassShape nb[2];
        int n = 0;
        for (int j : {i - 1, i + 1}) {
            if (j >= 0 && j < count_ && amount[j] > 0.6f && s > 0.6f) nb[n++] = {rects[j], rects[j].h * 0.5f};
        }
        GlassPaint g;
        g.shape = {r, r.h * 0.5f};
        g.material = mat;
        g.rest_height = b;
        g.press = i == pressed_at ? press_.x : 0.0f;
        g.dark = dark;
        g.surface = Surface(theme);
        g.alpha = a;
        if (n > 0) {
            g.neighbors = nb;
            g.neighbor_count = n;
            // 融合半径要明显大于间距，相邻满珠之间才真的拉出一道细颈（Gap × 1.3 时颈细到看不见）
            g.smooth_k = Gap() * 2.4f;
        }
        if (i == pressed_at) FillLight(g, r, dark);
        PaintGlass(painter, *this, g);
    }
    // 星最后画：融合的玻璃会盖住邻居的位置，星画在所有玻璃之上才不会被后一颗吞掉。
    for (int i = 0; i < count_; ++i) {
        const float s = amount[i];
        if (s <= 0.02f) continue;
        const float a = alpha * kit::Smooth(0.0f, 0.3f, s);
        const lg::Rect& r = rects[i];
        const float st = star * (0.35f + 0.65f * std::min(1.0f, s));
        DrawIcon(painter, lg::Icon::Star, CenterRect(r.x + r.w * 0.5f, cy, st * 0.5f, st * 0.5f), Fade({1, 1, 1, 1}, a), 1.4f, true);
    }
    if (FocusVisible()) {
        const lg::Rect all{absolute_.x + m, absolute_.y + m, count_ * b + (count_ - 1) * Gap(), b};
        DrawFocusRing(painter, all, b * 0.5f, 3.0f);
    }
}

void Rating::OnMouseDown(lg::Point local, uint32_t) {
    if (!Enabled() || read_only_) return;
    pointer_ = local;
    down_value_ = ValueAt(local);
    const int i = static_cast<int>(std::ceil(down_value_)) - 1;
    const float b = Bead();
    const float x = absolute_.x + Margin() + i * (b + Gap());
    BeginPress(local, {x, absolute_.y + Margin(), b, b}, false);
}

void Rating::OnMouseUp(lg::Point local, uint32_t) {
    if (pressed_) EndPress();
    const float was = down_value_;
    down_value_ = -1.0f;
    if (was < 0.0f || read_only_) return;
    const float v = ValueAt(local);
    if (v != was) return;
    const bool clearing = clear_ && v == value_;
    Commit(clearing ? 0.0f : v);
    // 清零后指针还停在原处：先不预览，等指针移到别的格子。
    hold_ = clearing ? v : -1.0f;
    preview_ = clearing ? -1.0f : v;
    Animate();
}

void Rating::OnMouseMove(lg::Point local, uint32_t buttons) {
    GlassOf::OnMouseMove(local, buttons);
    if (read_only_ || !Enabled()) return;
    const float v = ValueAt(local);
    if (hold_ >= 0.0f) {
        if (v == hold_) return;
        hold_ = -1.0f;
    }
    if (v != preview_) {
        preview_ = v;
        Animate();
        Invalidate();
    }
}

void Rating::OnMouseLeave() {
    GlassOf::OnMouseLeave();
    preview_ = -1.0f;
    hold_ = -1.0f;
    down_value_ = -1.0f;
    if (pressed_) EndPress();
    Animate();
    Invalidate();
}

bool Rating::OnKey(uint32_t vk) {
    if (!Enabled() || read_only_) return false;
    const float step = half_ ? 0.5f : 1.0f;
    switch (vk) {
    case kVkLeft: case kVkDown: Commit(value_ - step); return true;
    case kVkRight: case kVkUp: Commit(value_ + step); return true;
    case kVkHome: Commit(0.0f); return true;
    case kVkEnd: Commit(static_cast<float>(count_)); return true;
    default: return false;
    }
}

bool Rating::AutomationSetRange(double value) {
    Commit(static_cast<float>(value));
    return true;
}

bool Rating::TickMotion(float dt) {
    bool moving = GlassOf::TickMotion(dt);
    const float target = Shown();
    if (MotionScale() <= 0.0f) {
        crest_ = -1.0f;
        level_.Snap(target);
        for (int i = 0; i < count_; ++i) beads_[static_cast<size_t>(i)].Snap(std::clamp(target - i, 0.0f, 1.0f));
        return moving;
    }
    moving = level_.Step(target, preview_ >= 0.0f ? kLevelPreview : kLevel, dt) || moving;
    if (crest_ >= 0.0f) {
        crest_ += dt / kCrestTime;
        const float front = crest_ >= 1.0f ? 1e9f : CrestFront();
        while (popped_ < count_ && front >= static_cast<float>(popped_)) {
            beads_[static_cast<size_t>(popped_)].v += kPop;   // 被波前经过：再鼓一下（欠阻尼回落）
            ++popped_;
        }
        if (crest_ >= 1.0f) crest_ = -1.0f;
        Invalidate();
        moving = true;
    }
    for (int i = 0; i < count_; ++i) {
        moving = beads_[static_cast<size_t>(i)].Step(std::clamp(level_.x - i, 0.0f, 1.0f), kCondense, dt) || moving;
    }
    return moving;
}

}  // namespace lg
