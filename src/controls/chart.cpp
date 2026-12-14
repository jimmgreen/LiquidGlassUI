// chart.cpp —— 图表：Area（平滑曲线 + 渐隐液面 + 沿曲线滑动的玻璃珠）/ Bars（玻璃管里升起的液柱），
// 换数据时液体一波一波流过去，玻璃读数气泡跟着悬停 / 选中的点滑动。
#include "lg/Chart.h"
#include "lg/Type.h"
#include "lg/Core.h"
#include "lg/GlassPaint.h"
#include "lg/Material.h"
#include <algorithm>
#include <cmath>
#include <cwchar>

namespace lg {

namespace {
constexpr uint32_t kVkEnd = 0x23, kVkHome = 0x24, kVkLeft = 0x25, kVkRight = 0x27;
constexpr float kStagger = 0.035f;          // 每点错开起步（秒）
constexpr int kTicks = 4;                   // 4 段 5 条刻度
constexpr float kTopPad = 14.0f, kBottomPad = 26.0f, kRightPad = 10.0f;
constexpr kit::SpringParam kRise{12.0f, 0.70f};
constexpr kit::SpringParam kAxis{10.0f, 0.95f};
constexpr kit::SpringParam kGlide{18.0f, 0.78f};
constexpr kit::SpringParam kFade{16.0f, 1.0f};

lg::Color Fade(lg::Color c, float a) noexcept {
    c.a *= a;
    return c;
}
lg::Color Mix(lg::Color a, lg::Color b, float t) noexcept {
    return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t, a.a + (b.a - a.a) * t};
}
// 1 / 2 / 2.5 / 5 × 10^k 里不小于 x 的最小值
double NiceStep(double x) noexcept {
    if (x <= 0.0) return 1.0;
    const double p = std::pow(10.0, std::floor(std::log10(x)));
    const double f = x / p;
    const double n = f <= 1.0 ? 1.0 : f <= 2.0 ? 2.0 : f <= 2.5 ? 2.5 : f <= 5.0 ? 5.0 : 10.0;
    return n * p;
}
}  // namespace

// ---- 设置 ----
Chart& Chart::Kind(ChartKind kind) {
    kind_ = kind;
    Invalidate();
    return *this;
}

Chart& Chart::Values(std::vector<double> values) {
    const double floor = AxisMin();
    const size_t old = points_.size();
    points_.resize(values.size());
    for (size_t i = 0; i < values.size(); ++i) {
        points_[i].to = values[i];
        if (i >= old) points_[i].y.x = static_cast<float>(floor);   // 新点从底涨上来
    }
    if (hot_ >= Count()) hot_ = -1;
    if (selected_ >= Count()) selected_ = -1;
    wave_ = 0.0f;
    RelayoutParent();
    Animate();
    Invalidate();
    NotifyAutomation(rt::AutomationChange::Structure);
    return *this;
}

Chart& Chart::Labels(std::vector<std::wstring> labels) {
    labels_ = std::move(labels);
    Invalidate();
    return *this;
}

Chart& Chart::Range(double min, double max) {
    min_ = min;
    max_ = max;
    Animate();
    Invalidate();
    return *this;
}

Chart& Chart::Unit(std::wstring_view unit) {
    unit_ = std::wstring(unit);
    Invalidate();
    return *this;
}

Chart& Chart::Decimals(int decimals) {
    decimals_ = std::clamp(decimals, 0, 4);
    Invalidate();
    return *this;
}

Chart& Chart::AccentColor(lg::Color color) {
    accent_ = color;
    Invalidate();
    return *this;
}

Chart& Chart::Width(float width) {
    width_ = std::max(0.0f, width);
    RelayoutParent();
    return *this;
}

Chart& Chart::Height(float height) {
    height_ = std::max(96.0f, height);
    RelayoutParent();
    return *this;
}

double Chart::ValueAt(int i) const noexcept {
    return i >= 0 && i < Count() ? points_[static_cast<size_t>(i)].to : 0.0;
}

double Chart::AxisMin() const noexcept { return max_ > min_ ? min_ : 0.0; }

