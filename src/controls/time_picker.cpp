// time_picker.cpp —— 表盘时间选择器：磨砂面板 + 读数（清透珠）+ 上下午（实色珠）+ 微凹表盘上沿圆周流动的强调色液珠。
#include "lg/TimePicker.h"
#include "lg/Type.h"
#include "lg/Core.h"
#include "pane_glass.h"
#include <algorithm>
#include <cmath>

namespace lg {

namespace {
constexpr uint32_t kVkEnter = 0x0D, kVkLeft = 0x25, kVkUp = 0x26, kVkRight = 0x27, kVkDown = 0x28;
constexpr uint32_t kVkA = 0x41, kVkP = 0x50;
constexpr float kW = 296.0f, kH = 356.0f, kPad = 18.0f;
constexpr float kBoxW = 84.0f, kBoxH = 56.0f, kColonW = 20.0f;
constexpr float kDisc = 120.0f;       // 表盘半径
constexpr float kBead = 20.0f;        // 液珠半径
constexpr float kPi = 3.14159265f;
constexpr kit::SpringParam kHead{19.0f, 0.62f};   // 前头：先到，到了还晃一下
constexpr kit::SpringParam kTail{8.5f, 0.92f};    // 尾巴：落在后面，被拉成液柱再融回
constexpr kit::SpringParam kDrag{30.0f, 0.95f};   // 拖动中紧跟指针
constexpr kit::SpringParam kFace{11.0f, 0.95f};   // 换盘
constexpr kit::SpringParam kBox{16.0f, 0.68f};    // 读数下的清透珠
constexpr kit::SpringParam kPeriod{16.0f, 0.62f};

lg::Color Fade(lg::Color c, float a) noexcept {
    c.a *= a;
    return c;
}
lg::Color Mix(lg::Color a, lg::Color b, float t) noexcept {
    return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t, a.a + (b.a - a.a) * t};
}
// 角度差折到 (-180, 180]。
float Wrap(float d) noexcept {
    d = std::fmod(d, 360.0f);
    if (d > 180.0f) d -= 360.0f;
    if (d <= -180.0f) d += 360.0f;
    return d;
}
lg::Point OnRing(lg::Point c, float deg, float r) noexcept {
    const float a = deg * kPi / 180.0f;
    return {c.x + r * std::sin(a), c.y - r * std::cos(a)};
}
std::wstring Two(int v) {
    wchar_t b[8];
    b[0] = static_cast<wchar_t>(L'0' + (v / 10) % 10);
    b[1] = static_cast<wchar_t>(L'0' + v % 10);
    b[2] = 0;
    return b;
}
}  // namespace

TimePicker::TimePicker(int hour, int minute) {
    hour_ = std::clamp(hour, 0, 23);
    minute_ = std::clamp(minute, 0, 59);
}

TimePicker& TimePicker::Time(int hour, int minute) {
    Commit(std::clamp(hour, 0, 23), std::clamp(minute, 0, 59), false);
    AimHead(false);
    return *this;
}

TimePicker& TimePicker::HourCycle(int cycle) {
    cycle_ = cycle == 24 ? 24 : 12;
    placed_ = false;
    Invalidate();
    return *this;
}

TimePicker& TimePicker::MinuteStep(int step) {
    step_ = std::clamp(step, 1, 30);
    return *this;
}

TimePicker& TimePicker::AccentColor(lg::Color color) {
    accent_ = color;
    Invalidate();
    return *this;
}

TimePicker& TimePicker::EditMinutes(bool minutes) {
    const int f = minutes ? 1 : 0;
    if (f == field_) return *this;
    field_ = f;
    AimHead(false);
    NotifyAutomation(rt::AutomationChange::Selection);
    return *this;
}

std::wstring TimePicker::AutomationName() const {
    return accessible_name_.empty() ? std::wstring(field_ ? L"Minute" : L"Hour") : accessible_name_;
}

std::wstring TimePicker::AutomationValue() const {
    if (cycle_ == 24) return Two(hour_) + L":" + Two(minute_);
    const int h12 = hour_ % 12 == 0 ? 12 : hour_ % 12;
    return std::to_wstring(h12) + L":" + Two(minute_) + (hour_ >= 12 ? L" PM" : L" AM");
}

