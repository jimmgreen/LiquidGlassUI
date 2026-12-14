// gauge.cpp —— 液态仪表：环形凹槽 + 前头领先、主体跟着的强调色液体 + 前头的实色玻璃珠（见 Gauge.h）。
#include "lg/Gauge.h"
#include "lg/Type.h"
#include "lg/Core.h"
#include "lg/GlassPaint.h"
#include "lg/Material.h"
#include <algorithm>
#include <cmath>
#include <cwchar>

namespace lg {

namespace {
constexpr uint32_t kVkPgUp = 0x21, kVkPgDn = 0x22, kVkEnd = 0x23, kVkHome = 0x24;
constexpr uint32_t kVkLeft = 0x25, kVkUp = 0x26, kVkRight = 0x27, kVkDown = 0x28;
constexpr float kStart = 135.0f, kSweep = 270.0f;   // DrawArc：0° 朝右、顺时针为正
constexpr float kPi = 3.14159265358979f;
constexpr float kRoom = 5.0f;                       // 给珠子鼓起留的边
constexpr float kGrab = 14.0f;                      // 可交互时环外再留的抓取边（点在环外沿也能抓到）
constexpr kit::SpringParam kHead{19.0f, 0.62f};
constexpr kit::SpringParam kBody{8.5f, 0.92f};
constexpr kit::SpringParam kDragHead{34.0f, 0.86f};
constexpr kit::SpringParam kDragBody{16.0f, 0.95f};

lg::Color Fade(lg::Color c, float a) noexcept {
    c.a *= a;
    return c;
}
lg::Color Mix(lg::Color a, lg::Color b, float t) noexcept {
    return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t, a.a + (b.a - a.a) * t};
}
lg::Point OnArc(lg::Point c, float r, float frac) noexcept {
    const float a = (kStart + kSweep * frac) * kPi / 180.0f;
    return {c.x + r * std::cos(a), c.y + r * std::sin(a)};
}
}  // namespace

// ---- 设置 ----
Gauge& Gauge::Value(double value) {
    Set(value, false);
    return *this;
}
Gauge& Gauge::Range(double min, double max) {
    min_ = std::min(min, max);
    max_ = std::max(min, max);
    if (max_ - min_ < 1e-9) max_ = min_ + 1.0;
    value_ = std::clamp(value_, min_, max_);
    Animate();
    Invalidate();
    return *this;
}
Gauge& Gauge::Step(double step) {
    step_ = step > 0.0 ? step : 1.0;
    return *this;
}
Gauge& Gauge::Decimals(int decimals) {
    decimals_ = std::clamp(decimals, 0, 6);
    Invalidate();
    return *this;
}
Gauge& Gauge::Unit(std::wstring_view unit) {
    unit_ = std::wstring(unit);
    Invalidate();
    return *this;
}
Gauge& Gauge::Label(std::wstring_view label) {
    label_ = std::wstring(label);
    Invalidate();
    return *this;
}
Gauge& Gauge::Diameter(float d) {
    diameter_ = std::max(96.0f, d);
    RelayoutParent();
    return *this;
}
Gauge& Gauge::Thickness(float t) {
    thickness_ = std::clamp(t, 4.0f, 32.0f);
    RelayoutParent();
    return *this;
}
Gauge& Gauge::AccentColor(lg::Color color) {
    accent_ = color;
    Invalidate();
    return *this;
}
Gauge& Gauge::Zones(std::vector<GaugeZone> zones) {
    zones_ = std::move(zones);
    std::sort(zones_.begin(), zones_.end(), [](const GaugeZone& a, const GaugeZone& b) { return a.from < b.from; });
    Invalidate();
    return *this;
}
Gauge& Gauge::Interactive(bool on) {
    interactive_ = on;
    RelayoutParent();
    Invalidate();
    return *this;
}

std::wstring Gauge::Format(double v) const {
    wchar_t b[64];
    std::swprintf(b, 64, L"%.*f", decimals_, v);
    std::wstring s(b);
    if (s == L"-0") s = L"0";
    return s;
}
std::wstring Gauge::Text() const { return Format(value_); }

