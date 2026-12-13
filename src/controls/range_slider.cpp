// range_slider.cpp —— 区间滑块：两颗 Slider 透镜拇指，同一种液体，靠近时融合，重合时合成一颗。
#include "lg/RangeSlider.h"
#include "lg/Type.h"
#include "lg/Core.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace lg {

namespace {
constexpr uint32_t kVkPrior = 0x21, kVkNext = 0x22, kVkEnd = 0x23, kVkHome = 0x24;
constexpr uint32_t kVkLeft = 0x25, kVkUp = 0x26, kVkRight = 0x27, kVkDown = 0x28;
constexpr float kTrack = 32.0f;                       // 与 Slider 相同的设计单位
constexpr float kLensW = 245.0f, kLensH = 120.0f;
constexpr float kRestW = 132.0f, kRestH = 68.0f;
constexpr float kHeader = 19.5f, kHeaderGap = 8.0f;
constexpr float kCohesion = 0.62f;                    // 融合半径 = 静止药丸高 × 0.62
constexpr kit::SpringParam kFollow{30.0f, 1.0f};      // Slider motionSmoothing 30

lg::Color WithAlphaOf(lg::Color c, float a) noexcept {
    c.a *= a;
    return c;
}

std::wstring Format(float v) {
    wchar_t buf[32];
    const float r = std::round(v);
    if (std::fabs(v - r) < 0.005f) std::swprintf(buf, 32, L"%lld", static_cast<long long>(r));
    else std::swprintf(buf, 32, L"%.1f", static_cast<double>(v));
    return buf;
}
}  // namespace

RangeSlider::RangeSlider(float minimum, float maximum, float low, float high) : min_(minimum), max_(maximum) {
    Values(low, high);
    pos_[0].Snap(FractionOf(lo_));
    pos_[1].Snap(FractionOf(hi_));
}

RangeSlider& RangeSlider::Values(float low, float high) {
    const float a = std::min(min_, max_), b = std::max(min_, max_);
    if (low > high) std::swap(low, high);
    low = std::clamp(low, a, b);
    high = std::clamp(high, a, b);
    if (high - low < gap_) high = std::min(b, low + gap_), low = std::max(a, high - gap_);
    if (low != lo_ || high != hi_) {
        lo_ = low;
        hi_ = high;
        Animate();
        Invalidate();
    }
    return *this;
}
RangeSlider& RangeSlider::Range(float minimum, float maximum) {
    min_ = minimum;
    max_ = maximum;
    return Values(lo_, hi_);
}
RangeSlider& RangeSlider::Step(float step) {
    step_ = std::max(0.0f, step);
    return *this;
}
RangeSlider& RangeSlider::MinGap(float gap) {
    gap_ = std::max(0.0f, gap);
    return Values(lo_, hi_);
}
RangeSlider& RangeSlider::Label(std::wstring_view label) {
    label_ = std::wstring(label);
    RelayoutParent();
    return *this;
}
RangeSlider& RangeSlider::ShowValue(bool show) {
    show_value_ = show;
    RelayoutParent();
    return *this;
}
RangeSlider& RangeSlider::Unit(std::wstring_view suffix) {
    suffix_ = std::wstring(suffix);
    Invalidate();
    return *this;
}
RangeSlider& RangeSlider::AccentColor(lg::Color color) {
    accent_ = color;
    Invalidate();
    return *this;
}
RangeSlider& RangeSlider::SizeClass(SliderSize size) {
    size_ = size;
    RelayoutParent();
    return *this;
}

std::wstring RangeSlider::AutomationName() const {
    const std::wstring base = accessible_name_.empty() ? label_ : accessible_name_;
    return base + (base.empty() ? L"" : L" ") + Format(lo_) + L" \u2013 " + Format(hi_);
}

float RangeSlider::UnitScale() const noexcept {
    switch (size_) {
    case SliderSize::Small: return 8.0f / kTrack;
    case SliderSize::Large: return 18.0f / kTrack;
    case SliderSize::XLarge: return 26.0f / kTrack;
    default: return 12.0f / kTrack;
    }
}

float RangeSlider::FractionOf(float v) const noexcept {
    return max_ > min_ ? Clamp01((v - min_) / (max_ - min_)) : 0.0f;
}

float RangeSlider::Snap(float raw) const noexcept {
    return step_ > 0.0f ? min_ + std::round((raw - min_) / step_) * step_ : raw;
}

float RangeSlider::HeaderHeight() const noexcept {
    return (label_.empty() && !show_value_) ? 0.0f : kHeader + kHeaderGap;
}

lg::Size RangeSlider::Measure(lg::Size available, const lg::Theme&) {
    const float w = rt::Bounded(available.w) && available.w > 0.0f ? std::min(available.w, 448.0f) : 280.0f;
    return {w, HeaderHeight() + kRestH * UnitScale() + 8.0f};
}