// ---- 几何（相对控件）----
lg::Rect TimePicker::HourBox() const {
    const float x0 = cycle_ == 12 ? kPad + 4.0f : (kW - (kBoxW * 2.0f + kColonW)) * 0.5f;
    return {x0, kPad + 2.0f, kBoxW, kBoxH};
}
lg::Rect TimePicker::MinuteBox() const {
    const lg::Rect h = HourBox();
    return {h.x + kBoxW + kColonW, h.y, kBoxW, kBoxH};
}
lg::Rect TimePicker::PeriodBox(bool pm) const {
    return {kW - kPad - 54.0f, kPad + 2.0f + (pm ? 29.0f : 0.0f), 54.0f, 27.0f};
}
lg::Point TimePicker::DialCenter() const { return {kW * 0.5f, kPad + kBoxH + 18.0f + kDisc}; }

lg::Size TimePicker::Measure(lg::Size available, const lg::Theme&) {
    (void)available;   // 表盘不缩放：固定尺寸（父级给得更窄时由父级裁切 / 滚动）
    return {kW, kH};
}

TimePicker::Zone TimePicker::ZoneAt(lg::Point p) const {
    auto in = [&](const lg::Rect& r) { return p.x >= r.x && p.x <= r.Right() && p.y >= r.y && p.y <= r.Bottom(); };
    if (in(HourBox())) return Zone::Hour;
    if (in(MinuteBox())) return Zone::Minute;
    if (cycle_ == 12 && in(PeriodBox(false))) return Zone::Am;
    if (cycle_ == 12 && in(PeriodBox(true))) return Zone::Pm;
    const lg::Point c = DialCenter();
    if (std::hypot(p.x - c.x, p.y - c.y) <= kDisc) return Zone::Dial;
    return Zone::None;
}

lg::CursorShape TimePicker::CursorAt(lg::Point local) const {
    return ZoneAt(local) == Zone::None ? lg::CursorShape::Arrow : lg::CursorShape::Hand;
}

float TimePicker::TargetAngle() const {
    if (field_ == 1) return static_cast<float>(minute_) * 6.0f;
    return static_cast<float>(hour_ % 12) * 30.0f;
}

float TimePicker::TargetRadius() const {
    if (field_ == 0 && cycle_ == 24 && hour_ >= 12) return InnerR();
    return OuterR();
}

void TimePicker::Label(int face, int i, std::wstring& out, float& radius) const {
    if (face == 1) {
        out = Two(i * 5);
        radius = OuterR();
        return;
    }
    if (cycle_ == 12) {
        out = std::to_wstring(i == 0 ? 12 : i);
        radius = OuterR();
        return;
    }
    out = i < 12 ? (i == 0 ? std::wstring(L"00") : std::to_wstring(i)) : std::to_wstring(i);
    radius = i < 12 ? OuterR() : InnerR();
}

// ---- 值 ----
void TimePicker::Commit(int hour, int minute, bool notify) {
    if (hour == hour_ && minute == minute_) return;
    hour_ = hour;
    minute_ = minute;
    Animate();
    Invalidate();
    NotifyAutomation(rt::AutomationChange::Value);
    if (notify && change_) change_(hour_, minute_);
}

void TimePicker::AimHead(bool snap) {
    // 液珠去当前一组的值：沿最短的方向绕圆周。
    if (!placed_ || snap) {
        const float a = TargetAngle();
        head_.Snap(a);
        tail_.Snap(a);
        radius_.Snap(TargetRadius());
        placed_ = true;
    }
    Animate();
    Invalidate();
}

void TimePicker::PickAt(lg::Point local, bool final_pick) {
    const lg::Point c = DialCenter();
    const float vx = local.x - c.x, vy = local.y - c.y;
    const float dist = std::hypot(vx, vy);
    float deg = std::atan2(vx, -vy) * 180.0f / kPi;
    if (deg < 0.0f) deg += 360.0f;
    // 拖动中的连续角度（相对液珠当前角度绕最短方向）
    drag_angle_ = head_.x + Wrap(deg - head_.x);
    int h = hour_, m = minute_;
    if (field_ == 0) {
        const int p = static_cast<int>(std::lround(deg / 30.0f)) % 12;
        if (cycle_ == 24) h = p + (dist < (OuterR() + InnerR()) * 0.5f ? 12 : 0);
        else h = p + (hour_ >= 12 ? 12 : 0);
    } else {
        int v = static_cast<int>(std::lround(deg / 6.0f)) % 60;
        v = (static_cast<int>(std::lround(static_cast<float>(v) / step_)) * step_) % 60;
        m = v;
    }
    Commit(h, m, true);
    if (final_pick) dragging_ = false;
    Animate();
}