double Chart::TargetMax() const noexcept {
    if (max_ > min_) return max_;
    double hi = 0.0;
    for (const Pt& p : points_) hi = std::max(hi, p.to);
    if (hi <= 0.0) return 1.0;
    return NiceStep(hi * 1.04 / kTicks) * kTicks;
}

double Chart::AxisMax() const noexcept { return TargetMax(); }

void Chart::Pick(int index, bool notify) {
    if (index < -1 || index >= Count() || index == selected_) return;
    selected_ = index;
    Animate();
    Invalidate();
    NotifyAutomation(rt::AutomationChange::Selection);
    if (notify && select_ && index >= 0) select_(index);
}

std::wstring Chart::Format(double v, bool unit) const {
    wchar_t b[64];
    std::swprintf(b, 64, L"%.*f", decimals_, std::fabs(v));
    std::wstring s(b);
    size_t dot = s.find(L'.');
    if (dot == std::wstring::npos) dot = s.size();
    for (int i = static_cast<int>(dot) - 3; i > 0; i -= 3) s.insert(static_cast<size_t>(i), 1, L',');
    if (v < 0.0 && s.find_first_not_of(L"0.,") != std::wstring::npos) s = L"-" + s;
    if (unit && !unit_.empty()) s += (unit_ == L"%" ? L"" : L" ") + unit_;
    return s;
}

std::wstring Chart::AutomationName() const {
    if (!accessible_name_.empty()) return accessible_name_;
    return L"Chart";
}
std::wstring Chart::AutomationItemName(int i) const {
    if (i < 0 || i >= Count()) return {};
    const std::wstring v = Format(points_[static_cast<size_t>(i)].to, true);
    return static_cast<size_t>(i) < labels_.size() ? labels_[static_cast<size_t>(i)] + L": " + v : v;
}
bool Chart::AutomationSelectIndex(int i) {
    if (i < 0 || i >= Count()) return false;
    Pick(i, true);
    return true;
}

// ---- 几何 ----
lg::Size Chart::Measure(lg::Size available, const lg::Theme&) {
    float w = width_ > 0.0f ? width_ : (rt::Bounded(available.w) && available.w > 0.0f ? available.w : 480.0f);
    if (rt::Bounded(available.w) && available.w > 0.0f) w = std::min(w, available.w);
    return {w, height_};
}

lg::Rect Chart::Plot() const noexcept {
    const lg::Rect& a = absolute_;
    const float l = a.x + axis_w_ + 10.0f;
    return {l, a.y + kTopPad, std::max(10.0f, a.Right() - kRightPad - l), std::max(10.0f, a.h - kTopPad - kBottomPad)};
}

float Chart::XAt(float u) const noexcept {
    const lg::Rect p = Plot();
    const int n = Count();
    if (kind_ == ChartKind::Bars) return p.x + (u + 0.5f) * p.w / static_cast<float>(std::max(1, n));
    if (n <= 1) return p.x + p.w * 0.5f;
    return p.x + u * p.w / static_cast<float>(n - 1);
}

float Chart::YOf(double v) const noexcept {
    const lg::Rect p = Plot();
    const double lo = AxisMin(), hi = std::max(lo + 1e-9, static_cast<double>(axis_.x));
    const double t = (v - lo) / (hi - lo);
    return p.Bottom() - static_cast<float>(t) * p.h;
}