lg::Rect RangeSlider::AreaRect() const {
    return {absolute_.x, absolute_.y + HeaderHeight(), std::max(1.0f, absolute_.w), kRestH * UnitScale() + 8.0f};
}

kit::Lens RangeSlider::LensOf(float press) const {
    kit::Lens lens = kit::PressedLens(press, kRestW, kRestH, kLensW, kLensH, 1.0f, kit::SliderOptics());
    lens.unit = UnitScale();
    lens.frost_center = {1.0f, 1.0f, 1.0f};
    lens.frost_edge = {0.914f, 0.922f, 0.937f};   // #e9ebef，与 Slider 静止药丸同色
    return lens;
}

float RangeSlider::CenterX(int thumb, const kit::Lens& lens, float frac) const {
    // 两颗都以静止药丸半宽为边距（膨胀时可以越出轨道两端一点，像 Slider 一样被“压扁”回来）。
    const float length = std::max(AreaRect().w / UnitScale(), 1.0f);
    const float pc = kit::Saturate(squeeze_[thumb].x);
    const float inset = lens.hx * (1.0f - 0.44f * pc);
    const float rest = kRestW * 0.5f;
    // 轨道两端留出静止药丸半宽；值映射在 [rest, length - rest] 上，两颗拇指的行程一致。
    const float f = frac >= 0.0f ? frac : pos_[thumb].x;
    const float x = rest + f * std::max(1.0f, length - 2.0f * rest);
    return std::min(length - inset, std::max(inset, x));
}

void RangeSlider::PaintHeader(lg::Painter& painter, const lg::Theme& theme, bool prepare) {
    if (HeaderHeight() <= 0.0f) return;
    label_run_.Set(label_, type::kCaption, type::kMedium);
    if (show_value_) {
        value_text_ = Format(lo_) + L" \u2013 " + Format(hi_) + suffix_;
        value_run_.Set(value_text_, type::kCaption, type::kMedium);
    }
    const lg::Rect row{absolute_.x + 4.0f, absolute_.y, std::max(0.0f, absolute_.w - 8.0f), kHeader};
    lg::Color ink = IsDarkTheme(theme) ? lg::Color{1, 1, 1, 1} : neutral::k900;
    lg::Color muted = neutral::k500;
    if (!Enabled()) {
        ink.a *= 0.4f;
        muted.a *= 0.4f;
    }
    const lg::Color back = Surface(theme);
    if (!label_.empty()) {
        const lg::Point at{row.x, row.y + (row.h - label_run_.Size().h) * 0.5f};
        if (prepare) label_run_.Prepare(painter, at, ink, back);
        else label_run_.Draw(painter, at, ink, back);
    }
    if (show_value_) {
        const lg::Point at{row.Right() - value_run_.Size().w, row.y + (row.h - value_run_.Size().h) * 0.5f};
        if (prepare) value_run_.Prepare(painter, at, muted, back);
        else value_run_.Draw(painter, at, muted, back);
    }
}

void RangeSlider::Prepare(lg::Painter& painter, const lg::Theme& theme) { PaintHeader(painter, theme, true); }

