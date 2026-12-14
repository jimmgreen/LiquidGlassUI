// slide_to_confirm.cpp —— 滑动确认。弹簧、膜、颈、压扁、甩动、成功的鼓起照抄 glass-slide-to-confirm.tsx 的常量与 tick()；
// 透镜参数照抄它的 view.lens（滑钮按 80 单位设计，光学量按 120 单位透镜的 1.35 倍缩放）。数值不要随手调。
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include "lg/Type.h"
#include "lg/SlideToConfirm.h"
#include "crest.h"
#include "lg/Core.h"
#include <algorithm>
#include <cmath>
#include <vector>

namespace lg {

namespace {
constexpr float kOptionUnits = 80.0f;
constexpr float kOptics = kOptionUnits * 1.35f / 120.0f;
constexpr float kSwell = 0.12f;
constexpr float kStretchW = 0.2f, kStretchH = 0.12f;
constexpr kit::SpringParam kTail{17.0f, 0.8f};
constexpr float kNeckSlope = 0.2f, kNeckPinch = 0.74f;
constexpr float kBulge = 0.043f, kBulgeReach = 1.35f, kBulgeSpeed = 0.8f;
constexpr kit::SpringParam kMembrane{24.0f, 0.32f};
constexpr float kRubberTrack = 0.78f, kOverflow = 16.0f, kWallGive = 0.75f;
constexpr float kSquashRate = 1.15f, kSquash = 0.2f, kSquashTall = 0.6f;
constexpr float kFillBulge = 0.8f, kFillShown = 6.0f;
constexpr float kHoldSeconds = 0.9f, kHintEvery = 4.2f;
constexpr float kShimmerSeconds = 2.0f, kShimmerSpread = 2.0f, kShimmerReach = 0.75f;
constexpr float kRippleTime = 0.9f;     // 成功涟漪一遍（s）
constexpr float kRippleReach = 22.0f;   // 涟漪荡出的距离（DIP；起点在滑钮外 5，外缘不超出脏区外扩 32）
constexpr float kRippleFrom = 5.0f;     // 彩带离滑钮边留的缝：滑钮自己的投影在这一圈里，彩带压上去会读成一道黑边
constexpr float kSpinAt = 0.6f;
constexpr kit::SpringParam kSpin{18.0f, 1.0f}, kDissolve{40.0f, 1.0f}, kMorph{20.0f, 1.0f}, kSwapSpring{30.0f, 1.0f};
constexpr float kSwapScale = 0.25f;
constexpr float kReform = 0.75f, kReopen = 0.09f;
constexpr float kPop = 0.12f, kPopKickX = 29.0f, kPopKickY = 18.7f;
constexpr float kDrawn = 0.99f;
constexpr kit::SpringParam kDraw{13.4f, 1.0f}, kHome{22.0f, 0.75f};
constexpr kit::SpringParam kSlideSpring{14.0f, 0.75f}, kDrag{40.0f, 0.999f};
constexpr float kFlickSpeed = 0.6f, kFlickFrom = 0.5f, kFlickWindow = 0.08f;
constexpr float kBand = 20.0f;   // 上下留给鼓起、投影的余量（不在布局里显示）
constexpr float kChevron[6] = {9.5f, 5.5f, 16.0f, 12.0f, 9.5f, 18.5f};
constexpr float kCheck[6] = {4.5f, 12.75f, 10.5f, 18.75f, 19.5f, 5.25f};

struct Dims {
    float h, text, svg, thumb, label;
};
constexpr Dims kDims[4] = {
    {40.0f, type::kCaption, 16.0f, 32.0f, 40.0f},
    {48.0f, type::kBody, 18.0f, 40.0f, 48.0f},
    {56.0f, type::kSubtitle, 20.0f, 48.0f, 56.0f},
    {96.0f, type::kTitle, 32.0f, 88.0f, 96.0f},
};

float Lerp(float a, float b, float t) noexcept { return a + (b - a) * t; }
float Clamp01(float v) noexcept { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }
lg::Color Mix(lg::Color a, lg::Color b, float t) noexcept {
    return {Lerp(a.r, b.r, t), Lerp(a.g, b.g, t), Lerp(a.b, b.b, t), Lerp(a.a, b.a, t)};
}
lg::Color Alpha(lg::Color c, float a) noexcept {
    c.a *= a;
    return c;
}

// 椭圆弧上的点（中心 c，半轴 rx / ry，角度 a0 → a1，y 向下）。
void Arc(std::vector<lg::Point>& out, float cx, float cy, float rx, float ry, float a0, float a1, int steps) {
    for (int i = 0; i <= steps; ++i) {
        const float a = Lerp(a0, a1, static_cast<float>(i) / steps);
        out.push_back({cx + rx * std::cos(a), cy + ry * std::sin(a)});
    }
}
void Cubic(std::vector<lg::Point>& out, lg::Point p0, lg::Point p1, lg::Point p2, lg::Point p3, int steps) {
    for (int i = 1; i <= steps; ++i) {
        const float t = static_cast<float>(i) / steps, u = 1.0f - t;
        out.push_back({u * u * u * p0.x + 3 * u * u * t * p1.x + 3 * u * t * t * p2.x + t * t * t * p3.x,
                       u * u * u * p0.y + 3 * u * u * t * p1.y + 3 * u * t * t * p2.y + t * t * t * p3.y});
    }
}
}  // namespace

struct SlideToConfirm::Geo {
    float W = 0, h = 48, d = 40, pad = 4, r = 20, travel = 1;
    float x0 = 0, top = 0;                 // 轨道左上角（绝对）
    float p = 0, c = 0, off = 0;
    float shown = 0, back = 0, tail_at = 0, head_at = 0, gap = 0;
    float shift = 0, speed = 0, lead = 0, stretch = 0;
    float sx = 1, sy = 1, fade = 1, amp = 0, reach = 0, squash = 0;
    float show = 0;                        // 填充的不透明度
    float cx = 0, cy = 0;                  // 滑钮中心（绝对）
};

// ---- 设置 ----

SlideToConfirm& SlideToConfirm::Label(std::wstring_view text) {
    label_ = std::wstring(text);
    Restyle();
    return *this;
}

SlideToConfirm& SlideToConfirm::SizeClass(SlideSize size) {
    size_ = size;
    Restyle();
    RelayoutParent();
    return *this;
}

SlideToConfirm& SlideToConfirm::FillColors(lg::Color back, lg::Color ink) {
    fill_back_ = back;
    fill_ink_ = ink;
    Invalidate();
    return *this;
}

SlideToConfirm& SlideToConfirm::FillColorsDark(lg::Color back, lg::Color ink) {
    fill_back_dark_ = back;
    fill_ink_dark_ = ink;
    Invalidate();
    return *this;
}

void SlideToConfirm::Restyle() {
    const Dims& k = kDims[static_cast<int>(size_)];
    const std::wstring& text = failed_ && !error_label_.empty() ? error_label_ : label_;
    label_run_.Set(text, k.text, 500);
    Invalidate();
}

lg::Size SlideToConfirm::Measure(lg::Size available, const lg::Theme&) {
    Restyle();
    const Dims& k = kDims[static_cast<int>(size_)];
    float w = available.w > 1.0f && available.w < 1.0e4f ? available.w : 320.0f;   // w-full
    if (width_ > 0.0f) w = std::min(w, width_);
    return {w, k.h + kBand * 2.0f};
}

// ---- 几何（网站 write()） ----

SlideToConfirm::Geo SlideToConfirm::Geometry() const {
    const Dims& k = kDims[static_cast<int>(size_)];
    Geo g;
    const lg::Rect& a = AbsoluteBounds();
    g.W = a.w;
    g.h = k.h;
    g.d = k.thumb;
    g.pad = (g.h - g.d) * 0.5f;
    g.r = g.d * 0.5f;
    g.travel = std::max(1.0f, g.W - g.h);
    g.x0 = a.x;
    g.top = a.y + kBand;
    g.p = Clamp01(x_.x / g.travel);
    g.c = Clamp01(collapse_.x);
    g.off = g.c * g.travel;
    // 落向起点时压扁在墙上；手指只让它靠进去。
    const float push = input_ == Input::Drag ? 0.0f : std::max(0.0f, -x_.x);
    g.squash = std::min(kSquash, kSquashRate * push / g.d);
    const float at = std::max(x_.x, -(g.pad + g.r * g.squash));
    g.shown = at;
    g.back = std::min(0.0f, g.shown + g.r * g.squash);
    g.tail_at = std::max(0.0f, tail_.x - g.off - g.back);
    g.head_at = std::max(0.0f, g.shown - g.off - g.back);
    g.gap = g.head_at - g.tail_at;
    g.shift = 12.0f * g.p;
    g.speed = Clamp01(std::fabs(x_.v) / (22.0f * g.d));
    g.lead = std::min(kOverflow, kWallGive * std::min(g.pad, std::max(0.0f, -at)));
    g.stretch = std::min(kOverflow, kRubberTrack * std::max(0.0f, at - g.travel));
    g.sx = (1.0f + kStretchW * g.speed) * (1.0f - g.squash) * (1.0f + kPop * pop_x_.x);
    g.sy = (1.0f - kStretchH * g.speed) * (1.0f + kSquashTall * g.squash) * (1.0f + kPop * pop_y_.x);
    g.fade = (1.0f - 0.7f * g.p) * (1.0f - kit::Smooth(0.0f, 1.0f / 3.0f, g.c));
    g.amp = std::max(0.0f, swell_.x) * kBulge * g.h * (1.0f + kBulgeSpeed * g.speed);
    g.reach = kBulgeReach * g.d * 0.5f;
    const float out = std::max(g.tail_at, g.head_at) - 0.5f;
    g.show = fill_ ? Lerp(Clamp01(press_.x), 1.0f, Clamp01(out / kFillShown)) : 0.0f;
    g.cx = g.x0 + g.pad + g.shown + g.r;
    g.cy = g.top + g.h * 0.5f;
    return g;
}

// ---- 状态 ----

void SlideToConfirm::Commit() {
    locked_ = true;
    input_ = Input::None;
    if (pressed_) EndPress();
}

bool SlideToConfirm::AutomationSetRange(double value) {
    if (!Usable() || value < 100.0) return false;
    Commit();
    Animate();
    return true;
}

void SlideToConfirm::Run() {
    touched_ = true;
    failed_ = false;
    state_ = State::Pending;
    Restyle();
    const int id = ++*run_id_;
    if (!confirm_) {
        state_ = State::Success;
        reset_t_ = reset_after_ > 0.0f ? reset_after_ : -1.0f;
        Animate();
        return;
    }
    std::weak_ptr<int> token = run_id_;
    confirm_([this, token, id](bool ok) {
        const auto t = token.lock();
        if (!t || *t != id || state_ != State::Pending) return;
        if (ok) {
            state_ = State::Success;
            reset_t_ = reset_after_ > 0.0f ? reset_after_ : -1.0f;
        } else {
            ToIdle(true);
            if (confirm_error_) confirm_error_();
        }
        Animate();
    });
}

void SlideToConfirm::ToIdle(bool failed) {
    state_ = State::Idle;
    failed_ = failed;
    reset_t_ = -1.0f;
    Restyle();
    // 轨道先张开；滑钮在尽头等着，然后原样（白盘）回家。
    if (locked_) {
        arrived_ = false;
        reopening_ = true;
        input_ = Input::None;
    }
    Animate();
}

// ---- 弹簧（网站 tick()） ----

bool SlideToConfirm::TickMotion(float dt) {
    const bool still = MotionScale() <= 0.0f;
    const Geo g0 = Geometry();
    const float d = g0.d, travel = g0.travel, pad = g0.pad;
    float goal = locked_ ? travel : 0.0f;
    if (input_ == Input::Drag) {
        // 手指可越过起点，滑钮跟得越来越少；尽头不会越过，到达即确认。
        goal = drag_goal_ < 0.0f ? pad * drag_goal_ / (d * 0.5f - drag_goal_) : std::min(drag_goal_, travel);
    } else if (input_ == Input::Keys) {
        goal = key_value_ * travel;
    } else if (input_ == Input::Hold) {
        if ((GetAsyncKeyState(VK_SPACE) & 0x8000) == 0 && (GetAsyncKeyState(VK_RETURN) & 0x8000) == 0) {
            input_ = Input::None;   // keyup：放开了
        } else {
            hold_ = still ? 1.0f : std::min(1.0f, hold_ + dt / kHoldSeconds);
            goal = hold_ * travel;
            if (hold_ >= 1.0f) Commit();
        }
    }
    bool moving = false;
    const bool following = input_ == Input::Drag || input_ == Input::Hold;
    if (still) {
        x_.Snap(goal);
        tail_.Snap(goal);
        swell_.Snap(0.0f);
        open_ = false;
    } else {
        if (input_ != Input::None) homing_ = false;
        const bool a = x_.Step(goal, following ? kDrag : homing_ ? kHome : kSlideSpring, dt);
        if (!a) homing_ = false;
        // 透镜在离目标 6% 滑钮宽之内才重新磨砂。
        open_ = following || std::fabs(x_.x - goal) > d * 0.06f;
        const bool c = tail_.Step(x_.x, kTail, dt);
        const bool e = swell_.Step(following ? 1.0f : 0.0f, kMembrane, dt);
        moving = a || c || e;
    }
    // 图标色：清透时写成填充上的文字色（transition-colors 150 ms）。
    const bool landing = locked_ && input_ == Input::None && !fill_ && press_.x > 0.5f;
    const float ink_goal = (open_ || landing) ? 1.0f : 0.0f;
    if (still) {
        ink_mix_ = ink_goal;
    } else if (ink_mix_ != ink_goal) {
        ink_mix_ = ink_goal > ink_mix_ ? std::min(ink_goal, ink_mix_ + dt / 0.15f) : std::max(ink_goal, ink_mix_ - dt / 0.15f);
        moving = true;
    }
    // 到达尽头：动作开始，轨道收进滑钮。
    if (locked_ && !arrived_ && !reopening_ && std::fabs(x_.x - travel) <= d * 0.06f) {
        arrived_ = true;
        nudged_ = true;
        Run();
    }
    const float target = arrived_ ? 1.0f : 0.0f;
    bool closing = false;
    if (still) collapse_.Snap(target);
    else closing = collapse_.Step(target, kDraw, dt);
    bool freed = false;
    if (reopening_ && collapse_.x <= kReopen) {
        reopening_ = locked_ = false;
        freed = homing_ = true;
    }
    // 成功要等轨道收拢到滑钮周围才显示：玻璃染色、箭头弯成勾。
    const bool confirmed = state_ == State::Success && input_ == Input::None && collapse_.x > kDrawn;
    if (confirmed && !greeted_ && !still) {
        pop_x_.v += kPopKickX;
        pop_y_.v += kPopKickY;
        const float side = d;
        Flash({0.0f, 0.0f}, {g0.cx - side * 0.5f, g0.cy - side * 0.5f, side, side}, true);   // 像按钮被按下那样亮一下
        if (wave_) ripple_ = 0.0f;   // 四色涟漪从滑钮荡开
    }
    if (ripple_ >= 0.0f) {
        ripple_ = still ? -1.0f : ripple_ + dt / kRippleTime;
        if (ripple_ >= 1.0f) ripple_ = -1.0f;
    }
    greeted_ = confirmed;
    const float spin_goal = state_ == State::Pending && collapse_.x > kSpinAt ? 1.0f : 0.0f;
    const float dissolve_goal =
        confirmed || (state_ != State::Success && dissolve_.x > 0.5f && collapse_.x > kReform) ? 1.0f : 0.0f;
    const float morph_goal = confirmed ? 1.0f : 0.0f;
    bool marking = false;
    if (still) {
        spin_.Snap(spin_goal);
        dissolve_.Snap(dissolve_goal);
        swap_.Snap(dissolve_goal);
        morph_.Snap(morph_goal);
        pop_x_.Snap(0.0f);
        pop_y_.Snap(0.0f);
    } else {
        const bool a = spin_.Step(spin_goal, spin_goal > 0.0f ? kSpin : kDissolve, dt);
        const bool b = dissolve_.Step(dissolve_goal, kDissolve, dt);
        const bool c = morph_.Step(morph_goal, kMorph, dt);
        const bool e = swap_.Step(dissolve_goal, mark_ ? kSwapSpring : kDissolve, dt);
        const bool f = pop_x_.Step(0.0f, kit::kHoverX, dt);
        const bool h = pop_y_.Step(0.0f, kit::kHoverY, dt);
        marking = a || b || c || e || f || h;
    }
    // 转圈（glass-spin .8 s 一圈）
    if (spin_.x > 0.001f) {
        spin_angle_ = std::fmod(spin_angle_ + dt / 0.8f, 1.0f);
        marking = true;
    }
    // 标签的光带：标签看得见时一直扫（2 s 一遍）。静止时没有别的弹簧在动，钟由 Paint 起（drawn_）。
    const bool drawn = drawn_ && Visible();
    drawn_ = false;
    const Geo g = Geometry();
    const bool shimmering = shimmer_ && !failed_ && Enabled() && g.fade >= 0.01f && !still && drawn;
    if (shimmering) shimmer_t_ = std::fmod(shimmer_t_ + dt / kShimmerSeconds, 1.0f);
    // 状态文字换了：glass-in
    const std::wstring status = state_ == State::Pending ? pending_label_ : state_ == State::Success ? success_label_ : L"";
    if (!status.empty() && status != status_shown_) {
        status_shown_ = status;   // 最后一个状态一直写着，随轨道的边离开
        status_t_ = touched_ && !still ? 0.0f : 1.0f;
    }
    if (status_t_ < 1.0f) {
        status_t_ = std::min(1.0f, status_t_ + dt / 0.38f);
        marking = true;
    }
    // 没摸过时每 4.2 s 轻推一下，弹簧把它拉回来
    bool hinting = false;
    if (!nudged_ && hint_ && Usable() && input_ == Input::None && !still && drawn) {
        hint_t_ += dt;
        if (hint_t_ >= kHintEvery) {
            hint_t_ = 0.0f;
            x_.v = 8.0f * d;
        }
        hinting = true;
    }
    // 成功后 ResetAfter 秒重新张开
    if (reset_t_ >= 0.0f && state_ == State::Success) {
        reset_t_ -= dt;
        if (reset_t_ <= 0.0f) ToIdle(false);
        marking = true;
    }
    const bool base = GlassOf::TickMotion(dt);
    return base || moving || closing || marking || freed || shimmering || hinting || input_ == Input::Hold || ripple_ >= 0.0f;
}

// ---- 指针 ----

void SlideToConfirm::OnMouseDown(lg::Point local, uint32_t buttons) {
    (void)buttons;
    if (input_ == Input::Drag || !Usable()) return;
    const Geo g = Geometry();
    const float left = g.pad + x_.x;
    if (local.x < left - 10.0f || local.x > left + g.d + 10.0f) return;   // 只有滑钮能开始滑动
    Focus();
    nudged_ = true;
    input_ = Input::Drag;
    grab_ = local.x - x_.x;
    drag_goal_ = x_.x;
    trail_n_ = 0;
    trail_[trail_n_++] = {x_.x, Clock::now()};
    BeginPress(local, {g.cx - g.r, g.cy - g.r, g.d, g.d}, false);
    Animate();
}

void SlideToConfirm::OnMouseMove(lg::Point local, uint32_t buttons) {
    GlassOf::OnMouseMove(local, buttons);
    if (input_ != Input::Drag) return;
    drag_goal_ = local.x - grab_;
    const auto now = Clock::now();
    if (trail_n_ == 32) {
        std::move(trail_ + 1, trail_ + 32, trail_);
        --trail_n_;
    }
    trail_[trail_n_++] = {drag_goal_, now};
    while (trail_n_ > 2 && std::chrono::duration<float>(now - trail_[0].t).count() > kFlickWindow) {
        std::move(trail_ + 1, trail_ + trail_n_, trail_);
        --trail_n_;
    }
    // 尽头不等手指抬起就确认。
    if (drag_goal_ >= Geometry().travel) Commit();
    Animate();
}

void SlideToConfirm::OnMouseUp(lg::Point, uint32_t) {
    if (input_ != Input::Drag) return;
    const Geo g = Geometry();
    const float way = std::clamp(drag_goal_, 0.0f, g.travel) / g.travel;
    float speed = 0.0f;
    if (trail_n_ > 0) {
        const float ms = std::chrono::duration<float, std::milli>(Clock::now() - trail_[0].t).count();
        if (ms > 0.0f && ms <= kFlickWindow * 2000.0f) speed = (drag_goal_ - trail_[0].x) / ms;
    }
    trail_n_ = 0;
    EndPress();
    if (way >= threshold_ || (way >= kFlickFrom && speed >= kFlickSpeed)) Commit();
    else input_ = Input::None;
    Animate();
}

lg::CursorShape SlideToConfirm::CursorAt(lg::Point) const {
    return Usable() ? lg::CursorShape::Hand : lg::CursorShape::Arrow;
}

// ---- 键盘 ----

bool SlideToConfirm::OnKey(uint32_t vk) {
    if (!Usable()) return false;
    const float step = vk == VK_RIGHT || vk == VK_UP ? 0.1f
                       : vk == VK_LEFT || vk == VK_DOWN ? -0.1f
                       : vk == VK_PRIOR ? 0.25f
                       : vk == VK_NEXT ? -0.25f
                                       : 0.0f;
    const bool holds = vk == VK_SPACE || vk == VK_RETURN;
    if (step == 0.0f && !holds && vk != VK_HOME && vk != VK_END) return false;
    if (input_ == Input::Drag || (holds && input_ == Input::Hold)) return true;
    nudged_ = true;
    if (holds) {
        input_ = Input::Hold;
        hold_ = Clamp01(x_.x / Geometry().travel);
    } else {
        key_value_ = vk == VK_HOME ? 0.0f : vk == VK_END ? 1.0f : Clamp01((input_ == Input::Keys ? key_value_ : 0.0f) + step);
        input_ = Input::Keys;
        if (key_value_ >= 0.999f) Commit();
        else if (key_value_ <= 0.001f) input_ = Input::None;
    }
    Animate();
    return true;
}

void SlideToConfirm::OnFocusChanged(bool focused) {
    GlassOf::OnFocusChanged(focused);
    if (!focused && (input_ == Input::Hold || input_ == Input::Keys)) input_ = Input::None;
    Animate();
}

// ---- 绘制 ----

void SlideToConfirm::Prepare(lg::Painter& painter, const lg::Theme& theme) { Paint(painter, theme, true); }

void SlideToConfirm::Draw(lg::Painter& painter, const lg::Theme& theme) { Paint(painter, theme, false); }

void SlideToConfirm::Paint(lg::Painter& painter, const lg::Theme& theme, bool prepare) {
    const PageColors page = Page(theme);
    const bool dark = page.dark;
    dark_ = dark;
    const Dims& k = kDims[static_cast<int>(size_)];
    const Geo g = Geometry();
    const lg::Color back_c = dark && fill_back_dark_.a > 0.0f ? fill_back_dark_ : fill_back_;
    const lg::Color ink_c = dark && fill_ink_dark_.a > 0.0f ? fill_ink_dark_ : fill_ink_;
    const lg::Color white{1.0f, 1.0f, 1.0f, 1.0f};
    const lg::Color stage = page.stage;
    const float u = Clamp01(dissolve_.x), s = Clamp01(spin_.x), m = Clamp01(morph_.x), v = Clamp01(swap_.x);
    if (!prepare && !Enabled()) painter.PushOpacity(0.4f);
    const bool still_motion = MotionScale() <= 0.0f;

    // 1. 轨道（black/6%，暗 white/10%）：成功时在玻璃下退去；有膜时长边按钟形鼓起。
    const lg::Color bed_c = dark ? lg::Color{1.0f, 1.0f, 1.0f, 0.1f} : lg::Color{0.0f, 0.0f, 0.0f, 0.06f};
    const float tx0 = g.x0 + g.off - g.lead, tx1 = g.x0 + g.W + g.stretch;
    const float tw = tx1 - tx0;
    const float bed_a = u > 0.0f ? 1.0f - u : 1.0f;
    // 鼓起的轨道 / 带颈的填充多边形也交给透镜（覆盖层），玻璃里外的边才接得上。
    std::vector<lg::Point> bed_pts, fill_pts;
    if (!prepare && bed_a > 0.0f) {
        if (g.amp > 0.02f && tw - g.h > 1.0f) {
            const float R = g.h * 0.5f;
            const float centre = g.cx;
            auto rise = [&](float x) { return g.amp * std::exp(-std::pow((x - centre) / g.reach, 2.0f)); };
            std::vector<lg::Point>& pts = bed_pts;
            const int steps = std::max(2, static_cast<int>(std::round((tw - g.h) / 6.0f)));
            for (int i = 0; i <= steps; ++i) {
                const float x = tx0 + R + (tw - g.h) * i / steps;
                pts.push_back({x, g.top - rise(x)});
            }
            Arc(pts, tx1 - R, g.top + R, R, R + rise(tx1 - R), -1.5707963f, 1.5707963f, 16);
            for (int i = steps; i >= 0; --i) {
                const float x = tx0 + R + (tw - g.h) * i / steps;
                pts.push_back({x, g.top + g.h + rise(x)});
            }
            Arc(pts, tx0 + R, g.top + R, R, R + rise(tx0 + R), 1.5707963f, 4.712389f, 16);
            FillPolygon(painter, pts.data(), static_cast<int>(pts.size()), Alpha(bed_c, bed_a));
        } else {
            painter.FillRoundedRect({tx0, g.top, tw, g.h}, g.h * 0.5f, Alpha(bed_c, bed_a));
        }
    }

    // 2. 状态文字：贴在轨道左边之外（pr-3），随轨道收拢出现；换字时从 4px 下方、模糊里升起。
    if (!status_shown_.empty()) {
        status_run_.Set(status_shown_, k.text, 500);
        const float alpha = kit::Smooth(0.5f, 1.0f, g.c);
        if (alpha > 0.0f) {
            const float e = 1.0f - std::pow(1.0f - status_t_, 3.0f);
            const lg::Color c = Alpha(dark ? white : neutral::k900, alpha * e);
            const lg::Point o{tx0 - 12.0f - status_run_.Size().w, g.cy - status_run_.Size().h * 0.5f + 4.0f * (1.0f - e)};
            DrawRunBlurred(painter, status_run_, o, c, 3.0f * (1.0f - e), prepare, stage);
        }
    }

    // 3. 标签：从 left-12 起到右端居中（px-2），随进度右移 12px、变淡；Shimmer 时是暗色 + 扫过的亮带。
    const float lx0 = g.x0 + k.label, lw = g.W - k.label;
    const lg::Size ls = label_run_.Size();
    const lg::Point lo{lx0 + (lw - ls.w) * 0.5f + g.shift, g.cy - ls.h * 0.5f};
    const bool shimmers = shimmer_ && !failed_ && Enabled();
    lg::Color label_c = shimmers ? (dark ? neutral::k500 : neutral::k400)
                                    : (dark ? lg::Color::Hex(0xD4D4D4) : lg::Color::Hex(0x525252));
    if (failed_) label_c = dark ? lg::Color::Hex(0xF87171) : lg::Color::Hex(0xDC2626);
    if (g.fade > 0.001f) {
        if (prepare) {
            label_run_.Prepare(painter, lo, Alpha(label_c, g.fade), stage);
        } else {
            painter.PushClip({lx0, g.top, lw, g.h});
            label_run_.Draw(painter, lo, Alpha(label_c, g.fade), stage);
            if (shimmers) {
                // 光带：亮色标签副本透过 linear-gradient(90deg, transparent, #000, transparent) 遮罩，
                // 遮罩宽 2 × 2px × 字数，中心从标签前 ¾ 宽扫到其后 ¾ 宽（与网站的反向平移等效）。
                const float half = kShimmerSpread * static_cast<float>(label_run_.Text().size());
                const float mid = lo.x + ls.w * 0.5f + (shimmer_t_ * 2.0f - 1.0f) * kShimmerReach * ls.w;
                const lg::Color lit = dark ? white : lg::Color{0.0f, 0.0f, 0.0f, 1.0f};
                if (mid + half > lo.x && mid - half < lo.x + ls.w &&
                    PushFadeMask(painter, mid - half, mid + half, {mid - half, g.top, 2.0f * half, g.h})) {
                    label_run_.Draw(painter, lo, Alpha(lit, g.fade), stage);
                    PopFadeMask(painter);
                }
            }
            painter.PopClip();
        }
    }

    // 光带与“没摸过时的轻推”都是常驻动画：画出来时才起钟，下一拍没画（滚出视口 / 隐藏）就停。
    if (!prepare && !still_motion && ((shimmers && g.fade >= 0.01f) || (!nudged_ && hint_ && Usable()))) {
        drawn_ = true;
        Animate();
    }

    // 4. 填充：从起点拖到滑钮，尾巴跟在约 90 ms 之后，中间一根随距离变细的颈；上面写着同一行标签（文字色）。
    const float fx = g.x0 + g.pad + g.off + g.back;     // 填充盒左端（left-1 + 收拢 + 压扁）
    const float fw = std::max(g.tail_at, g.head_at) + g.d;
    const float fy = g.top + g.pad;
    if (g.show > 0.01f) {
        const lg::Color fc = Alpha(back_c, g.show);
        if (!prepare) {
            const float lift = g.amp * kFillBulge;
            if (g.gap > 0.5f || lift > 0.02f) {
                const float r = g.r, a = g.tail_at + r, b = g.head_at + r;
                auto rise = [&](float x) { return lift * std::exp(-std::pow((x - b) / g.reach, 2.0f)); };
                std::vector<lg::Point>& pts = fill_pts;
                const int steps = std::max(1, static_cast<int>(std::round((a - r) / 6.0f)));
                for (int i = 0; i <= steps; ++i) {
                    const float x = r + (a - r) * i / steps;
                    pts.push_back({fx + x, fy - rise(x)});
                }
                float end = a;
                const float waist = std::min(kNeckSlope * g.gap, kNeckPinch * r);
                const float mid = a + g.gap * 0.5f;
                if (g.gap > 0.5f) {
                    Cubic(pts, pts.back(), {fx + mid, fy + waist}, {fx + mid, fy + waist}, {fx + b, fy - rise(b)}, 12);
                    end = b;
                }
                Arc(pts, fx + end, fy + r, r, r + rise(end), -1.5707963f, 1.5707963f, 16);
                if (g.gap > 0.5f) {
                    Cubic(pts, pts.back(), {fx + mid, fy + g.d - waist}, {fx + mid, fy + g.d - waist}, {fx + a, fy + g.d + rise(a)}, 12);
                }
                for (int i = steps; i >= 0; --i) {
                    const float x = r + (a - r) * i / steps;
                    pts.push_back({fx + x, fy + g.d + rise(x)});
                }
                Arc(pts, fx + r, fy + r, r, r + rise(r), 1.5707963f, 4.712389f, 16);
                FillPolygon(painter, pts.data(), static_cast<int>(pts.size()), fc);
            } else {
                painter.FillRoundedRect({fx, fy, fw, g.d}, g.r, fc);
            }
        }
        if (g.fade > 0.001f) {
            const lg::Color cc = Alpha(ink_c, g.fade * g.show);
            if (prepare) {
                painter.PrepareRoundedClip({fx, fy, fw, g.d}, g.r);
                label_run_.Prepare(painter, lo, cc, back_c);
            } else {
                painter.PushRoundedClip({fx, fy, fw, g.d}, g.r);
                label_run_.Draw(painter, lo, cc, back_c);
                painter.PopRoundedClip();
            }
        }
    }

    // 4½. 成功的四色涟漪：四圈从滑钮边荡开（pale 领头在最外，deep 在最里），越远越淡，压在滑钮玻璃下面。
    if (!prepare && ripple_ >= 0.0f) {
        const crest::Palette pal = crest::From(back_c);
        const lg::Color tones[4] = {pal.pale, pal.light, pal.vivid, pal.deep};
        const float e = 1.0f - std::pow(1.0f - ripple_, 3.0f);   // 荡出去：先快后慢
        const float fade = std::pow(1.0f - ripple_, 1.4f);
        const float base_r = g.d * 0.5f + kRippleFrom;
        // 深色主题：先铺一层填充色的柔光，彩带才是亮起来的光，而不是一圈灰环（也盖住滑钮自己的投影）。
        if (dark) {
            const float gr = base_r + kRippleReach * e * 0.6f;
            painter.DrawGlow(CenterRect(g.cx, g.cy, gr, gr), gr, Alpha(pal.vivid, 0.38f * fade), 0.8f);
        }
        // 四圈首尾相接成一条彩带（每圈宽 = 圈距），不是四根细线；荡出去时彩带从窄展开。
        const float gap = 5.5f * (0.45f + 0.55f * e);
        for (int k = 0; k < 4; ++k) {
            const float rk = base_r + kRippleReach * e - (static_cast<float>(k) + 0.5f) * gap;
            if (rk - gap * 0.5f < base_r) continue;
            // 深色主题里 deep 圈读成一道阴影，压淡；浅色主题它是彩带的底。
            const float a = (k == 0 ? (dark ? 0.30f : 0.45f) : k == 3 ? (dark ? 0.16f : 0.50f) : (dark ? 0.80f : 0.62f)) * fade;
            painter.StrokeRoundedRect(CenterRect(g.cx, g.cy, rk, rk), rk, Alpha(tones[k], a), gap + 0.6f);
        }
    }

    // 5. 滑钮：玻璃透镜（静止磨砂白，按住 / 移动时清透），成功时染成填充色。
    if (!prepare) {
        const float unit = g.d / kOptionUnits;
        kit::Optics o = kit::ScaleOptics(kit::SliderOptics(), kOptics);
        o.corner_radius = 999.0f;
        o.magnification = 0.12f;
        kit::Lens lens = kit::PressedLens(press_.x, kOptionUnits, kOptionUnits, kOptionUnits * (1.0f + kSwell),
                                          kOptionUnits * (1.0f + kSwell), 1.0f, o);
        lens.hx *= g.sx;
        lens.hy *= g.sy;
        lens.radius = std::min(lens.hx, lens.hy);
        const float pc = Clamp01(press_.x);
        lens.shadow_opacity = 0.12f * Lerp(0.55f, 1.0f, pc);
        lens.unit = unit;
        // engine.ts：静止磨砂就是一块平的盘色（bg-white，暗色也是白），成功时混向填充色；
        // 远侧边光取周围反弹（白 × 0.6），不用 runtime.ts 的蓝色反弹——那会让清透的滑钮在蓝色填充上偏青。
        lens.runtime_palette = false;
        const lg::Color disc_c = Mix(white, back_c, u);
        const lg::Rect knob = CenterRect(g.cx, g.cy, lens.hx * unit, lens.hy * unit);

        // 透镜下方：轨道、标签（含光带）、填充与其上的白字（玻璃弯折的是它们，形状与屏上一致）。
        GlassOverlay layers[5];
        int n = 0;
        if (bed_a > 0.0f) {
            GlassOverlay b{};
            b.rect = {tx0, g.top, tw, g.h};
            b.radius = g.h * 0.5f;
            b.color = Alpha(bed_c, bed_a);
            if (bed_pts.size() >= 3) {
                b.kind = OverlayKind::Polygon;
                b.points = bed_pts.data();
                b.point_count = static_cast<int>(bed_pts.size());
            }
            layers[n++] = b;
        }
        const float fill_right = fx + fw;
        if (g.fade > 0.001f) {
            GlassOverlay t{};
            t.kind = OverlayKind::Text;
            t.rect = {lx0 + g.shift, g.top, lw, g.h};
            t.color = Alpha(label_c, g.fade);
            t.text = label_run_.Text();
            t.font_size = k.text;
            t.font_weight = 500;
            layers[n++] = t;
            if (shimmers) {
                // paintBand：亮色副本切成渐变光带，只画在填充右缘之前，透明度同标签。
                const float half = kShimmerSpread * static_cast<float>(label_run_.Text().size());
                const float mid = lo.x + ls.w * 0.5f + (shimmer_t_ * 2.0f - 1.0f) * kShimmerReach * ls.w;
                const float from = g.show > 0.01f ? std::max(lx0, fill_right) : lx0;
                if (mid + half > from && mid - half < knob.x + knob.w * 1.5f) {   // 离滑钮远时不进图（省得每帧重画）
                    GlassOverlay band = t;
                    band.color = Alpha(dark ? white : lg::Color{0.0f, 0.0f, 0.0f, 1.0f}, g.fade);
                    band.clip = {from, g.top, g.x0 + g.W + g.stretch - from, g.h};
                    band.mask_x0 = mid - half;
                    band.mask_x1 = mid + half;
                    layers[n++] = band;
                }
            }
        }
        if (g.show > 0.01f) {
            GlassOverlay f{};
            f.rect = {fx, fy, fw, g.d};
            f.radius = g.r;
            f.color = Alpha(back_c, g.show);
            if (fill_pts.size() >= 3) {
                f.kind = OverlayKind::Polygon;
                f.points = fill_pts.data();
                f.point_count = static_cast<int>(fill_pts.size());
            }
            layers[n++] = f;
            if (g.fade > 0.001f) {
                GlassOverlay t{};
                t.kind = OverlayKind::Text;
                t.rect = {lx0 + g.shift, g.top, lw, g.h};
                t.color = Alpha(ink_c, g.fade * g.show);
                t.text = label_run_.Text();
                t.font_size = k.text;
                t.font_weight = 500;
                t.clip = {fx, fy, fw, g.d};
                layers[n++] = t;
            }
        }

        GlassPaint gp;
        gp.shape = {knob, std::min(knob.w, knob.h) * 0.5f};
        gp.material = ResolveMaterial();
        gp.material.optics = GlassOptics::Kit;
        gp.material.tinted = false;
        gp.material.color = {disc_c.r, disc_c.g, disc_c.b, 1.0f};
        gp.has_lens = true;
        gp.lens = lens;
        gp.mode = KitMode::Refract;
        gp.press = press_.x;
        gp.dark = dark;
        gp.surface = stage;
        gp.overlays = layers;
        gp.overlay_count = n;
        FillLight(gp, knob, dark);
        if (!PaintGlass(painter, *this, gp)) {
            // 兜底：白盘 + 0 1 2 / 0 3 8 投影
            DrawBoxShadow(painter, knob, knob.h * 0.5f, 1.0f, 2.0f, {0.0f, 0.0f, 0.0f, 0.14f});
            DrawBoxShadow(painter, knob, knob.h * 0.5f, 3.0f, 8.0f, {0.0f, 0.0f, 0.0f, 0.12f});
            painter.FillRoundedRect(knob, knob.h * 0.5f, disc_c);
        }

        // 6. 图标：箭头（静止 neutral-900，清透时填充上的文字色），等待时转圈，成功时三点弯成勾。
        const lg::Color travel_ink = fill_ ? ink_c : (dark ? white : neutral::k900);
        const lg::Color mark_c = Mix(neutral::k900, travel_ink, ink_mix_);
        const float S = k.svg, sc = S / 24.0f;
        const lg::Rect box{g.cx - S * 0.5f, g.cy - S * 0.5f, S, S};
        auto path = [&](float t, lg::Point* pts) {
            for (int i = 0; i < 3; ++i) {
                pts[i] = {box.x + Lerp(kChevron[i * 2], kCheck[i * 2], t) * sc, box.y + Lerp(kChevron[i * 2 + 1], kCheck[i * 2 + 1], t) * sc};
            }
        };
        const float mark_a = (1.0f - s) * (1.0f - v);
        const float check_a = (1.0f - s) * v;
        if (!mark_) {
            lg::Point pts[3];
            path(m, pts);
            if (mark_a > 0.001f) StrokeRoundPolyline(painter, pts, 3, Alpha(mark_c, mark_a), 2.25f * sc);
            if (check_a > 0.001f) StrokeRoundPolyline(painter, pts, 3, Alpha(ink_c, check_a), 2.25f * sc);
        } else {
            // 自定义图标与勾原地交换：一个缩到 0.25 倍淡出，另一个反过来进来。
            const bool leave = v > 0.0f && v < 1.0f;
            if (mark_a > 0.001f) {
                const float k1 = leave ? Lerp(1.0f, kSwapScale, v) : 1.0f;
                mark_(painter, ScaleRect(box, k1, k1), Alpha(mark_c, mark_a));
            }
            if (check_a > 0.001f) {
                const float k2 = leave ? Lerp(kSwapScale, 1.0f, v) : 1.0f;
                const lg::Rect cb = ScaleRect(box, k2, k2);
                lg::Point pts[3];
                for (int i = 0; i < 3; ++i) pts[i] = {cb.x + kCheck[i * 2] * cb.w / 24.0f, cb.y + kCheck[i * 2 + 1] * cb.h / 24.0f};
                StrokeRoundPolyline(painter, pts, 3, Alpha(ink_c, check_a), 2.5f * cb.w / 24.0f);
            }
        }
        if (s > 0.001f) painter.DrawArc({g.cx, g.cy}, 9.0f * sc, spin_angle_ * 360.0f, 288.0f, Alpha(mark_c, s), 2.5f * sc);

        if (FocusVisible()) DrawFocusRing(painter, {g.x0, g.top, g.W, g.h}, g.h * 0.5f, 2.0f, true);
        if (!Enabled()) painter.PopOpacity();
    }
}

}  // namespace lg