// ---- 指针 / 键盘 ----
void TimePicker::OnMouseDown(lg::Point local, uint32_t) {
    if (!Enabled()) return;
    pointer_ = local;
    down_ = ZoneAt(local);
    if (down_ == Zone::Dial) {
        dragging_ = true;
        const lg::Point c = DialCenter();
        BeginPress(local, {absolute_.x + c.x - kDisc, absolute_.y + c.y - kDisc, kDisc * 2.0f, kDisc * 2.0f}, false);
        PickAt(local, false);
    } else if (down_ != Zone::None) {
        const lg::Rect r = down_ == Zone::Hour ? HourBox() : down_ == Zone::Minute ? MinuteBox() : PeriodBox(down_ == Zone::Pm);
        BeginPress(local, {absolute_.x + r.x, absolute_.y + r.y, r.w, r.h}, true);
    }
    Animate();
}

void TimePicker::OnMouseMove(lg::Point local, uint32_t buttons) {
    GlassOf::OnMouseMove(local, buttons);
    if (dragging_) {
        PickAt(local, false);
        return;
    }
    const Zone z = ZoneAt(local);
    if (z != hot_) {
        hot_ = z;
        Invalidate();
    }
}

void TimePicker::OnMouseUp(lg::Point local, uint32_t) {
    const Zone was = down_;
    down_ = Zone::None;
    if (pressed_) EndPress();
    if (was == Zone::Dial && dragging_) {
        PickAt(local, true);
        if (field_ == 0 && auto_advance_) EditMinutes(true);
    } else if (was != Zone::None && ZoneAt(local) == was) {
        switch (was) {
        case Zone::Hour: EditMinutes(false); break;
        case Zone::Minute: EditMinutes(true); break;
        case Zone::Am: Commit(hour_ % 12, minute_, true); break;
        case Zone::Pm: Commit(hour_ % 12 + 12, minute_, true); break;
        default: break;
        }
    }
    dragging_ = false;
    Animate();
}

void TimePicker::OnMouseLeave() {
    GlassOf::OnMouseLeave();
    hot_ = Zone::None;
    Invalidate();
}

bool TimePicker::OnKey(uint32_t vk) {
    if (!Enabled()) return false;
    switch (vk) {
    case kVkUp:
    case kVkDown: {
        const int d = vk == kVkUp ? 1 : -1;
        if (field_ == 0) Commit((hour_ + d + 24) % 24, minute_, true);
        else {
            const int base = (minute_ / step_) * step_;
            const int next = d > 0 ? base + step_ : (base == minute_ ? base - step_ : base);
            Commit(hour_, (next % 60 + 60) % 60, true);
        }
        return true;
    }
    case kVkLeft: EditMinutes(false); return true;
    case kVkRight: EditMinutes(true); return true;
    case kVkEnter:
        if (field_ == 0) {
            EditMinutes(true);
            return true;
        }
        return false;
    case kVkA:
        if (cycle_ == 12) Commit(hour_ % 12, minute_, true);
        return cycle_ == 12;
    case kVkP:
        if (cycle_ == 12) Commit(hour_ % 12 + 12, minute_, true);
        return cycle_ == 12;
    default: return false;
    }
}

bool TimePicker::TickMotion(float dt) {
    bool moving = GlassOf::TickMotion(dt);
    const bool still = MotionScale() <= 0.0f;
    const float aim = dragging_ ? drag_angle_ : head_.x + Wrap(TargetAngle() - head_.x);
    const float tail_aim = tail_.x + Wrap(aim - tail_.x);
    const lg::Rect box = field_ ? MinuteBox() : HourBox();
    const float bx = box.x + box.w * 0.5f;
    if (still || !placed_) {
        head_.Snap(aim);
        tail_.Snap(aim);
        radius_.Snap(TargetRadius());
        face_.Snap(static_cast<float>(field_));
        box_x_.Snap(bx);
        period_.Snap(hour_ >= 12 ? 1.0f : 0.0f);
        placed_ = true;
        return moving;
    }
    moving = head_.Step(aim, dragging_ ? kDrag : kHead, dt) || moving;
    moving = tail_.Step(tail_aim, kTail, dt) || moving;
    moving = radius_.Step(TargetRadius(), kHead, dt) || moving;
    moving = face_.Step(static_cast<float>(field_), kFace, dt) || moving;
    moving = box_x_.Step(bx, kBox, dt) || moving;
    moving = period_.Step(hour_ >= 12 ? 1.0f : 0.0f, kPeriod, dt) || moving;
    return moving;
}