void Gauge::Set(double v, bool notify) {
    v = std::clamp(v, min_, max_);
    if (notify) v = std::clamp(min_ + std::round((v - min_) / step_) * step_, min_, max_);
    if (std::fabs(v - value_) < 1e-12) return;
    value_ = v;
    Animate();
    Invalidate();
    NotifyAutomation(rt::AutomationChange::Range);
    if (notify && change_) change_(value_);
}

bool Gauge::AutomationSetRange(double value) {
    if (!interactive_) return false;
    Set(value, true);
    return true;
}

// ---- 几何 ----
float Gauge::Frac(double v) const noexcept { return static_cast<float>((v - min_) / (max_ - min_)); }

lg::Point Gauge::Center() const noexcept {
    const lg::Rect& a = AbsoluteBounds();
    return {a.x + a.w * 0.5f, a.y + Grab() + diameter_ * 0.5f};
}

// 命中只在控件矩形里：以前矩形只比环外沿多 5（kRoom），点在环外沿、珠子边上会落到别处。
float Gauge::Grab() const noexcept { return interactive_ ? kGrab : 0.0f; }

float Gauge::Radius() const noexcept { return diameter_ * 0.5f - thickness_ * 0.5f - kRoom; }

lg::Size Gauge::Measure(lg::Size available, const lg::Theme&) {
    float w = diameter_ + Grab() * 2.0f;
    if (rt::Bounded(available.w) && available.w > 0.0f) w = std::min(w, std::max(available.w, 96.0f));
    // 下沿：两端点（45°）+ 半个凹槽 + 端值文字
    const float h = Grab() + diameter_ * 0.5f + 0.7071f * Radius() + thickness_ * 0.5f + 28.0f;
    return {w, h};
}

bool Gauge::OnRing(lg::Point local) const noexcept {
    const lg::Rect& a = AbsoluteBounds();
    const lg::Point c = Center();
    const float d = std::hypot(a.x + local.x - c.x, a.y + local.y - c.y);
    return std::fabs(d - Radius()) <= thickness_ * 1.5f + 4.0f;
}

double Gauge::ValueAt(lg::Point local) const noexcept {
    const lg::Rect& a = AbsoluteBounds();
    const lg::Point c = Center();
    float deg = std::atan2(a.y + local.y - c.y, a.x + local.x - c.x) * 180.0f / kPi;
    float rel = std::fmod(deg - kStart + 720.0f, 360.0f);
    float f;
    if (rel <= kSweep) f = rel / kSweep;
    else f = rel < kSweep + (360.0f - kSweep) * 0.5f ? 1.0f : 0.0f;   // 底部缺口：归最近的一端
    // 拖着穿过底部缺口时不从一端跳到另一端
    const float cur = Frac(value_);
    if (dragging_ && std::fabs(f - cur) > 0.5f) f = cur > 0.5f ? 1.0f : 0.0f;
    return min_ + (max_ - min_) * static_cast<double>(f);
}

lg::Color Gauge::ColorAt(float frac) const noexcept {
    const lg::Color accent = accent_.a > 0.0f ? accent_ : tokens::kAccent;
    if (zones_.empty()) return accent;
    const double v = min_ + (max_ - min_) * static_cast<double>(std::clamp(frac, 0.0f, 1.0f));
    size_t i = 0;
    while (i + 1 < zones_.size() && zones_[i + 1].from <= v) ++i;
    lg::Color c = zones_[i].color;
    if (i + 1 < zones_.size()) {
        // 分界前 1.5% 渐变过去：液体越过分界时整段换色（带太宽时绿→琥珀会混出浑浊的橄榄色）
        const float band = static_cast<float>((max_ - min_) * 0.015);
        const float b = static_cast<float>(zones_[i + 1].from);
        c = Mix(c, zones_[i + 1].color, kit::Smooth(b - band, b, static_cast<float>(v)));
    }
    return c;
}

// ---- 输入 ----
void Gauge::OnMouseDown(lg::Point local, uint32_t) {
    pointer_ = local;
    if (!interactive_ || !Enabled() || !OnRing(local)) return;
    if (!HasFocus()) Focus();
    const lg::Point hp = OnArc(Center(), Radius(), std::clamp(head_.x, 0.0f, 1.0f));
    BeginPress(local, CenterRect(hp.x, hp.y, thickness_, thickness_), false);
    Set(ValueAt(local), true);   // 点哪跳到哪：先取值再进拖动态（拖动态才防穿过缺口跳端）
    dragging_ = true;
    Animate();
}