void RangeSlider::Draw(lg::Painter& painter, const lg::Theme& theme) {
    PaintHeader(painter, theme, false);
    if (!placed_) {
        pos_[0].Snap(FractionOf(lo_));
        pos_[1].Snap(FractionOf(hi_));
        placed_ = true;
    }
    const bool dark = IsDarkTheme(theme);
    const float u = UnitScale();
    const lg::Rect area = AreaRect();
    const float cy = area.y + area.h * 0.5f;
    const float th = kTrack * u;
    const lg::Rect track{area.x, cy - th * 0.5f, area.w, th};
    const lg::Color accent = accent_.a > 0.0f ? accent_ : tokens::kAccent;
    const float alpha = Enabled() ? 1.0f : 0.4f;

    kit::Lens lens[2] = {LensOf(squeeze_[0].x), LensOf(squeeze_[1].x)};
    float gx[2];
    for (int i = 0; i < 2; ++i) gx[i] = area.x + CenterX(i, lens[i]) * u;

    // 轨道 + 两拇指之间的填充（至少一个轨道高，两端圆头藏在药丸下面）。
    GlassOverlay layers[2];
    int n = 0;
    layers[n++] = {OverlayKind::Rect, track, th * 0.5f, dark ? tokens::kDarkTrack : tokens::kLightTrack};
    {
        const float a = std::min(gx[0], gx[1]), b = std::max(gx[0], gx[1]);
        const float mid = (a + b) * 0.5f, half = std::max((b - a) * 0.5f, th * 0.5f);
        layers[n++] = {OverlayKind::Rect, {mid - half, track.y, half * 2.0f, th}, th * 0.5f, accent};
    }
    for (int i = 0; i < n; ++i) painter.FillRoundedRect(layers[i].rect, layers[i].radius, WithAlphaOf(layers[i].color, alpha));

    // 两颗拇指：先画静止的（在下），再画按住 / 当前的那颗（在上）。互为邻居，按 smooth-min 融成一体。
    lg::Rect glass[2];
    for (int i = 0; i < 2; ++i) {
        const float sx = 1.0f + std::fabs(stretch_[i]), sy = 1.0f - std::fabs(stretch_[i]) * 0.45f;
        const float hx = lens[i].hx * sx * u, hy = lens[i].hy * sy * u;
        glass[i] = {gx[i] - hx, cy - hy, hx * 2.0f, hy * 2.0f};
    }
    // 融合半径随两颗的距离渐变：完全重合时 smooth-min 会把两颗同样的药丸“吹胖”成方块，
    // 所以贴在一起时只留很小的融合，分开到半个药丸宽时才是完整的液体颈部。
    const float dist = std::fabs(gx[0] - gx[1]);
    const float k = kit::Lerp(kit::CohesionSoftness(kRestH * u), kRestH * u * kCohesion,
                              kit::Smooth(0.0f, kRestW * u * 0.5f, dist));
    const int top = drag_ == 0 || drag_ == 1 ? drag_ : active_;
    const int order[2] = {1 - top, top};
    for (int j = 0; j < 2; ++j) {
        const int i = order[j];
        const GlassShape nb{glass[1 - i], std::min(std::max(0.0f, lens[1 - i].radius) * u,
                                                   std::min(glass[1 - i].w, glass[1 - i].h) * 0.5f)};
        GlassPaint g;
        g.shape = {glass[i], std::min(std::max(0.0f, lens[i].radius) * u, std::min(glass[i].w, glass[i].h) * 0.5f)};
        g.material = ResolveMaterial();
        g.material.optics = GlassOptics::Kit;
        g.material.tinted = false;
        g.has_lens = true;
        g.lens = lens[i];
        g.mode = KitMode::Refract;
        g.press = squeeze_[i].x;
        g.dark = dark;
        g.surface = Surface(theme);
        g.alpha = alpha;
        g.overlays = layers;
        g.overlay_count = n;
        // 只在两颗近到会融合时才互为邻居：邻居会并进本颗的形状、用本颗的光学去画，
        // 离得远还带着邻居，按住的透镜就会把另一颗静止药丸也画成清透的（静止那颗失去白色磨砂）。
        const float edge_gap = dist - (glass[0].w + glass[1].w) * 0.5f;
        if (edge_gap < k * 1.5f) {
            g.neighbors = &nb;
            g.neighbor_count = 1;
            g.smooth_k = k;
        }
        if (i == top) FillLight(g, glass[i], dark);
        if (!PaintGlass(painter, *this, g)) painter.FillRoundedRect(glass[i], glass[i].h * 0.5f, tokens::kKnob);
    }
    if (FocusVisible()) {
        const kit::Lens rest = LensOf(0.0f);
        const float hx = rest.hx * u, hy = rest.hy * u;
        DrawFocusRing(painter, {gx[active_] - hx, cy - hy, hx * 2.0f, hy * 2.0f}, hy, 3.0f);
    }
}

int RangeSlider::Pick(lg::Point local) const {
    const float u = UnitScale();
    const lg::Rect area = AreaRect();
    float d[2];
    for (int i = 0; i < 2; ++i) {
        const kit::Lens lens = LensOf(squeeze_[i].x);
        // 按值的落点命中（不等弹簧追上）：快速连点也点得中刚移过去的拇指。
        d[i] = std::fabs(local.x - (area.x - absolute_.x) - CenterX(i, lens, FractionOf(i == 0 ? lo_ : hi_)) * u);
    }
    const float reach = LensOf(0.0f).hx * u + 8.0f;
    if (std::fabs(d[0] - d[1]) < 1.0f && d[0] <= reach) return 2;   // 合成一颗：等第一下方向
    const int nearby = d[0] <= d[1] ? 0 : 1;
    return d[nearby] <= reach ? nearby : -1;
}

void RangeSlider::Commit(int thumb, float value) {
    const float a = std::min(min_, max_), b = std::max(min_, max_);
    value = std::clamp(Snap(value), a, b);
    // 被另一颗挡住（液体不能互相穿过）。
    if (thumb == 0) value = std::min(value, hi_ - gap_);
    else value = std::max(value, lo_ + gap_);
    float& slot = thumb == 0 ? lo_ : hi_;
    if (slot == value) return;
    slot = value;
    Animate();
    Invalidate();
    NotifyAutomation(rt::AutomationChange::Range);
    if (change_) change_(lo_, hi_);
}