// ---- 绘制 ----
void TimePicker::Prepare(lg::Painter& painter, const lg::Theme& theme) { Paint(painter, theme, true); }
void TimePicker::Draw(lg::Painter& painter, const lg::Theme& theme) { Paint(painter, theme, false); }

void TimePicker::Paint(lg::Painter& painter, const lg::Theme& theme, bool prepare) {
    const bool dark = IsDarkTheme(theme);
    const float alpha = Enabled() ? 1.0f : 0.4f;
    const lg::Color accent = accent_.a > 0.0f ? accent_ : tokens::kAccent;
    const lg::Color ink = dark ? lg::Color{1, 1, 1, 0.9f} : neutral::k900;
    const lg::Color body = dark ? lg::Color{1, 1, 1, 0.82f} : neutral::k700;
    const lg::Color muted = dark ? neutral::k500 : neutral::k400;
    const lg::Color white{1, 1, 1, 1};
    const lg::Color back = Surface(theme);
    const float ox = absolute_.x, oy = absolute_.y;
    auto toAbs = [&](const lg::Rect& r) { return lg::Rect{ox + r.x, oy + r.y, r.w, r.h}; };
    if (!placed_) {
        const float a = TargetAngle();
        head_.Snap(a);
        tail_.Snap(a);
        radius_.Snap(TargetRadius());
        face_.Snap(static_cast<float>(field_));
        const lg::Rect box = field_ ? MinuteBox() : HourBox();
        box_x_.Snap(box.x + box.w * 0.5f);
        period_.Snap(hour_ >= 12 ? 1.0f : 0.0f);
        placed_ = true;
    }

    // 液珠几何：前头 + 尾巴沿圆周；两者分得越开尾巴越细。
    const lg::Point c = DialCenter();
    const lg::Point cabs{ox + c.x, oy + c.y};
    const float rr = radius_.x;
    const float arc = std::fabs(Wrap(head_.x - tail_.x)) * kPi / 180.0f * rr;   // 弧长
    const float sep = kit::Smooth(0.0f, kBead * 3.0f, arc);
    const float press = std::clamp(press_.x, 0.0f, 1.15f);
    const float hr = kBead * (1.0f + 0.06f * press) * (1.0f - 0.06f * sep);
    const float tr = kBead * (1.0f - 0.5f * sep);
    const lg::Point hp = OnRing(cabs, head_.x, rr);
    const lg::Point tp = OnRing(cabs, tail_.x, rr);
    const bool two = arc > 0.75f;
    auto cover = [&](lg::Point q) {
        float k = kit::Saturate(1.0f - (std::hypot(q.x - hp.x, q.y - hp.y) - (hr - 9.0f)) / 9.0f);
        if (two) k = std::max(k, kit::Saturate(1.0f - (std::hypot(q.x - tp.x, q.y - tp.y) - (tr - 9.0f)) / 9.0f) * kit::Saturate(tr / kBead));
        return k;
    };

    // 文字：读数、上下午、表盘数字、液珠里的分钟（Prepare 与 Draw 同参数）。
    const float f = std::clamp(face_.x, 0.0f, 1.0f);
    auto text = [&](TextRun& run, lg::Point at, lg::Color col) {
        if (prepare) run.Prepare(painter, at, col, back);
        else run.Draw(painter, at, col, back);
    };
    auto paint_text = [&] {
        const int h12 = hour_ % 12 == 0 ? 12 : hour_ % 12;
        hh_run_.Set(cycle_ == 24 ? Two(hour_) : Two(h12), 40.0f, type::kSemibold);
        mm_run_.Set(Two(minute_), 40.0f, type::kSemibold);
        colon_run_.Set(L":", 36.0f, type::kSemibold);
        const lg::Rect hb = toAbs(HourBox()), mb = toAbs(MinuteBox());
        // 读数下的清透珠离哪组近，哪组就是强调色
        const float bt = kit::Saturate((box_x_.x - (HourBox().x + kBoxW * 0.5f)) / (kBoxW + kColonW));
        text(hh_run_, hh_run_.CenterIn(hb), Fade(Mix(accent, ink, bt), alpha));
        text(mm_run_, mm_run_.CenterIn(mb), Fade(Mix(ink, accent, bt), alpha));
        const lg::Rect colon{hb.Right(), hb.y - 2.0f, kColonW, hb.h};
        text(colon_run_, colon_run_.CenterIn(colon), Fade(muted, alpha));
        if (cycle_ == 12) {
            am_run_.Set(L"AM", 13.0f, type::kSemibold);
            pm_run_.Set(L"PM", 13.0f, type::kSemibold);
            const float p = std::clamp(period_.x, 0.0f, 1.0f);
            text(am_run_, am_run_.CenterIn(toAbs(PeriodBox(false))), Fade(Mix(white, body, kit::Smooth(0.2f, 0.8f, p)), alpha));
            text(pm_run_, pm_run_.CenterIn(toAbs(PeriodBox(true))), Fade(Mix(body, white, kit::Smooth(0.2f, 0.8f, p)), alpha));
        }
        const bool bead_text = minute_ % 5 != 0;
        // 表盘数字：小时盘向外散开淡出，分钟盘从内收拢淡入。
        const int hours = cycle_ == 24 ? 24 : 12;
        for (int face = 0; face < 2; ++face) {
            // 先散后聚：小时盘在前半程淡出，分钟盘在后半程淡入，两盘数字不同时出现。
            const float a = face == 0 ? 1.0f - kit::Smooth(0.0f, 0.55f, f) : kit::Smooth(0.45f, 1.0f, f);
            if (a <= 0.01f) continue;
            const float scale = face == 0 ? 1.0f + 0.12f * f : 0.88f + 0.12f * f;
            const int n = face == 0 ? hours : 12;
            for (int i = 0; i < n; ++i) {
                std::wstring s;
                float r = 0.0f;
                Label(face, i, s, r);
                TextRun& run = face == 0 ? hour_runs_[static_cast<size_t>(i)] : minute_runs_[static_cast<size_t>(i)];
                const bool inner = face == 0 && i >= 12;
                run.Set(s, inner ? 13.0f : 15.0f, inner ? type::kRegular : type::kMedium);
                const lg::Point q = OnRing(cabs, static_cast<float>(i % 12) * 30.0f, r * scale);
                const lg::Color base = inner ? muted : body;
                const lg::Point at = run.CenterIn({q.x - 16.0f, q.y - 12.0f, 32.0f, 24.0f});
                // 液珠里写着这一分钟时，被它盖住的刻度数字让开（不叠字）。
                const float c = cover(q);
                const float yield = face == 1 && bead_text
                                        ? kit::Saturate((std::hypot(q.x - hp.x, q.y - hp.y) - (hr + 8.0f)) / 8.0f)
                                        : 1.0f;
                text(run, at, Fade(Mix(base, white, c), a * alpha * yield));
            }
        }
        // 分钟不在 5 的倍数上：液珠里写出这一分钟。
        if (bead_text && f > 0.01f) {
            bead_run_.Set(Two(minute_), 14.0f, type::kSemibold);
            const lg::Point at = bead_run_.CenterIn({hp.x - hr, hp.y - hr, hr * 2.0f, hr * 2.0f});
            text(bead_run_, at, Fade(white, f * alpha));
        }
    };
    if (prepare) {
        paint_text();
        return;
    }

    // 面板：磨砂玻璃（Calendar / Dialog 同一组值）。
    pane::Paint(painter, *this, absolute_, 26.0f, alpha, dark, back, ResolveMaterial(), 48.0f);

    // 读数下的清透珠
    {
        const lg::Rect hb = toAbs(HourBox());
        const float grow = kit::kHoverGrow * kBoxH * (hot_ == Zone::Hour || hot_ == Zone::Minute ? 1.0f : 0.0f);
        const lg::Rect bead = CenterRect(ox + box_x_.x, hb.y + hb.h * 0.5f, kBoxW * 0.5f + grow * 0.3f, kBoxH * 0.5f + grow * 0.2f);
        GlassPaint g;
        g.shape = {bead, 18.0f};
        g.material = ResolveMaterial();
        if (dark) {
            g.material.tinted = true;
            g.material.color = {1.0f, 1.0f, 1.0f, 0.08f};
        }
        g.rest_height = kBoxH;
        g.press = (down_ == Zone::Hour || down_ == Zone::Minute) ? press_.x : 0.0f;
        g.dark = dark;
        g.surface = back;
        g.alpha = alpha;
        FillLight(g, bead, dark);
        if (!PaintGlass(painter, *this, g)) painter.FillRoundedRect(bead, 18.0f, dark ? lg::Color{1, 1, 1, 0.08f} : lg::Color{1, 1, 1, 0.6f});
    }

    lg::Material tint = ResolveMaterial();
    tint.tinted = true;
    tint.color = accent;
    // 上下午：两枚安静的胶囊槽 + 一颗上下滑动的实色珠
    if (cycle_ == 12) {
        const lg::Rect am = toAbs(PeriodBox(false)), pm = toAbs(PeriodBox(true));
        const lg::Rect slot{am.x, am.y, am.w, pm.Bottom() - am.y};
        painter.FillRoundedRect(slot, 13.5f, dark ? lg::Color{1, 1, 1, 0.05f} : lg::Color{0, 0, 0, 0.04f});
        const float p = period_.x;
        const lg::Rect bead{am.x + 2.0f, am.y + 2.0f + (pm.y - am.y) * p, am.w - 4.0f, am.h - 4.0f};
        painter.FillRoundedRect(bead, bead.h * 0.5f, Fade(accent, alpha));
        GlassPaint g;
        g.shape = {bead, bead.h * 0.5f};
        g.material = tint;
        g.rest_height = bead.h;
        g.press = (down_ == Zone::Am || down_ == Zone::Pm) ? press_.x : 0.0f;
        g.dark = dark;
        g.surface = back;
        g.alpha = alpha;
        PaintGlass(painter, *this, g);
    }

    // 表盘：微凹的圆盘
    const lg::Rect disc = CenterRect(cabs.x, cabs.y, kDisc, kDisc);
    painter.FillRoundedRect(disc, kDisc, dark ? lg::Color{0, 0, 0, 0.22f} : lg::Color{0.10f, 0.14f, 0.24f, 0.045f});
    painter.DrawInnerLight(disc, kDisc, dark ? lg::Color{1, 1, 1, 0.05f} : lg::Color{1, 1, 1, 0.85f},
                           dark ? lg::Color{0, 0, 0, 0.45f} : lg::Color{0.05f, 0.08f, 0.2f, 0.10f});

    // 指针：中心一点 → 液珠
    const lg::Color hand = Fade(accent, 0.8f * alpha);
    const float hl = std::max(0.0f, rr - hr + 2.0f);
    painter.DrawLine(cabs, OnRing(cabs, head_.x, hl), hand, 2.0f);
    painter.FillRoundedRect(CenterRect(cabs.x, cabs.y, 4.0f, 4.0f), 4.0f, Fade(accent, alpha));

    // 液珠：前头 + 尾巴，smooth-min 融合（几乎重合时半径收到 0，避免并集鼓起）
    const lg::Rect head = CenterRect(hp.x, hp.y, hr, hr);
    const lg::Rect tail = CenterRect(tp.x, tp.y, tr, tr);
    painter.FillRoundedRect(head, hr, Fade(accent, alpha));
    if (two) painter.FillRoundedRect(tail, tr, Fade(accent, alpha));
    const lg::Rect blobs[2] = {head, tail};
    for (int i = 0; i < (two ? 2 : 1); ++i) {
        const GlassShape nb{blobs[1 - i], blobs[1 - i].h * 0.5f};
        GlassPaint g;
        g.shape = {blobs[i], blobs[i].h * 0.5f};
        g.material = tint;
        g.rest_height = kBead * 2.0f;
        g.press = i == 0 && down_ == Zone::Dial ? press_.x : 0.0f;
        g.dark = dark;
        g.surface = back;
        g.alpha = alpha;
        if (two) {
            g.neighbors = &nb;
            g.neighbor_count = 1;
            g.smooth_k = kBead * 1.1f * kit::Smooth(0.0f, kBead, arc);
        }
        PaintGlass(painter, *this, g);
    }

    paint_text();   // 文字在全部玻璃之后（融合的玻璃会盖住邻近内容）

    if (FocusVisible()) {
        const lg::Rect b = toAbs(field_ ? MinuteBox() : HourBox());
        DrawFocusRing(painter, b, 18.0f, 2.0f);
    }
}

}  // namespace lg