void Chart::Slopes() const {
    // 单调三次（Fritsch–Carlson）：在像素空间里算切线，曲线不会在两点之间冲出它们的范围。
    const int n = Count();
    slope_.assign(static_cast<size_t>(std::max(0, n)), 0.0f);
    if (n < 2) return;
    const float h = XAt(1.0f) - XAt(0.0f);
    if (h <= 0.0f) return;
    std::vector<float> d(static_cast<size_t>(n - 1));
    for (int k = 0; k + 1 < n; ++k)
        d[static_cast<size_t>(k)] = (YOf(points_[static_cast<size_t>(k + 1)].y.x) - YOf(points_[static_cast<size_t>(k)].y.x)) / h;
    slope_[0] = d[0];
    slope_[static_cast<size_t>(n - 1)] = d[static_cast<size_t>(n - 2)];
    for (int k = 1; k + 1 < n; ++k) {
        const float a = d[static_cast<size_t>(k - 1)], b = d[static_cast<size_t>(k)];
        slope_[static_cast<size_t>(k)] = a * b <= 0.0f ? 0.0f : (a + b) * 0.5f;
    }
    for (int k = 0; k + 1 < n; ++k) {
        const float dk = d[static_cast<size_t>(k)];
        if (std::fabs(dk) < 1e-6f) {
            slope_[static_cast<size_t>(k)] = slope_[static_cast<size_t>(k + 1)] = 0.0f;
            continue;
        }
        const float a = slope_[static_cast<size_t>(k)] / dk, b = slope_[static_cast<size_t>(k + 1)] / dk;
        const float s = a * a + b * b;
        if (s > 9.0f) {
            const float t = 3.0f / std::sqrt(s);
            slope_[static_cast<size_t>(k)] = t * a * dk;
            slope_[static_cast<size_t>(k + 1)] = t * b * dk;
        }
    }
}

float Chart::CurveY(float u) const noexcept {
    const int n = Count();
    if (n == 0) return Plot().Bottom();
    if (n == 1) return YOf(points_[0].y.x);
    u = std::clamp(u, 0.0f, static_cast<float>(n - 1));
    const int k = std::min(static_cast<int>(u), n - 2);
    const float t = u - static_cast<float>(k);
    const float h = XAt(1.0f) - XAt(0.0f);
    const float y0 = YOf(points_[static_cast<size_t>(k)].y.x), y1 = YOf(points_[static_cast<size_t>(k + 1)].y.x);
    const float m0 = slope_.size() == static_cast<size_t>(n) ? slope_[static_cast<size_t>(k)] : 0.0f;
    const float m1 = slope_.size() == static_cast<size_t>(n) ? slope_[static_cast<size_t>(k + 1)] : 0.0f;
    const float t2 = t * t, t3 = t2 * t;
    return (2 * t3 - 3 * t2 + 1) * y0 + (t3 - 2 * t2 + t) * h * m0 + (-2 * t3 + 3 * t2) * y1 + (t3 - t2) * h * m1;
}

float Chart::AnchorY(float u) const noexcept {
    if (kind_ == ChartKind::Area) return CurveY(u);
    const int n = Count();
    if (n == 0) return Plot().Bottom();
    u = std::clamp(u, 0.0f, static_cast<float>(n - 1));
    const int k = std::min(static_cast<int>(u), n - 1);
    const float t = u - static_cast<float>(k);
    const float a = YOf(points_[static_cast<size_t>(k)].y.x);
    const float b = k + 1 < n ? YOf(points_[static_cast<size_t>(k + 1)].y.x) : a;
    return a + (b - a) * t;
}

lg::Rect Chart::TipRect(float u) const noexcept {
    const float w = std::max(tip_value_.Size().w, tip_label_.Empty() ? 0.0f : tip_label_.Size().w) + 22.0f;
    const float h = tip_label_.Empty() ? 28.0f : 42.0f;
    const lg::Rect& a = absolute_;
    float x = XAt(u) - w * 0.5f;
    x = std::clamp(x, a.x + 2.0f, std::max(a.x + 2.0f, a.Right() - w - 2.0f));
    const float py = AnchorY(u);
    float y = py - 14.0f - h;
    if (y >= a.y + 2.0f) return {x, y, w, h};
    if (kind_ == ChartKind::Bars) {
        // 柱太高：放到柱旁边（右边放不下放左边），不压在液柱上
        const lg::Rect pl = Plot();
        const float half = pl.w / static_cast<float>(std::max(1, Count())) * 0.26f + 8.0f;
        float sx = XAt(u) + half;
        if (sx + w > a.Right() - 2.0f) sx = XAt(u) - half - w;
        return {sx, std::max(a.y + 2.0f, py), w, h};
    }
    return {x, py + 14.0f, w, h};   // Area：翻到点下方
}

