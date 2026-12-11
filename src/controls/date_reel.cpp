// date_reel.cpp —— 日期时间滚轮。几何、拖动、甩动、落位、拉长、滚轮、进场照抄 glass-date-reel.tsx 的 DATE_REEL 与
// Reels.step / draw；数值量自 Arc UI，不要随手调。
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include "lg/Type.h"
#include "lg/DateReel.h"
#include "lg/GlassPaint.h"
#include "lg/Core.h"
#include <algorithm>
#include <chrono>
#include <cmath>

namespace lg {

namespace {
constexpr float kRow = 36.0f;
constexpr float kAngle = 20.0f * 3.14159265f / 180.0f;
constexpr float kRadius = 3.36f;
constexpr float kDepth = 4.0f;
constexpr float kFade = 1.5f;
constexpr float kDragPx = 42.0f;
constexpr float kFriction = 3.0f;
constexpr float kSpringW = 17.5f, kSpringZ = 1.04f;
constexpr float kSetW = 12.75f, kSetZ = 1.04f;
constexpr float kStretchLimit = 3.0f, kStretchResistance = 0.5f;
constexpr float kWheelPx = 60.0f;
constexpr float kWheelW = 52.5f, kWheelZ = 1.18f;
constexpr float kStagger = 0.07f;
constexpr int kIntroRows = 6;
constexpr float kRevealTime = 0.36f, kRevealTurn = 0.12f;
constexpr float kText = type::kSubtitle;     // text-lg
constexpr float kPadX = 8.0f;      // px-2
constexpr float kHeight = 2.0f * kRadius * kRow;
constexpr float kWheelNotchPx = 100.0f;   // 浏览器一格滚轮的 deltaY

int Mod(int a, int n) { return ((a % n) + n) % n; }
float RubberBand(float offset, float limit, float resistance) {
    if (!(limit > 0.0f)) return 0.0f;
    const float s = offset < 0.0f ? -1.0f : 1.0f;
    return s * limit * (1.0f - 1.0f / ((std::fabs(offset) * resistance) / limit + 1.0f));
}
int DaysIn(int year, int month) {
    static const int d[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (month == 2) return (year % 4 == 0 && (year % 100 != 0 || year % 400 == 0)) ? 29 : 28;
    return d[std::clamp(month, 1, 12) - 1];
}
// 网站 cubic-bezier(.22,1,.36,1)
float EaseReveal(float x) {
    x = std::clamp(x, 0.0f, 1.0f);
    auto bx = [](float t) { return 3.0f * (1 - t) * (1 - t) * t * 0.22f + 3.0f * (1 - t) * t * t * 0.36f + t * t * t; };
    auto by = [](float t) { return 3.0f * (1 - t) * (1 - t) * t * 1.0f + 3.0f * (1 - t) * t * t * 1.0f + t * t * t; };
    float lo = 0.0f, hi = 1.0f, t = x;
    for (int i = 0; i < 22; ++i) {
        t = (lo + hi) * 0.5f;
        if (bx(t) < x) lo = t;
        else hi = t;
    }
    return by(t);
}
// 解析弹簧（ζ ≥ 1 按临界阻尼解，与 engine.ts stepSpring 一致）。
bool StepSpring(float& x, float& v, float target, float omega, float zeta, float dt) {
    const float d = x - target;
    if (zeta >= 0.9995f) {
        // 过阻尼：两个实根
        if (zeta > 1.0005f) {
            const float q = std::sqrt(zeta * zeta - 1.0f);
            const float r1 = -omega * (zeta - q), r2 = -omega * (zeta + q);
            const float c1 = (v - r2 * d) / (r1 - r2), c2 = d - c1;
            const float e1 = std::exp(r1 * dt), e2 = std::exp(r2 * dt);
            x = target + c1 * e1 + c2 * e2;
            v = c1 * r1 * e1 + c2 * r2 * e2;
        } else {
            const float b = v + omega * d;
            const float e = std::exp(-omega * dt);
            x = target + (d + b * dt) * e;
            v = (v - omega * b * dt) * e;
        }
    } else {
        kit::Spring s{x, v};
        s.Step(target, {omega, zeta}, dt);
        x = s.x;
        v = s.v;
    }
    if (std::fabs(x - target) < 0.001f && std::fabs(v) < 0.01f) {
        x = target;
        v = 0.0f;
        return false;
    }
    return true;
}
const wchar_t* kMonths[12] = {L"Jan", L"Feb", L"Mar", L"Apr", L"May", L"Jun", L"Jul", L"Aug", L"Sep", L"Oct", L"Nov", L"Dec"};
}  // namespace

DateTime DateTime::Now() noexcept {
    SYSTEMTIME st;
    GetLocalTime(&st);
    return {st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute};
}

double DateReel::Now() {
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}

DateReel::DateReel() {
    const DateTime now = DateTime::Now();
    year_first_ = now.year - 100;
    year_last_ = now.year + 20;
    value_ = now;
    Build();
}

// ---- 设置 ----

DateReel& DateReel::Mode(DateReelMode mode) {
    mode_ = mode;
    Build();
    RelayoutParent();
    return *this;
}

DateReel& DateReel::MinuteStep(int step) {
    minute_step_ = std::max(1, step);
    Build();
    return *this;
}

DateReel& DateReel::HourCycle(int cycle) {
    hour_cycle_ = cycle == 24 ? 24 : 12;
    Build();
    RelayoutParent();
    return *this;
}

DateReel& DateReel::Years(int first, int last) {
    year_first_ = std::min(first, last);
    year_last_ = std::max(first, last);
    Build();
    RelayoutParent();
    return *this;
}

DateReel& DateReel::DefaultValue(const DateTime& value) {
    value_ = value;
    Build();
    return *this;
}

DateReel& DateReel::Value(const DateTime& value) {
    Apply(value, false, true);
    return *this;
}

// ---- 滚筒 ----

DateReel::Spec DateReel::SpecOf(Type type) const {
    switch (type) {
    case Type::Month: return {type, 1, 12, 1, true};
    case Type::Day: return {type, 1, DaysIn(value_.year, value_.month), 1, true};
    case Type::Year: return {type, year_first_, year_last_ - year_first_ + 1, 1, false};
    case Type::Hour: return hour_cycle_ == 12 ? Spec{type, 1, 12, 1, true} : Spec{type, 0, 24, 1, true};
    case Type::Minute: return {type, 0, 59 / minute_step_ + 1, minute_step_, true};
    case Type::DayPeriod: return {type, 0, 2, 1, false};
    }
    return {type};
}

std::wstring DateReel::LabelOf(const Spec& s, int v) const {
    wchar_t buf[16];
    switch (s.type) {
    case Type::Month: return kMonths[std::clamp(v, 1, 12) - 1];
    case Type::DayPeriod: return v ? L"PM" : L"AM";
    case Type::Minute: swprintf(buf, 16, L"%02d", v); return buf;
    case Type::Hour:
        if (s.min == 0) {
            swprintf(buf, 16, L"%02d", v);
            return buf;
        }
        return std::to_wstring(v);
    default: return std::to_wstring(v);
    }
}

int DateReel::ValueAt(const Spec& s, int i) {
    return s.min + (s.cyclic ? Mod(i, s.count) : std::clamp(i, 0, s.count - 1)) * s.step;
}

int DateReel::FieldOf(Type type) const {
    switch (type) {
    case Type::Month: return value_.month;
    case Type::Day: return value_.day;
    case Type::Year: return value_.year;
    case Type::Hour: return hour_cycle_ == 12 ? (value_.hour % 12 == 0 ? 12 : value_.hour % 12) : value_.hour;
    case Type::Minute: return value_.minute;
    case Type::DayPeriod: return value_.hour >= 12 ? 1 : 0;
    }
    return 0;
}

void DateReel::Build() {
    std::vector<Type> types;
    if (mode_ != DateReelMode::Time) types = {Type::Month, Type::Day, Type::Year};
    if (mode_ != DateReelMode::Date) {
        types.push_back(Type::Hour);
        types.push_back(Type::Minute);
        if (hour_cycle_ == 12) types.push_back(Type::DayPeriod);
    }
    reels_.clear();
    reels_.resize(types.size());
    for (size_t i = 0; i < types.size(); ++i) {
        Reel& r = reels_[i];
        r.spec = SpecOf(types[i]);
        const int raw = Index(r.spec, FieldOf(types[i]));
        const int at = r.spec.cyclic ? raw : std::clamp(raw, 0, r.spec.count - 1);
        r.pos = r.sx = r.wheel_target = static_cast<float>(at);
        r.target = at;
        r.value = FieldOf(types[i]);
    }
    focus_reel_ = std::min(focus_reel_, static_cast<int>(reels_.size()) - 1);
    Invalidate();
}

DateTime DateReel::Compose(Type type, int v) const {
    DateTime d = value_;
    int hour12 = FieldOf(Type::Hour), period = FieldOf(Type::DayPeriod);
    switch (type) {
    case Type::Month: d.month = v; break;
    case Type::Day: d.day = v; break;
    case Type::Year: d.year = v; break;
    case Type::Hour:
        if (hour_cycle_ == 12) hour12 = v;
        else d.hour = v;
        break;
    case Type::Minute: d.minute = v; break;
    case Type::DayPeriod: period = v; break;
    }
    if (hour_cycle_ == 12) d.hour = hour12 % 12 + (period ? 12 : 0);
    d.day = std::min(d.day, DaysIn(d.year, d.month));   // 月份变短时日子跟着收
    return d;
}

// 外部（按键、Value、月份让日子变短）改了值：滚筒按较短的方向转过去，一个接一个。
void DateReel::Apply(const DateTime& next, bool fast, bool notify) {
    DateTime v = next;
    v.month = std::clamp(v.month, 1, 12);
    v.day = std::clamp(v.day, 1, DaysIn(v.year, v.month));
    v.hour = std::clamp(v.hour, 0, 23);
    v.minute = std::clamp(v.minute, 0, 59);
    const bool changed = !(v == value_);
    value_ = v;
    int order = 0;
    for (Reel& r : reels_) {
        // 日子的个数随月份变
        const Spec spec = SpecOf(r.spec.type);
        if (spec.count != r.spec.count) {
            const bool resting = r.motion == Motion::Rest;
            r.spec = spec;
            if (resting) {
                const int at = Mod(r.target, spec.count);
                r.pos = r.sx = static_cast<float>(at);
                r.target = at;
            }
        }
        const int field = FieldOf(r.spec.type);
        const int want = r.spec.cyclic ? Mod(Index(r.spec, field), r.spec.count) : std::clamp(Index(r.spec, field), 0, r.spec.count - 1);
        const int current = r.spec.cyclic ? Mod(r.target, r.spec.count) : r.target;
        r.value = field;
        if (want == current || r.motion == Motion::Drag) continue;
        int to = want;
        if (r.spec.cyclic) {
            const int n = r.spec.count;
            int d = Mod(want - current, n);
            if (d > n / 2) d -= n;
            to = r.target + d;
        }
        Settle(r, to, false, order * kStagger, fast);
        ++order;
    }
    if (changed && notify && change_) change_(value_);
    Animate();
}

void DateReel::Settle(Reel& r, int target, bool commit, float wait, bool fast) {
    r.target = target;
    r.omega = fast ? kSpringW : kSetW;
    r.zeta = fast ? kSpringZ : kSetZ;
    r.commit = commit;
    r.wait = MotionScale() <= 0.0f ? 0.0f : wait;
    r.motion = Motion::Spring;
    r.sx = r.pos;
    Animate();
}

int DateReel::Land(const Reel& r, float at) const {
    const int i = static_cast<int>(std::lround(at));
    return r.spec.cyclic ? i : std::clamp(i, 0, r.spec.count - 1);
}

bool DateReel::Step(Reel& r, float dt) {
    if (r.motion == Motion::Rest || r.motion == Motion::Drag) return false;
    if (r.wait > 0.0f) {
        r.wait -= dt;
        return true;
    }
    if (MotionScale() <= 0.0f) {
        r.pos = static_cast<float>(r.target);
        return Rest(r);
    }
    if (r.motion == Motion::Glide) {
        const float left = (r.target - r.pos) * std::exp(-r.rate * dt);
        r.pos = r.target - left;
        r.sv = r.rate * left;
        if (std::fabs(left) < 0.002f) {
            r.pos = static_cast<float>(r.target);
            return Rest(r);
        }
        return true;
    }
    if (r.motion == Motion::Wheel) {
        r.wheel_idle += dt;
        if (r.wheel_idle > 0.15f) r.wheel_target = static_cast<float>(Land(r, r.wheel_target));
        const bool moving = StepSpring(r.sx, r.sv, r.wheel_target, kWheelW, kWheelZ, dt);
        r.pos = r.sx;
        if (!moving && r.wheel_idle > 0.15f) {
            r.target = static_cast<int>(std::lround(r.wheel_target));
            return Rest(r);
        }
        return true;
    }
    const bool moving = StepSpring(r.sx, r.sv, static_cast<float>(r.target), r.omega, r.zeta, dt);
    r.pos = r.sx;
    return moving || !Rest(r);
}

// 落定：位置保持在小范围内；若是用户转到这里的，把这一项交出去。
bool DateReel::Rest(Reel& r) {
    r.motion = Motion::Rest;
    r.sv = 0.0f;
    if (r.spec.cyclic) {
        const int wrapped = Mod(r.target, r.spec.count);
        r.pos += static_cast<float>(wrapped - r.target);
        r.target = wrapped;
    }
    r.sx = r.pos;
    if (r.commit) {
        r.commit = false;
        const int v = ValueAt(r.spec, r.target);
        if (v != r.value) {
            r.value = v;
            Apply(Compose(r.spec.type, v), true, true);
        }
    }
    return false;
}

bool DateReel::OnAnimate(float dt) {
    const bool base = ControlOf::OnAnimate(dt);
    dt = std::min(0.05f, std::max(0.0f, dt));
    bool moving = false;
    for (Reel& r : reels_) moving = Step(r, dt) || moving;
    if (intro_state_ == 1) {
        intro_t_ += dt;
        bool turning = false;
        for (const Reel& r : reels_) turning = turning || r.motion != Motion::Rest;
        if (!turning && intro_t_ > kRevealTime + kStagger * reels_.size() + 0.05f) {
            // 进场的滚筒都停稳：把初始值交出去（网站在第一个滚筒落定后才有值）。
            intro_state_ = 2;
            if (change_) change_(value_);
        }
        moving = true;
    }
    Invalidate();
    return base || moving;
}

// ---- 布局 ----

lg::Size DateReel::Measure(lg::Size, const lg::Theme&) {
    float x = 0.0f;
    for (Reel& r : reels_) {
        // 和最宽的一项一样宽（font-medium）
        float w = 0.0f;
        const int n = std::min(r.spec.count, 400);
        for (int i = 0; i < n; ++i) {
            probe_.Set(LabelOf(r.spec, r.spec.min + i * r.spec.step), kText, 500);
            w = std::max(w, probe_.Size().w);
        }
        r.x = x;
        r.w = w + kPadX * 2.0f;
        x += r.w;
    }
    width_ = x;
    return {x, std::ceil(kHeight)};
}

int DateReel::ReelAt(float x) const {
    for (size_t i = 0; i < reels_.size(); ++i) {
        if (x >= reels_[i].x && x < reels_[i].x + reels_[i].w) return static_cast<int>(i);
    }
    return x < 0.0f ? 0 : static_cast<int>(reels_.size()) - 1;
}

// ---- 指针 ----

void DateReel::OnMouseDown(lg::Point local, uint32_t) {
    if (!Enabled() || reels_.empty()) return;
    const int i = ReelAt(local.x);
    focus_reel_ = i;
    Focus();
    Reel& r = reels_[static_cast<size_t>(i)];
    // 转动中被抓住的滚筒停在原地。
    drag_ = i;
    r.motion = Motion::Drag;
    r.wait = 0.0f;
    r.y0 = local.y;
    r.pos0 = r.pos;
    r.moved = 0.0f;
    r.samples.clear();
    r.samples.push_back({Now(), local.y});
    Animate();
}

void DateReel::OnMouseMove(lg::Point local, uint32_t) {
    hover_ = ReelAt(local.x);
    if (drag_ < 0) return;
    Reel& r = reels_[static_cast<size_t>(drag_)];
    r.moved = std::max(r.moved, std::fabs(local.y - r.y0));
    r.samples.push_back({Now(), local.y});
    if (r.samples.size() > 8) r.samples.erase(r.samples.begin());
    // 手指下的一行弧长转一行：滚筒表面跟着手指走。
    const float raw = r.pos0 - (local.y - r.y0) / kDragPx;
    const float last = static_cast<float>(r.spec.count - 1);
    r.pos = r.spec.cyclic ? raw
            : raw < 0.0f  ? -RubberBand(-raw, kStretchLimit, kStretchResistance)
            : raw > last  ? last + RubberBand(raw - last, kStretchLimit, kStretchResistance)
                          : raw;
    Invalidate();
}

void DateReel::OnMouseUp(lg::Point local, uint32_t) {
    if (drag_ < 0) return;
    Reel& r = reels_[static_cast<size_t>(drag_)];
    drag_ = -1;
    // 轻点横带以外：把点到的那一项转进来。
    if (r.moved < 4.0f) {
        const float R = kRadius * kRow;
        const float y = std::clamp((local.y - kHeight * 0.5f) / R, -1.0f, 1.0f);
        const float rows = std::asin(y) / kAngle;
        Settle(r, Land(r, r.pos + rows), true, 0.0f, true);
        return;
    }
    // 手指最后 60 ms 的速度（每秒几项）：停住了就没有。
    const double now = Now();
    const Sample* first = nullptr;
    const Sample* end = nullptr;
    for (const Sample& s : r.samples) {
        if (now - s.t < 0.06) {
            if (!first) first = &s;
            end = &s;
        }
    }
    const float span = first && end ? static_cast<float>(end->t - first->t) : 0.0f;
    const float v = span > 0.004f ? -((end->y - first->y) / kDragPx) / span : 0.0f;
    r.sv = v;
    const bool past = !r.spec.cyclic && (r.pos < 0.0f || r.pos > r.spec.count - 1);
    if (!past && std::fabs(v) > 0.5f) {
        // 甩动：按摩擦滑行，落在它到达的那一项；滑行稍作调整让它恰好停在那里。
        const int target = Land(r, r.pos + v / kFriction);
        const float rate = v / (target - r.pos);
        if (rate > 1.0f && rate < 8.0f) {
            r.target = target;
            r.rate = rate;
            r.motion = Motion::Glide;
            r.commit = true;
            r.wait = 0.0f;
            Animate();
            return;
        }
        Settle(r, target, true, 0.0f, true);
        r.sv = v;
        return;
    }
    Settle(r, Land(r, r.pos), true, 0.0f, true);
}

void DateReel::OnMouseLeave() {
    ControlOf::OnMouseLeave();
    hover_ = -1;
}

bool DateReel::OnWheel(float delta) {
    if (!Enabled() || hover_ < 0 || hover_ >= static_cast<int>(reels_.size())) return false;
    Reel& r = reels_[static_cast<size_t>(hover_)];
    const float dy = -delta * kWheelNotchPx;   // 向下滚 = 后面的项
    if (r.motion != Motion::Wheel) {
        r.wheel_target = r.motion == Motion::Rest ? static_cast<float>(r.target) : r.pos;
        r.sx = r.pos;
    }
    r.motion = Motion::Wheel;
    r.commit = true;
    r.wait = 0.0f;
    r.wheel_idle = 0.0f;
    r.wheel_target += dy / kWheelPx;
    if (!r.spec.cyclic) r.wheel_target = std::clamp(r.wheel_target, 0.0f, static_cast<float>(r.spec.count - 1));
    Animate();
    return true;
}

// ---- 键盘 ----

bool DateReel::OnKey(uint32_t vk) {
    if (!Enabled() || reels_.empty()) return false;
    key_at_ = Now();
    if (vk == VK_LEFT || vk == VK_RIGHT) {
        const int n = static_cast<int>(reels_.size());
        focus_reel_ = std::clamp(focus_reel_ + (vk == VK_RIGHT ? 1 : -1), 0, n - 1);
        Invalidate();
        return true;
    }
    Reel& r = reels_[static_cast<size_t>(focus_reel_)];
    const Spec& s = r.spec;
    const int at = Index(s, FieldOf(s.type));
    int by = 0;
    int to = at;
    bool set = false;
    if (vk == VK_UP) by = 1;
    else if (vk == VK_DOWN) by = -1;
    else if (vk == VK_PRIOR) by = s.type == Type::Year ? 5 : s.step > 1 ? 3 : 1;
    else if (vk == VK_NEXT) by = s.type == Type::Year ? -5 : s.step > 1 ? -3 : -1;
    if (by != 0) {
        to = s.cyclic ? at + by : std::clamp(at + by, 0, s.count - 1);
        set = true;
    } else if (vk == VK_HOME || vk == VK_END) {
        to = vk == VK_HOME ? 0 : s.count - 1;
        set = true;
    }
    if (!set) return false;
    Apply(Compose(s.type, ValueAt(s, to)), true, true);
    return true;
}

// ---- 绘制 ----

void DateReel::Prepare(lg::Painter& painter, const lg::Theme& theme) { Paint(painter, theme, true); }

void DateReel::Draw(lg::Painter& painter, const lg::Theme& theme) {
    // 第一次画出来时进场：每个滚筒从 6 行之前（有两端的从另一端）转进来，一个接一个，同时淡入。
    if (intro_state_ == 0) {
        if (!intro_ || MotionScale() <= 0.0f) {
            intro_state_ = 2;
        } else {
            int order = 0;
            for (Reel& r : reels_) {
                const int to = r.target;
                int from = to - kIntroRows - order;
                if (!r.spec.cyclic && from < 0) {
                    from = to + kIntroRows + order < r.spec.count ? to + kIntroRows + order
                           : to == 0                               ? std::min(r.spec.count - 1, 1)
                                                                   : 0;
                }
                r.pos = r.sx = static_cast<float>(from);
                r.motion = Motion::Glide;
                r.rate = kFriction;
                r.wait = order * kStagger + kRevealTurn;
                r.commit = false;
                ++order;
            }
            intro_state_ = 1;
            intro_t_ = 0.0f;
            Animate();
        }
    }
    Paint(painter, theme, false);
}

void DateReel::Paint(lg::Painter& painter, const lg::Theme& theme, bool prepare) {
    const PageColors page = PageOf(*this, theme);
    const bool dark = page.dark;
    const lg::Rect& a = AbsoluteBounds();
    const float R = kRadius * kRow, D = kDepth * R;
    const float cy = a.y + kHeight * 0.5f;
    const lg::Rect band{a.x, cy - kRow * 0.5f, a.w, kRow};
    if (!prepare) {
        if (!Enabled()) painter.PushOpacity(0.5f);
        // 横带：所有滚筒共用的一条平的底色（rounded-xl，black/5 · white/10）
        painter.FillRoundedRect(band, 12.0f, dark ? lg::Color{1, 1, 1, 0.1f} : lg::Color{0, 0, 0, 0.05f});
    }
    const lg::Color drum_c = dark ? neutral::k400 : neutral::k500;
    const lg::Color lens_c = dark ? lg::Color{1, 1, 1, 1} : neutral::k900;
    int order = 0;
    for (Reel& r : reels_) {
        // 进场淡入（每个晚 70 ms）
        float reveal = 1.0f;
        if (intro_state_ == 0) reveal = 0.0f;
        else if (intro_state_ == 1) reveal = EaseReveal((intro_t_ - order * kStagger) / kRevealTime);
        ++order;
        if (reveal <= 0.001f) continue;
        const float x0 = a.x + r.x + kPadX, w = r.w - kPadX * 2.0f;
        const int base = static_cast<int>(std::lround(r.pos));
        for (int pass = 0; pass < 2; ++pass) {
            const bool lens = pass == 1;
            if (lens && !prepare) painter.PushClip({x0, band.y, w, band.h});
            for (int k = -kSide; k <= kSide; ++k) {
                const int i = base + k;
                const int slot = Mod(i, kNodes);
                const float off = static_cast<float>(i) - r.pos;
                const float theta = off * kAngle;
                const bool inside = r.spec.cyclic || (i >= 0 && i < r.spec.count);
                if (!inside || std::fabs(theta) >= 1.5707963f - 1e-3f) continue;
                const float c = std::cos(theta);
                const float p = D / (D + R * (1.0f - c));
                const float y = R * std::sin(theta);
                const float alpha = (lens ? 1.0f : std::pow(c, kFade)) * reveal;
                if (lens && std::fabs(y) > kRow) continue;   // 横带里看不到
                TextRun& run = lens ? r.lens[static_cast<size_t>(slot)] : r.drum[static_cast<size_t>(slot)];
                run.Set(LabelOf(r.spec, ValueAt(r.spec, i)), kText, lens ? 500 : 400);
                const lg::Size ts = run.Size();
                const lg::Point mid{x0 + w * 0.5f, cy + y};
                const lg::Point o{mid.x - ts.w * 0.5f, mid.y - ts.h * 0.5f};
                // 变换按 0.01 取整：LumaText 按当前缩放栅格化，Prepare 与 Draw 须压同样的变换。
                const float sx = std::round(p * 100.0f) / 100.0f, sy = std::max(0.01f, std::round(p * c * 100.0f) / 100.0f);
                painter.PushScale(mid, sx, sy);
                const lg::Color col = lens ? lens_c : drum_c;
                if (prepare) run.Prepare(painter, o, {col.r, col.g, col.b, col.a * alpha}, page.stage);
                else run.Draw(painter, o, {col.r, col.g, col.b, col.a * alpha}, page.stage);
                painter.PopTransform();
            }
            if (lens && !prepare) painter.PopClip();
        }
    }
    if (!prepare) {
        // 焦点环：键盘聚焦的那个滚筒（rounded-xl ring-2 #3291FF）
        if (FocusVisible() && focus_reel_ >= 0 && focus_reel_ < static_cast<int>(reels_.size())) {
            const Reel& r = reels_[static_cast<size_t>(focus_reel_)];
            DrawFocusRing(painter, {a.x + r.x, a.y, r.w, kHeight}, 12.0f);
        }
        if (!Enabled()) painter.PopOpacity();
    }
}

}  // namespace lg