void Gauge::OnMouseMove(lg::Point local, uint32_t buttons) {
    GlassOf::OnMouseMove(local, buttons);
    if (dragging_) Set(ValueAt(local), true);
}

void Gauge::OnMouseUp(lg::Point, uint32_t) {
    dragging_ = false;
    if (pressed_) EndPress();
    Animate();
}

bool Gauge::OnKey(uint32_t vk) {
    if (!interactive_ || !Enabled()) return false;
    switch (vk) {
    case kVkLeft:
    case kVkDown: Set(value_ - step_, true); return true;
    case kVkRight:
    case kVkUp: Set(value_ + step_, true); return true;
    case kVkPgUp: Set(value_ + step_ * 10.0, true); return true;
    case kVkPgDn: Set(value_ - step_ * 10.0, true); return true;
    case kVkHome: Set(min_, true); return true;
    case kVkEnd: Set(max_, true); return true;
    default: return false;
    }
}

bool Gauge::OnWheel(float delta) {
    if (!interactive_ || !Enabled() || !HasFocus()) return false;   // 没焦点时滚轮留给页面
    Set(value_ + step_ * (delta > 0.0f ? 1.0 : -1.0), true);
    return true;
}

lg::CursorShape Gauge::CursorAt(lg::Point local) const {
    return interactive_ && Enabled() && OnRing(local) ? lg::CursorShape::Hand : lg::CursorShape::Arrow;
}

// ---- 动画 ----
bool Gauge::TickMotion(float dt) {
    bool moving = GlassOf::TickMotion(dt);
    const float to = std::clamp(Frac(value_), 0.0f, 1.0f);
    if (MotionScale() <= 0.0f || !placed_) {
        head_.Snap(to);
        body_.Snap(to);
        placed_ = true;
        return moving;
    }
    moving = head_.Step(to, dragging_ ? kDragHead : kHead, dt) || moving;
    moving = body_.Step(to, dragging_ ? kDragBody : kBody, dt) || moving;
    return moving;
}

// ---- 绘制 ----
void Gauge::PaintText(lg::Painter& painter, const lg::Theme& theme, bool prepare) {
    const bool dark = IsDarkTheme(theme);
    const float alpha = Enabled() ? 1.0f : 0.4f;
    const lg::Color ink = dark ? lg::Color{1, 1, 1, 0.95f} : neutral::k900;
    const lg::Color body = dark ? lg::Color{1, 1, 1, 0.62f} : neutral::k500;
    const lg::Color muted = dark ? lg::Color{1, 1, 1, 0.40f} : neutral::k400;
    const lg::Color back = Surface(theme);
    const lg::Point c = Center();
    const float r = Radius();
    auto text = [&](TextRun& run, lg::Point at, lg::Color col) {
        if (prepare) run.Prepare(painter, at, Fade(col, alpha), back);
        else run.Draw(painter, at, Fade(col, alpha), back);
    };
    // 读数跟着主体滚动（液体流到哪，数就走到哪）
    const double shown = min_ + (max_ - min_) * static_cast<double>(std::clamp(body_.x, 0.0f, 1.0f));
    const float big = std::clamp(diameter_ * 0.22f, 24.0f, 56.0f);
    value_run_.Set(Format(std::fabs(shown - value_) < step_ * 0.5 ? value_ : shown), big, type::kSemibold);
    unit_run_.Set(unit_, std::max(12.0f, big * 0.36f), type::kMedium);
    const lg::Size vs = value_run_.Size(), us = unit_run_.Size();
    const float gap = unit_.empty() ? 0.0f : 4.0f;
    const float total = vs.w + gap + (unit_.empty() ? 0.0f : us.w);
    const float vy = c.y - vs.h * 0.5f - (label_.empty() ? 0.0f : big * 0.18f);
    text(value_run_, {c.x - total * 0.5f, vy}, ink);
    if (!unit_.empty()) {
        // 单位与读数共用基线
        const float base = vy + value_run_.Baseline();
        text(unit_run_, {c.x - total * 0.5f + vs.w + gap, base - unit_run_.Baseline()}, body);
    }
    if (!label_.empty()) {
        label_run_.Set(label_, 13.0f, type::kMedium);
        const lg::Size ls = label_run_.Size();
        text(label_run_, {c.x - ls.w * 0.5f, vy + vs.h + 2.0f}, body);
    }
    // 两端值
    min_run_.Set(Format(min_), 12.0f, type::kMedium);
    max_run_.Set(Format(max_), 12.0f, type::kMedium);
    const lg::Point p0 = OnArc(c, r, 0.0f), p1 = OnArc(c, r, 1.0f);
    const float ty = p0.y + thickness_ * 0.5f + 6.0f;
    text(min_run_, {p0.x - min_run_.Size().w * 0.5f, ty}, muted);
    text(max_run_, {p1.x - max_run_.Size().w * 0.5f, ty}, muted);
}