int Chart::IndexAt(lg::Point local) const noexcept {
    const int n = Count();
    if (n == 0) return -1;
    const lg::Rect p = Plot();
    const float ax = absolute_.x + local.x;
    const float step = kind_ == ChartKind::Bars ? p.w / static_cast<float>(n) : (n > 1 ? p.w / static_cast<float>(n - 1) : p.w);
    if (ax < p.x - step * 0.5f || ax > p.Right() + step * 0.5f) return -1;
    float u = kind_ == ChartKind::Bars ? (ax - p.x) / step - 0.5f : (ax - p.x) / step;
    return std::clamp(static_cast<int>(std::lround(u)), 0, n - 1);
}

// ---- 指针 / 键盘 ----
lg::CursorShape Chart::CursorAt(lg::Point local) const {
    return Enabled() && IndexAt(local) >= 0 ? lg::CursorShape::Hand : lg::CursorShape::Arrow;
}

void Chart::OnMouseMove(lg::Point local, uint32_t buttons) {
    GlassOf::OnMouseMove(local, buttons);
    const int h = Enabled() ? IndexAt(local) : -1;
    if (h != hot_) {
        hot_ = h;
        by_key_ = false;
        Animate();
        Invalidate();
    }
}

void Chart::OnMouseLeave() {
    GlassOf::OnMouseLeave();
    hot_ = down_ = -1;
    Animate();
    Invalidate();
}

void Chart::OnMouseDown(lg::Point local, uint32_t) {
    pointer_ = local;
    down_ = Enabled() ? IndexAt(local) : -1;
}

void Chart::OnMouseUp(lg::Point local, uint32_t) {
    const int was = down_;
    down_ = -1;
    if (was >= 0 && IndexAt(local) == was) Pick(was, true);
}

bool Chart::OnKey(uint32_t vk) {
    if (!Enabled() || points_.empty()) return false;
    const int n = Count(), base = selected_;
    int to = base;
    switch (vk) {
    case kVkRight: to = base < 0 ? 0 : std::min(base + 1, n - 1); break;
    case kVkLeft: to = base < 0 ? 0 : std::max(base - 1, 0); break;
    case kVkHome: to = 0; break;
    case kVkEnd: to = n - 1; break;
    default: return false;
    }
    by_key_ = true;
    hot_ = -1;   // 键盘接管：气泡去选中处
    Pick(to, true);
    Invalidate();
    return true;
}

// ---- 动画 ----
bool Chart::TickMotion(float dt) {
    bool moving = GlassOf::TickMotion(dt);
    const float target_max = static_cast<float>(TargetMax());
    const bool still = MotionScale() <= 0.0f;
    if (!placed_) {
        placed_ = true;
        axis_.Snap(target_max);
        if (Shown() >= 0) hx_.Snap(static_cast<float>(Shown()));
        if (still) {
            for (Pt& p : points_) p.y.Snap(static_cast<float>(p.to));
            return moving;
        }
        // 第一次显示：从底涨上来
        for (Pt& p : points_) p.y.Snap(static_cast<float>(AxisMin()));
        wave_ = 0.0f;
        Animate();
        return true;
    }
    const int shown = Shown();
    if (still) {
        for (Pt& p : points_) p.y.Snap(static_cast<float>(p.to));
        axis_.Snap(target_max);
        if (shown >= 0) hx_.Snap(static_cast<float>(shown));
        ha_.Snap(shown >= 0 ? 1.0f : 0.0f);
        return moving;
    }
    const float span = static_cast<float>(Count()) * kStagger;
    if (wave_ < span + 0.05f) {
        wave_ += dt;
        moving = true;
    }
    for (int i = 0; i < Count(); ++i) {
        Pt& p = points_[static_cast<size_t>(i)];
        if (wave_ < static_cast<float>(i) * kStagger) {
            moving = true;   // 还没轮到它
            continue;
        }
        moving = p.y.Step(static_cast<float>(p.to), kRise, dt) || moving;
    }
    moving = axis_.Step(target_max, kAxis, dt) || moving;
    // 气泡刚出现：直接在那个点凝出来，不从上一次的位置滑过来
    if (shown >= 0 && ha_.x < 0.02f) hx_.Snap(static_cast<float>(shown));
    if (shown >= 0) moving = hx_.Step(static_cast<float>(shown), kGlide, dt) || moving;
    moving = ha_.Step(shown >= 0 ? 1.0f : 0.0f, kFade, dt) || moving;
    return moving;
}