void RangeSlider::OnMouseDown(lg::Point local, uint32_t) {
    if (!Enabled() || drag_ != -1) return;
    pointer_ = local;
    const lg::Rect area = AreaRect();
    const float u = UnitScale();
    int hit = Pick(local);
    if (hit < 0) {
        // 点在轨道上：近的那颗跳过去，然后继续拖它。
        const float rest = kRestW * 0.5f;
        const float length = std::max(area.w / u, 1.0f);
        const float f = Clamp01(((local.x - (area.x - absolute_.x)) / u - rest) / std::max(1.0f, length - 2.0f * rest));
        const float v = min_ + f * (max_ - min_);
        hit = lo_ == hi_ ? (v < lo_ ? 0 : 1) : (std::fabs(v - lo_) <= std::fabs(v - hi_) ? 0 : 1);
        Commit(hit, v);
    }
    drag_ = hit;
    if (hit != 2) active_ = hit;
    start_x_ = local.x;
    start_value_ = hit == 1 ? hi_ : lo_;
    const int lit = hit == 2 ? active_ : hit;
    const kit::Lens lens = LensOf(squeeze_[lit].x);
    const float gx = area.x + CenterX(lit, lens) * u, cy = area.y + area.h * 0.5f;
    BeginPress(local, {gx - lens.hx * u, cy - lens.hy * u, lens.hx * 2 * u, lens.hy * 2 * u}, false);
    Focus();
}

void RangeSlider::OnMouseMove(lg::Point local, uint32_t buttons) {
    GlassOf::OnMouseMove(local, buttons);
    if (drag_ < 0) return;
    const float dx = local.x - start_x_;
    if (drag_ == 2) {
        if (std::fabs(dx) < 2.0f) return;
        drag_ = dx < 0.0f ? 0 : 1;   // 从合成的那颗里拉出朝这个方向的一滴
        active_ = drag_;
        start_value_ = drag_ == 1 ? hi_ : lo_;
        Animate();
    }
    const float u = UnitScale();
    const float length = std::max(AreaRect().w / u, 1.0f);
    const float travel = std::max(1.0f, (length - kRestW) * u);
    Commit(drag_, start_value_ + dx / travel * (max_ - min_));
}

void RangeSlider::OnMouseUp(lg::Point, uint32_t) {
    if (drag_ < 0) return;
    drag_ = -1;
    EndPress();
    Animate();
}

bool RangeSlider::OnKey(uint32_t vk) {
    if (!Enabled()) return false;
    const float step = step_ > 0.0f ? step_ : (max_ - min_) / 100.0f;
    const float large = (max_ - min_) / 10.0f;
    const float v = active_ == 0 ? lo_ : hi_;
    switch (vk) {
    case kVkLeft: Commit(active_, v - step); return true;
    case kVkRight: Commit(active_, v + step); return true;
    case kVkNext: Commit(active_, v - large); return true;
    case kVkPrior: Commit(active_, v + large); return true;
    case kVkHome: Commit(active_, min_); return true;
    case kVkEnd: Commit(active_, max_); return true;
    case kVkUp: case kVkDown:
        active_ = 1 - active_;
        Invalidate();
        NotifyAutomation(rt::AutomationChange::Range);
        return true;
    default: return false;
    }
}

bool RangeSlider::AutomationSetRange(double value) {
    Commit(active_, static_cast<float>(value));
    return true;
}

bool RangeSlider::TickMotion(float dt) {
    bool moving = GlassOf::TickMotion(dt);
    const float f[2] = {FractionOf(lo_), FractionOf(hi_)};
    for (int i = 0; i < 2; ++i) {
        // 重合待定时两颗一起鼓起来（还不知道拉哪一颗）。
        const float target = pressed_ && (drag_ == i || drag_ == 2) ? 1.0f : 0.0f;
        if (MotionScale() <= 0.0f) {
            pos_[i].Snap(f[i]);
            squeeze_[i].Snap(target);
            stretch_[i] = 0.0f;
            continue;
        }
        moving = pos_[i].Step(f[i], kFollow, dt) || moving;
        moving = squeeze_[i].Step(target, kit::kPress, dt) || moving;
        const float length = std::max(AreaRect().w / UnitScale(), 1.0f);
        const float speed = pos_[i].v * length;
        const float want = std::clamp(speed * 3e-5f * 3.0f, -0.04f, 0.04f);
        stretch_[i] += (want - stretch_[i]) * std::min(1.0f, dt * 18.0f);
        if (std::fabs(stretch_[i]) > 1e-4f) moving = true;
        else stretch_[i] = 0.0f;
    }
    return moving;
}

}  // namespace lg