void Gauge::Prepare(lg::Painter& painter, const lg::Theme& theme) {
    if (!placed_) TickMotion(0.0f);
    PaintText(painter, theme, true);
}

void Gauge::Draw(lg::Painter& painter, const lg::Theme& theme) {
    if (!placed_) TickMotion(0.0f);
    const bool dark = IsDarkTheme(theme);
    const float alpha = Enabled() ? 1.0f : 0.4f;
    const lg::Color well = dark ? lg::Color{1, 1, 1, 0.08f} : lg::Color{0.10f, 0.14f, 0.24f, 0.07f};
    const lg::Color spec = dark ? lg::Color{1, 1, 1, 0.07f} : lg::Color{1, 1, 1, 0.85f};
    const lg::Color shade = dark ? lg::Color{0, 0, 0, 0.45f} : lg::Color{0.10f, 0.14f, 0.24f, 0.10f};
    const lg::Point c = Center();
    const float r = Radius(), T = thickness_;

    // 凹槽：底色 + 内沿一道暗、外沿一道亮（凹下去的环，光从上来）
    painter.DrawArc(c, r, kStart, kSweep, Fade(well, alpha), T);
    painter.DrawArc(c, r - T * 0.5f + 1.0f, kStart, kSweep, Fade(shade, alpha), 1.4f);
    painter.DrawArc(c, r + T * 0.5f - 0.8f, kStart, kSweep, Fade(spec, alpha), 1.2f);

    // 液体：起点 → 较慢一端满宽；再到较快一端是一道随距离变细的细流
    const float head = std::clamp(head_.x, 0.0f, 1.0f), bodyf = std::clamp(body_.x, 0.0f, 1.0f);
    const float lo = std::min(head, bodyf), hi = std::max(head, bodyf);
    const lg::Color color = ColorAt(head);
    const float W = std::max(2.0f, T - 4.0f);
    if (lo > 0.0005f) painter.DrawArc(c, r, kStart, kSweep * lo, Fade(color, alpha), W);
    if (hi - lo > 0.0005f) {
        const float sep = kit::Smooth(0.0f, 0.2f, hi - lo);
        painter.DrawArc(c, r, kStart + kSweep * lo, kSweep * (hi - lo), Fade(color, alpha), W * kit::Lerp(1.0f, 0.42f, sep));
    }

    // 前头：一颗实色玻璃珠（按住鼓起，跑得快时也略鼓）
    const lg::Point hp = OnArc(c, r, head);
    const float press = std::clamp(press_.x, 0.0f, 1.15f);
    const float speed = std::min(std::fabs(head_.v) * 0.05f, 0.12f);
    const float br = (T * 0.5f + 3.0f) * (1.0f + 0.14f * press + speed);
    const lg::Rect bead = CenterRect(hp.x, hp.y, br, br);
    painter.FillRoundedRect(bead, br, Fade(color, alpha));
    lg::Material mat = ResolveMaterial();
    mat.tinted = true;
    mat.color = color;
    GlassPaint g;
    g.shape = {bead, br};
    g.material = mat;
    g.rest_height = T * 2.0f + 6.0f;
    g.press = press_.x;
    g.dark = dark;
    g.surface = Surface(theme);
    g.alpha = alpha;
    if (pressed_ || hovered_) FillLight(g, bead, dark);
    PaintGlass(painter, *this, g);
    if (FocusVisible()) DrawFocusRing(painter, bead, br, 2.0f);

    PaintText(painter, theme, false);
}

}  // namespace lg