// ---- 绘制 ----
void Chart::LayoutTicks() {
    const double lo = AxisMin(), hi = TargetMax();
    const double step = (hi - lo) / kTicks;
    const bool compact = hi >= 10000.0;
    tick_runs_.resize(kTicks + 1);
    float w = 0.0f;
    for (int i = 0; i <= kTicks; ++i) {
        const double v = lo + step * i;
        std::wstring s;
        if (compact) {
            wchar_t b[32];
            const double k = v / 1000.0;
            std::swprintf(b, 32, std::fabs(k - std::round(k)) < 1e-6 ? L"%.0fk" : L"%.1fk", k);
            s = b;
        } else {
            wchar_t b[32];
            const int dec = std::fabs(step - std::round(step)) < 1e-9 ? 0 : std::max(1, decimals_);
            std::swprintf(b, 32, L"%.*f", dec, v);
            s = b;
        }
        tick_runs_[static_cast<size_t>(i)].Set(s, 11.5f, type::kMedium);
        w = std::max(w, tick_runs_[static_cast<size_t>(i)].Size().w);
    }
    axis_w_ = std::max(16.0f, w);
}

void Chart::PaintText(lg::Painter& painter, const lg::Theme& theme, bool prepare) {
    const bool dark = IsDarkTheme(theme);
    const float alpha = Enabled() ? 1.0f : 0.4f;
    const lg::Color ink = dark ? lg::Color{1, 1, 1, 0.94f} : neutral::k900;
    const lg::Color body = dark ? lg::Color{1, 1, 1, 0.62f} : neutral::k500;
    const lg::Color muted = dark ? lg::Color{1, 1, 1, 0.40f} : neutral::k400;
    const lg::Color back = Surface(theme);
    auto put = [&](TextRun& run, lg::Point at, lg::Color c, lg::Color bk) {
        if (prepare) run.Prepare(painter, at, Fade(c, alpha), bk);
        else run.Draw(painter, at, Fade(c, alpha), bk);
    };
    const lg::Rect p = Plot();
    // y 刻度：右对齐在绘图区左边
    for (int i = 0; i <= kTicks; ++i) {
        TextRun& r = tick_runs_[static_cast<size_t>(i)];
        const float y = p.Bottom() - p.h * static_cast<float>(i) / kTicks;
        put(r, {p.x - 10.0f - r.Size().w, y - r.Size().h * 0.5f}, muted, back);
    }
    // x 标签：放不下时隔几个画一个
    const int n = Count();
    if (n > 0 && !labels_.empty()) {
        float widest = 0.0f;
        for (int i = 0; i < n && static_cast<size_t>(i) < labels_.size(); ++i) {
            points_[static_cast<size_t>(i)].label_run.Set(labels_[static_cast<size_t>(i)], 11.5f, type::kMedium);
            widest = std::max(widest, points_[static_cast<size_t>(i)].label_run.Size().w);
        }
        const float slot = n > 1 ? std::fabs(XAt(1.0f) - XAt(0.0f)) : p.w;
        const int every = std::max(1, static_cast<int>(std::ceil((widest + 10.0f) / std::max(1.0f, slot))));
        for (int i = 0; i < n && static_cast<size_t>(i) < labels_.size(); i += every) {
            TextRun& r = points_[static_cast<size_t>(i)].label_run;
            float x = XAt(static_cast<float>(i)) - r.Size().w * 0.5f;
            x = std::clamp(x, absolute_.x, absolute_.Right() - r.Size().w);
            const bool on = i == Shown() && ha_.x > 0.5f;
            put(r, {x, p.Bottom() + 8.0f}, on ? ink : muted, back);
        }
    }
    // 读数气泡里的字（玻璃之后画）
    const int s = Shown() >= 0 ? Shown() : static_cast<int>(std::lround(std::clamp(hx_.x, 0.0f, static_cast<float>(std::max(0, n - 1)))));
    if (n > 0 && ha_.x > 0.01f) {
        // 读数跟着液体走：换数据时数字随液面滚动，停稳后显示精确值
        const Pt& pt = points_[static_cast<size_t>(s)];
        const double scale = std::pow(10.0, decimals_);
        const double shown = std::fabs(pt.y.x - pt.to) < 0.5 / scale ? pt.to : std::round(pt.y.x * scale) / scale;
        tip_value_.Set(Format(shown, true), 13.0f, type::kSemibold);
        tip_label_.Set(static_cast<size_t>(s) < labels_.size() ? labels_[static_cast<size_t>(s)] : std::wstring(), 11.0f, type::kMedium);
        const lg::Rect t = TipRect(hx_.x);
        const float a = kit::Saturate(ha_.x);
        if (!tip_label_.Empty()) {
            put(tip_label_, {t.x + (t.w - tip_label_.Size().w) * 0.5f, t.y + 6.0f}, Fade(body, a), back);
            put(tip_value_, {t.x + (t.w - tip_value_.Size().w) * 0.5f, t.y + 20.0f}, Fade(ink, a), back);
        } else {
            put(tip_value_, {t.x + (t.w - tip_value_.Size().w) * 0.5f, t.y + (t.h - tip_value_.Size().h) * 0.5f}, Fade(ink, a), back);
        }
    }
}

void Chart::Prepare(lg::Painter& painter, const lg::Theme& theme) {
    if (!placed_) TickMotion(0.0f);
    LayoutTicks();
    Slopes();
    PaintText(painter, theme, true);
}

void Chart::Draw(lg::Painter& painter, const lg::Theme& theme) {
    if (!placed_) TickMotion(0.0f);
    LayoutTicks();
    Slopes();
    const bool dark = IsDarkTheme(theme);
    const float alpha = Enabled() ? 1.0f : 0.4f;
    const lg::Color accent = accent_.a > 0.0f ? accent_ : tokens::kAccent;
    const lg::Color white{1, 1, 1, 1};
    const lg::Color grid = dark ? lg::Color{1, 1, 1, 0.07f} : lg::Color{0.10f, 0.14f, 0.24f, 0.07f};
    const lg::Color base = dark ? lg::Color{1, 1, 1, 0.14f} : lg::Color{0.10f, 0.14f, 0.24f, 0.14f};
    const lg::Rect p = Plot();
    const int n = Count();

    // 网格：淡横线，底线略深
    for (int i = 0; i <= kTicks; ++i) {
        const float y = std::round(p.Bottom() - p.h * static_cast<float>(i) / kTicks) + 0.5f;
        painter.DrawLine({p.x, y}, {p.Right(), y}, Fade(i == 0 ? base : grid, alpha), 1.0f);
    }
    const float ha = kit::Saturate(ha_.x);

    if (n > 0 && kind_ == ChartKind::Area) {
        // 曲线采样（与 CurveY 同一插值）
        std::vector<lg::Point> pts;
        const int per = 12;
        pts.reserve(static_cast<size_t>(std::max(1, n - 1) * per + 3));
        if (n == 1) {
            pts.push_back({p.x, CurveY(0.0f)});
            pts.push_back({p.Right(), CurveY(0.0f)});
        } else {
            for (int k = 0; k + 1 < n; ++k)
                for (int j = 0; j < per; ++j) {
                    const float u = static_cast<float>(k) + static_cast<float>(j) / per;
                    pts.push_back({XAt(u), CurveY(u)});
                }
            pts.push_back({XAt(static_cast<float>(n - 1)), CurveY(static_cast<float>(n - 1))});
        }
        const size_t line_n = pts.size();
        // 液体：液面 → 底渐隐
        std::vector<lg::Point> poly(pts);
        poly.push_back({pts.back().x, p.Bottom()});
        poly.push_back({pts.front().x, p.Bottom()});
        float top = p.Bottom();
        for (size_t i = 0; i < line_n; ++i) top = std::min(top, pts[i].y);
        painter.FillPolygonLinear(poly.data(), static_cast<int>(poly.size()), Fade(accent, (dark ? 0.36f : 0.26f) * alpha),
                                  Fade(accent, 0.0f), top, p.Bottom());
        // 线：下面一层柔光 + 实线
        painter.StrokeOpenPolyline(pts.data(), static_cast<int>(line_n), Fade(accent, 0.16f * alpha), 7.0f);
        painter.StrokeOpenPolyline(pts.data(), static_cast<int>(line_n), Fade(accent, alpha), 2.4f);

        if (ha > 0.01f) {
            const float x = XAt(hx_.x), y = CurveY(hx_.x);
            painter.DrawDashedLine({x, p.y}, {x, p.Bottom()}, Fade(dark ? lg::Color{1, 1, 1, 0.22f} : lg::Color{0.10f, 0.14f, 0.24f, 0.20f}, ha * alpha), 1.0f);
            // 珠子：先挖一圈底色（与线分开），再是实色玻璃珠
            const float r = 6.5f;
            painter.FillRoundedRect(CenterRect(x, y, r + 2.5f, r + 2.5f), r + 2.5f, Fade(Surface(theme), ha * alpha));
            const lg::Rect bead = CenterRect(x, y, r, r);
            painter.FillRoundedRect(bead, r, Fade(accent, ha * alpha));
            lg::Material mat = ResolveMaterial();
            mat.tinted = true;
            mat.color = accent;
            GlassPaint g;
            g.shape = {bead, r};
            g.material = mat;
            g.rest_height = 18.0f;
            g.dark = dark;
            g.surface = Surface(theme);
            g.alpha = ha * alpha;
            PaintGlass(painter, *this, g);
        }
    } else if (n > 0) {
        // 柱：每列一根淡玻璃管，液柱从底升到值
        const float col = p.w / static_cast<float>(n);
        const float w = std::clamp(col * 0.52f, 6.0f, 30.0f), r = w * 0.5f;
        const lg::Color well = dark ? lg::Color{1, 1, 1, 0.05f} : lg::Color{0.10f, 0.14f, 0.24f, 0.045f};
        const lg::Color spec = dark ? lg::Color{1, 1, 1, 0.06f} : lg::Color{1, 1, 1, 0.80f};
        const lg::Color shade = dark ? lg::Color{0, 0, 0, 0.35f} : lg::Color{0.10f, 0.14f, 0.24f, 0.07f};
        for (int i = 0; i < n; ++i) {
            const float x = XAt(static_cast<float>(i));
            const lg::Rect tube{x - r, p.y, w, p.h};
            const float near_hot = ha * std::max(0.0f, 1.0f - std::fabs(static_cast<float>(i) - hx_.x));
            const float dim = 1.0f - 0.42f * ha * (1.0f - near_hot);
            painter.FillRoundedRect(tube, r, Fade(well, alpha * (1.0f + near_hot)));
            painter.DrawInnerLight(tube, r, Fade(spec, alpha), Fade(shade, alpha));
            const float y = std::min(YOf(points_[static_cast<size_t>(i)].y.x), p.Bottom());
            const float h = p.Bottom() - y;
            if (h < 0.5f) continue;
            const lg::Rect liquid{x - r, y, w, h};
            const float lr = std::min(r, h * 0.5f);
            if (near_hot > 0.01f) painter.DrawGlow(liquid, lr, Fade(accent, 0.30f * near_hot * alpha), 0.8f);
            const lg::Color c = Mix(accent, white, 0.14f * near_hot);
            painter.FillRoundedRectLinear(liquid, lr, Fade(Mix(c, white, 0.20f), dim * alpha), Fade(c, dim * alpha));
            painter.DrawInnerLight(liquid, lr, Fade(lg::Color{1, 1, 1, 0.38f}, dim * alpha), Fade(lg::Color{0, 0, 0, 0.12f}, dim * alpha));
        }
    }

    // 读数气泡：一枚玻璃胶囊，跟着点滑
    if (n > 0 && ha > 0.01f) {
        const lg::Rect t = TipRect(hx_.x);
        GlassPaint g;
        g.shape = {t, 12.0f};
        g.material = ResolveMaterial();
        g.rest_height = 30.0f;
        g.dark = dark;
        g.surface = Surface(theme);
        g.alpha = ha * alpha;
        PaintGlass(painter, *this, g);
        if (by_key_ && FocusVisible()) DrawFocusRing(painter, t, 12.0f, 2.0f);
    }

    PaintText(painter, theme, false);
}

}  // namespace lg
