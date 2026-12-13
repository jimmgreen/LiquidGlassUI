// input.cpp —— 玻璃文本框。液滴（分开 / 融回、融合桥）照抄 glass-layer.tsx 的 droplet（swell = false：没有点头、
// 不膨胀、按下不变形），文字区让位与叉的进出照抄 glass-input.tsx，抖动与错误胶囊照抄 INPUT_SHAKE / INPUT_ERROR。
// 数值不要随手调。
#include "lg/Input.h"
#include "lg/Type.h"
#include "lg/Core.h"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <cwchar>

namespace lg {

namespace {
constexpr float kDropletGap = 0.25f;                     // glass-layer.tsx DROPLET_GAP
constexpr float kApart = 1.25f;                          // glass-input.tsx APART
constexpr kit::SpringParam kDropletOut{5.0f, 0.72f};     // SPRINGS.dropletOut
constexpr kit::SpringParam kDropletIn{13.0f, 0.7f};      // SPRINGS.dropletIn
constexpr float kRoomTime = 0.3f;                        // duration-300 ease-[cubic-bezier(.2,.8,.2,1)]
constexpr float kCrossIn = 0.3f, kCrossDelay = 0.15f, kCrossOut = 0.15f;
constexpr float kShakeTime = 0.2f;                       // INPUT_SHAKE
constexpr float kShakeX[6] = {0.0f, -2.0f, 2.0f, -2.0f, 2.0f, 0.0f};
// INPUT_ERROR
constexpr float kPillFromY = 20.0f, kPillFromScale = 0.9f, kPillFromBlur = 4.0f;
constexpr float kPillLeaveY = -20.0f, kPillLeaveScale = 1.4f, kPillLeaveBlur = 12.0f, kPillLeaveTime = 0.3f;
constexpr float kBounce = 0.2f, kVisualDuration = 0.2f;
// Search 的输入框玻璃（glass-input.tsx OPTICS）
constexpr float kTint = 0.74f;
constexpr float kOutline = 0.13f;
// 液滴与输入框相邻时投影会叠加，减小下移和不透明度，避免盖住表单的说明文字。
constexpr float kShadow = 0.82f, kShadowSoftness = 3.2f, kShadowOffset = 0.72f;
constexpr float kFrostMip = 2.6f;                        // blur 3.5px

float Lerp(float a, float b, float t) noexcept { return a + (b - a) * t; }

float Bezier(float x1, float y1, float x2, float y2, float x) noexcept {
    x = std::clamp(x, 0.0f, 1.0f);
    auto bx = [&](float t) { return 3.0f * (1 - t) * (1 - t) * t * x1 + 3.0f * (1 - t) * t * t * x2 + t * t * t; };
    auto by = [&](float t) { return 3.0f * (1 - t) * (1 - t) * t * y1 + 3.0f * (1 - t) * t * t * y2 + t * t * t; };
    float lo = 0.0f, hi = 1.0f, t = x;
    for (int i = 0; i < 24; ++i) {
        t = (lo + hi) * 0.5f;
        if (bx(t) < x) lo = t;
        else hi = t;
    }
    return by(t);
}
float EaseSoft(float x) noexcept { return Bezier(0.2f, 0.8f, 0.2f, 1.0f, x); }
float EaseIn(float x) noexcept { return Bezier(0.42f, 0.0f, 1.0f, 1.0f, x); }
float EaseOut(float x) noexcept { return Bezier(0.0f, 0.0f, 0.58f, 1.0f, x); }

// motion 的弹簧（bounce, visualDuration）：stiffness (2π / 1.2vd)²、damping 2(1 − bounce)√k、mass 1。
struct SpringCurve {
    float omega, zeta, damped, seconds;
};
SpringCurve PillSpring() noexcept {
    SpringCurve c{};
    c.omega = 6.28318530718f / (kVisualDuration * 1.2f);
    c.zeta = std::clamp(1.0f - kBounce, 0.05f, 1.0f);
    c.damped = c.omega * std::sqrt(std::max(1e-6f, 1.0f - c.zeta * c.zeta));
    c.seconds = std::log(1000.0f * std::hypot(1.0f, (c.zeta * c.omega) / c.damped)) / (c.zeta * c.omega);
    return c;
}
float SpringAt(const SpringCurve& c, float t) noexcept {
    if (t >= c.seconds) return 1.0f;
    const float left = std::exp(-c.zeta * c.omega * t) *
                       (std::cos(c.damped * t) + ((c.zeta * c.omega) / c.damped) * std::sin(c.damped * t));
    return 1.0f - left;
}

lg::Color WithAlpha(lg::Color c, float a) noexcept {
    c.a *= a;
    return c;
}
}  // namespace

Input::Metrics Input::MetricsOf(InputSize size) noexcept {
    switch (size) {
    case InputSize::Small: return {32.0f, 12.0f, type::kBody, 14.0f};
    case InputSize::Large: return {48.0f, 18.0f, type::kSubtitle, 18.0f};
    default: return {40.0f, 16.0f, type::kBody, 16.0f};
    }
}

Input::Input() {
    Chrome(false);
    Restyle();
}

Input::Input(std::wstring_view placeholder, InputSize size) : Input() {
    size_ = size;
    Placeholder(placeholder);
    Restyle();
}

Input::~Input() = default;

void Input::Restyle() {
    const Metrics m = MetricsOf(size_);
    lg::TextTypography t;
    t.family = std::wstring(OverlayFontFamily());
    t.size = m.font;
    t.weight = 500;   // font-medium
    Typography(t);
    probe_.Set(L"Mg", m.font, 500);
    placeholder_run_.Set(placeholder_text_, m.font, 400);
    start_run_.Set(start_text_, m.font, 500);
    end_run_.Set(end_text_, m.font, 500);
    label_run_.Set(label_text_, type::kBody, type::kMedium);
    const float top = Band() + std::max(0.0f, (m.h - probe_.Size().h) * 0.5f);
    if (std::fabs(top - laid_pad_top_) > 0.01f) {
        laid_pad_top_ = top;
        ContentPadding(top);   // PadTop 取它；PadLeft / PadRight 由本类覆写
    }
    SelectionFill({0.196f, 0.569f, 1.0f, 0.3f});
    RelayoutParent();
    Invalidate();
}

Input& Input::SizeClass(InputSize size) {
    size_ = size;
    Restyle();
    return *this;
}

Input& Input::Placeholder(std::wstring_view text) {
    placeholder_text_ = std::wstring(text);
    TextBox::Placeholder(text);   // 读屏名
    Restyle();
    return *this;
}

Input& Input::Label(std::wstring_view text) {
    label_text_ = std::wstring(text);
    AccessibleName(text);
    Restyle();
    return *this;
}

Input& Input::Start(std::wstring_view text) {
    start_text_ = std::wstring(text);
    start_icon_ = lg::Icon::None;
    Restyle();
    return *this;
}

Input& Input::StartIcon(lg::Icon icon) {
    start_icon_ = icon;
    start_text_.clear();
    Restyle();
    return *this;
}

Input& Input::End(std::wstring_view text) {
    end_text_ = std::wstring(text);
    end_icon_ = lg::Icon::None;
    Restyle();
    return *this;
}

Input& Input::EndIcon(lg::Icon icon) {
    end_icon_ = icon;
    end_text_.clear();
    Restyle();
    return *this;
}

Input& Input::Clearable(bool value) {
    clearable_ = value;
    Invalidate();
    return *this;
}

Input& Input::Width(float w) {
    width_ = std::max(48.0f, w);
    RelayoutParent();
    return *this;
}

// ---- 布局 ----

lg::Size Input::Measure(lg::Size available, const lg::Theme& theme) {
    (void)theme;
    const Metrics m = MetricsOf(size_);
    float w = width_;
    if (rt::Bounded(available.w)) w = std::min(w, available.w);
    return {w, m.h + Band() * 2.0f};
}

float Input::PadLeft() const {
    const Metrics m = MetricsOf(size_);
    float l = m.pad;
    if (start_icon_ != lg::Icon::None) l += m.icon + 8.0f;
    else if (!start_text_.empty()) l += start_run_.Size().w + 8.0f;
    return l;
}

float Input::PadRight() const {
    const Metrics m = MetricsOf(size_);
    float r = m.pad;
    if (end_icon_ != lg::Icon::None) r += m.icon + 8.0f;
    else if (!end_text_.empty()) r += end_run_.Size().w + 8.0f;
    r += Lerp(room_from_, room_to_, EaseSoft(room_t_));
    return r;
}

bool Input::Out() const noexcept {
    switch (action_) {
    case Action::Step: return show_stepper_ && CanInteract() && !ReadOnly();
    case Action::Reveal: return !Text().empty() && CanInteract();           // 有字才需要看
    default: return clearable_ && !Text().empty() && CanInteract() && !ReadOnly();
    }
}

float Input::ShakeX() const noexcept {
    if (shake_t_ < 0.0f) return 0.0f;
    const float seg = kShakeTime / 5.0f;
    const int i = std::min(4, static_cast<int>(shake_t_ / seg));
    const float u = (shake_t_ - seg * static_cast<float>(i)) / seg;
    return Lerp(kShakeX[i], kShakeX[i + 1], EaseIn(u));
}

lg::Rect Input::Field() const noexcept {
    const Metrics m = MetricsOf(size_);
    return {absolute_.x + ShakeX(), absolute_.y + Band(), absolute_.w, m.h};
}

lg::Rect Input::DropRect() const noexcept {
    const Metrics m = MetricsOf(size_);
    return {absolute_.w - m.h, Band(), m.h, m.h};   // 局部坐标
}

bool Input::InDrop(lg::Point p) const noexcept {
    if (!out_) return false;
    const lg::Rect d = DropRect();
    const float cx = d.x + d.w * 0.5f, cy = d.y + d.h * 0.5f;
    return std::hypot(p.x - cx, p.y - cy) <= d.w * 0.5f;
}

// ---- 动作 ----

Input& Input::Password(bool on) {
    action_ = on ? Action::Reveal : Action::Clear;
    revealed_ = false;
    TextBox::Password(on);
    Prime();
    Invalidate();
    return *this;
}

void Input::Reveal(bool on) {
    if (action_ != Action::Reveal || on == revealed_) return;
    revealed_ = on;
    TextBox::Password(!on);
    flip_ = MotionScale() > 0.0f ? 1.0f : 0.0f;
    Animate();
    Invalidate();
}

Input& Input::Number(double min, double max, double step, int decimals) {
    if (!std::isfinite(min) || !std::isfinite(max)) return *this;
    action_ = Action::Step;
    min_ = std::min(min, max);
    max_ = std::max(min, max);
    step_ = step > 0.0 && std::isfinite(step) ? step : 1.0;
    decimals_ = std::clamp(decimals, 0, 6);
    value_ = std::clamp(value_, min_, max_);
    ShowValue();
    Prime();
    return *this;
}

Input& Input::Value(double v) {
    if (!std::isfinite(v) || (action_ == Action::Step && decimals_ == 0 && std::trunc(v) != v)) return *this;
    value_ = std::clamp(v, min_, max_);
    ShowValue();
    return *this;
}

void Input::ShowValue() {
    // 固定小数点，与进程区域设置无关。最大有限 double 需要 309 个整数位。
    char buf[328];
    const auto result = std::to_chars(buf, buf + sizeof(buf), value_, std::chars_format::fixed, decimals_);
    if (result.ec != std::errc{}) return;
    Text(std::wstring(buf, result.ptr));
    Select(Text().size(), Text().size());
    Invalidate();
}

Input& Input::ShowStepper(bool on) {
    show_stepper_ = on;
    Prime();
    Invalidate();
    return *this;
}

bool Input::ParseNumber(double& value) const {
    if (action_ != Action::Step || Composing()) return false;
    const std::wstring& t = Text();
    if (t.empty() || t.back() == L'.') return false;
    const size_t dot = t.find(L'.');
    if (dot != std::wstring::npos && t.size() - dot - 1 > static_cast<size_t>(decimals_)) return false;
    if (t.find_first_not_of(L"0123456789.-") != std::wstring::npos) return false;
    std::string ascii;
    ascii.reserve(t.size());
    for (wchar_t ch : t) ascii.push_back(static_cast<char>(ch));
    const char* last = ascii.data() + ascii.size();
    const auto result = std::from_chars(ascii.data(), last, value, std::chars_format::fixed);
    return result.ec == std::errc{} && result.ptr == last && std::isfinite(value);
}

bool Input::TryValue(double& value) const {
    double v;
    if (!ParseNumber(v) || v < min_ || v > max_) return false;
    value = v;
    return true;
}

bool Input::Commit() {
    if (action_ != Action::Step || Composing()) return false;
    double v;
    if (!ParseNumber(v) || (!auto_correct_ && (v < min_ || v > max_))) {
        Shake();
        if (auto_correct_) ShowValue();
        return false;
    }
    const double old = value_;
    value_ = std::clamp(v, min_, max_);
    ShowValue();
    if (value_ != old && on_value_) on_value_(value_);
    return true;
}

void Input::Step(int dir) {
    if (action_ != Action::Step || dir == 0 || ReadOnly() || !CanInteract()) return;
    lg::WeakRef<Input> self(this);
    if (!Commit() || !self) return;
    const double old = value_;
    // 落到步长网格上（从 min 起算），再走一步。
    const double k = std::round((value_ - min_) / step_);
    const double next = min_ + (k + static_cast<double>(dir)) * step_;
    if (!std::isfinite(next) || (!auto_correct_ && (next < min_ || next > max_))) {
        Shake();
        return;
    }
    value_ = std::clamp(next, min_, max_);
    if (value_ == old) {
        Shake();   // 到头了
        return;
    }
    ShowValue();
    if (on_value_) on_value_(value_);
}

int Input::HalfAt(lg::Point local) const noexcept {
    const lg::Rect d = DropRect();
    return local.y < d.y + d.h * 0.5f ? 1 : -1;
}

bool Input::OnKey(uint32_t vk) {
    if (action_ == Action::Step) {
        if (Composing()) return false;
        if (vk == 38) { Step(1); return true; }    // VK_UP
        if (vk == 40) { Step(-1); return true; }   // VK_DOWN
        if (vk == 13) {
            lg::WeakRef<Input> self(this);
            if (!Commit() || !self) return true;
        }
    }
    return TextBox::OnKey(vk);
}

bool Input::OnChar(wchar_t ch) {
    if (action_ == Action::Step && ch >= 0x20) {
        const bool ok = (ch >= L'0' && ch <= L'9') || ch == L'.' || (ch == L'-' && min_ < 0.0);
        if (!ok) return true;   // 吞掉
    }
    return TextBox::OnChar(ch);
}

void Input::OnFocusChanged(bool focused) {
    const bool commit = !focused && action_ == Action::Step && commit_on_blur_ && !Composing();
    lg::WeakRef<Input> self(this);
    TextBox::OnFocusChanged(focused);
    if (self && commit) Commit();
}

void Input::Clear() {
    if (Text().empty()) return;
    PushUndo();
    Select(0, Text().size());
    DeleteSelection();
    NotifyChanged();
    Focus();
    Invalidate();
}

void Input::Shake() {
    if (!shakes_ || MotionScale() <= 0.0f) return;
    // 第一次提交会连来两次（浏览器的校验与 Field 的），抖动刚开始时第二次放过。
    if (shake_t_ >= 0.0f && shake_t_ < 0.06f) return;
    shake_t_ = 0.0f;
    Animate();
}

bool Input::Check() {
    if (!validator_) return true;
    const std::wstring message = validator_(Text());
    if (message.empty()) {
        Error({});
        return true;
    }
    Shake();
    Error(message);
    return false;
}

void Input::Error(std::wstring_view message, float hide_after) {
    // 正在显示的都离开（从当时的样子出发）；有新内容就再来一颗，叠在同一格里。
    for (Pill& p : pills_) {
        if (p.leaving) continue;
        const PillLook l = LookOf(p);
        p.leaving = true;
        p.out = 0.0f;
        p.from_y = l.y;
        p.from_s = l.scale;
        p.from_b = l.blur;
        p.from_o = l.opacity;
    }
    if (!message.empty()) {
        Pill p;
        p.text = std::wstring(message);
        p.run.Set(p.text, type::kBody, type::kRegular);
        p.hold = hide_after;
        pills_.push_back(std::move(p));
    }
    TellShown();
    Animate();
    Invalidate();
}

bool Input::ErrorShown() const noexcept {
    for (const Pill& p : pills_) {
        if (!p.leaving) return true;
    }
    return false;
}

void Input::TellShown() {
    const bool shown = ErrorShown();
    if (shown == told_shown_) return;
    told_shown_ = shown;
    if (shown_changed_) shown_changed_(shown);
}

Input::PillLook Input::LookOf(const Pill& p) const noexcept {
    if (MotionScale() <= 0.0f) return {0.0f, 1.0f, 0.0f, p.leaving ? 0.0f : 1.0f};
    if (p.leaving) {
        const float k = EaseOut(p.out / kPillLeaveTime);
        return {Lerp(p.from_y, kPillLeaveY, k), Lerp(p.from_s, kPillLeaveScale, k), Lerp(p.from_b, kPillLeaveBlur, k),
                Lerp(p.from_o, 0.0f, k)};
    }
    static const SpringCurve curve = PillSpring();
    const float k = SpringAt(curve, p.age);
    return {Lerp(kPillFromY, 0.0f, k), Lerp(kPillFromScale, 1.0f, k), std::max(0.0f, Lerp(kPillFromBlur, 0.0f, k)),
            std::clamp(k, 0.0f, 1.0f)};
}

// ---- 动画 ----

bool Input::OnAnimate(float dt) {
    const bool base = TextBox::OnAnimate(dt);
    dt = std::min(dt, 0.05f);
    const bool still = MotionScale() <= 0.0f;
    bool moving = false;
    if (still) {
        drop_.Snap(out_ ? 1.0f : 0.0f);
        closing_ = out_ ? 0.0f : 1.0f;
        room_t_ = cross_t_ = 1.0f;
        cross_wait_ = 0.0f;
        shake_t_ = -1.0f;
        light_.Snap(holding_ ? 1.0f : 0.0f);
        aim_mix_ = hover_ ? 1.0f : 0.0f;
        flip_ = 0.0f;
        if (half_down_ == 0) nudge_ = 0.0f;
    } else {
        moving = drop_.Step(out_ ? 1.0f : 0.0f, out_ ? kDropletOut : kDropletIn, dt) || moving;
        closing_ = kit::Saturate(closing_ + (out_ ? -1.0f : 1.0f) * dt * 12.0f);
        if (closing_ > 0.0f && closing_ < 1.0f) moving = true;
        if (room_t_ < 1.0f) {
            room_t_ = std::min(1.0f, room_t_ + dt / kRoomTime);
            moving = true;
        }
        if (cross_wait_ > 0.0f) {
            cross_wait_ = std::max(0.0f, cross_wait_ - dt);
            moving = true;
        } else if (cross_t_ < 1.0f) {
            cross_t_ = std::min(1.0f, cross_t_ + dt / (cross_to_ > cross_from_ ? kCrossIn : kCrossOut));
            moving = true;
        }
        if (shake_t_ >= 0.0f) {
            shake_t_ += dt;
            if (shake_t_ >= kShakeTime) shake_t_ = -1.0f;
            moving = true;
        }
        moving = light_.Step(holding_ ? 1.0f : 0.0f, holding_ ? kit::kLight.rise : kit::kLight.fade, dt) || moving;
        if (flip_ > 0.0f) {
            flip_ = std::max(0.0f, flip_ - dt / 0.28f);
            moving = true;
        }
        if (nudge_ > 0.0f && half_down_ == 0) {
            nudge_ = std::max(0.0f, nudge_ - dt / 0.18f);
            moving = true;
        }
        const float aim = hover_ ? 1.0f : 0.0f;
        aim_mix_ += (aim - aim_mix_) * std::min(1.0f, dt * 10.0f);
        if (std::fabs(aim_mix_ - aim) < 0.002f) aim_mix_ = aim;
        else moving = true;
    }
    // 错误胶囊
    bool changed = false;
    for (Pill& p : pills_) {
        if (p.leaving) {
            p.out += dt;
        } else {
            p.age += dt;
            if (p.hold > 0.0f && p.age >= p.hold) {
                const PillLook l = LookOf(p);
                p.leaving = true;
                p.out = 0.0f;
                p.from_y = l.y;
                p.from_s = l.scale;
                p.from_b = l.blur;
                p.from_o = l.opacity;
                changed = true;
            }
        }
    }
    const size_t before = pills_.size();
    pills_.erase(std::remove_if(pills_.begin(), pills_.end(),
                                [still](const Pill& p) { return p.leaving && (still || p.out >= kPillLeaveTime); }),
                 pills_.end());
    if (changed || before != pills_.size()) TellShown();
    if (!pills_.empty()) moving = true;   // 停留的胶囊也要计时
    Invalidate();
    return base || moving;
}

// ---- 指针 ----

void Input::OnMouseEnter() {
    TextBox::OnMouseEnter();
    hover_ = true;
    Animate();
}

void Input::OnMouseLeave() {
    TextBox::OnMouseLeave();
    hover_ = false;
    Animate();
}

void Input::OnMouseDown(lg::Point local, uint32_t buttons) {
    if (buttons & rt::kMouseRight) {
        TextBox::OnMouseDown(local, buttons);
        return;
    }
    pointer_ = local;
    // LIGHT：任何玻璃被按住时按点处的白光（相对框中心）。
    const Metrics m = MetricsOf(size_);
    const lg::Rect f = Field();
    const float lx = local.x - (f.x - absolute_.x + f.w * 0.5f), ly = local.y - (Band() + m.h * 0.5f);
    light_at_ = {std::clamp(lx, -f.w * 0.5f, f.w * 0.5f), std::clamp(ly, -m.h * 0.5f, m.h * 0.5f)};
    holding_ = true;
    Animate();
    if (InDrop(local)) {
        drop_down_ = true;
        if (action_ == Action::Step) {
            half_down_ = HalfAt(local);
            nudge_ = 1.0f;
        }
        return;
    }
    TextBox::OnMouseDown(local, buttons);
}

void Input::OnMouseMove(lg::Point local, uint32_t buttons) {
    pointer_ = local;
    if (hover_) Animate();
    if (drop_down_) return;
    TextBox::OnMouseMove(local, buttons);
}

void Input::OnMouseUp(lg::Point local, uint32_t buttons) {
    holding_ = false;
    Animate();
    if (drop_down_) {
        drop_down_ = false;
        const int half = half_down_;
        half_down_ = 0;
        if (InDrop(local)) {
            if (action_ == Action::Reveal) Reveal(!revealed_);
            else if (action_ == Action::Step) Step(half != 0 ? half : HalfAt(local));
            else Clear();
        }
        return;
    }
    TextBox::OnMouseUp(local, buttons);
}

lg::CursorShape Input::CursorAt(lg::Point local) const {
    if (InDrop(local)) return lg::CursorShape::Hand;
    return TextBox::CursorAt(local);
}

// ---- 绘制 ----

void Input::Prime() {
    // 构造期还没有时钟，等挂入控件树后由 Prepare 启动液滴和文字让位动画。
    if (!HostOf()) return;
    const bool out = Out();
    if (out != out_) {
        out_ = out;
        const Metrics m = MetricsOf(size_);
        room_from_ = Lerp(room_from_, room_to_, EaseSoft(room_t_));
        room_to_ = out ? m.h * kApart - m.pad * 0.5f : 0.0f;
        room_t_ = 0.0f;
        cross_from_ = Lerp(cross_from_, cross_to_, EaseSoft(cross_t_));
        cross_to_ = out ? 1.0f : 0.0f;
        cross_t_ = 0.0f;
        cross_wait_ = out ? kCrossDelay : 0.0f;
        Animate();
    }
}

void Input::PaintGlass(lg::Painter& painter, const lg::Theme& theme, const lg::Rect& f, bool dark) {
    const Metrics m = MetricsOf(size_);
    const float h = m.h;
    const float t = std::clamp(drop_.x, 0.0f, 1.06f);
    const float pull = h * (1.0f + kDropletGap) * t;
    const lg::Rect body{f.x, f.y, std::max(h, f.w - pull), h};
    const lg::Rect drop{f.Right() - h, f.y, h, h};
    const bool has_drop = HasDrop() && t > 0.001f;
    float k = 0.0f;
    if (has_drop) {
        const float hy = h * 0.5f;
        const float bridge = h * 0.34f * kit::Smooth(0.0f, 0.15f, t) * (1.0f - kit::Smooth(0.8f, 1.0f, t));
        const float dip = std::hypot(hy, pull * 0.5f) - hy;
        k = Lerp(bridge, std::min(bridge, 4.0f * dip), closing_);
    }

    under_buf_.clear();
    if (under_) under_(f.Inset(-24.0f, -24.0f), under_buf_);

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

    GlassPaint g;
    g.shape = {body, h * 0.5f};
    g.material = mat;
    g.rest_height = h;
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
        g.lens = kit::LayerLens(h, 0.0f, look);
        g.lens.shadow_opacity = 0.12f * 0.55f * kShadow;
        g.lens.shadow_softness = 34.0f * 0.6f * kShadowSoftness;
        g.lens.shadow_offset = 22.0f * 0.5f * kShadowOffset;
        if (!mat.tinted) {
            g.lens.blur_center = kFrostMip;
            g.lens.blur_edge = kFrostMip;
        }
    }
    // 指针光向 + LIGHT（相对各自玻璃中心）
    {
        const float cx = body.x + body.w * 0.5f, cy = body.y + body.h * 0.5f;
        const float dx = absolute_.x + pointer_.x - cx, dy = absolute_.y + pointer_.y - cy;
        g.light.aim = std::hypot(dx, dy) > 0.5f
                          ? std::round(std::atan2(dy, dx) * (360.0f / 3.14159265f)) * (3.14159265f / 360.0f)
                          : -1.5707963f;
        g.light.aim_mix = aim_mix_;
        const float shine = kit::Saturate(light_.x);
        if (shine > 0.0f) {
            const float side = std::max(f.w, h) * 0.5f;
            // light_at_ 相对整框中心；换算到本体中心。
            g.light.light = {light_at_.x + (f.x + f.w * 0.5f) - cx, light_at_.y};
            g.light.light_radius = std::clamp(kit::kLight.size * 2.0f * side, kit::kLight.size_min, kit::kLight.size_max);
            g.light.light_white = shine * (dark ? kit::kLight.strength_dark : kit::kLight.strength);
        }
    }
    const GlassShape body_shape{body, h * 0.5f};
    const GlassShape drop_shape{drop, h * 0.5f};
    if (has_drop) {
        g.neighbors = &drop_shape;
        g.neighbor_count = 1;
        g.smooth_k = k;
    }
    g.overlays = under_buf_.data();
    g.overlay_count = static_cast<int>(std::min<size_t>(under_buf_.size(), kMaxGlassOverlays));
    lg::PaintGlass(painter, *this, g);
    if (has_drop) {
        GlassPaint d = g;
        d.shape = drop_shape;
        d.neighbors = &body_shape;
        d.neighbor_count = 1;
        const float dx = (body.x + body.w * 0.5f) - (drop.x + drop.w * 0.5f);
        d.light.light.x += dx;
        lg::PaintGlass(painter, *this, d);
    }
    // 内描边留在输入槽中，窄栏与表格裁剪时仍能看全，避开分离中的清除按钮。
    if (FocusVisible()) DrawFocusRing(painter, body, h * 0.5f, -2.0f);
    else if (HasFocus() && CanInteract()) {
        auto color = PageOf(*this, theme).ring;
        color.a *= 0.65f;
        painter.StrokeRoundedRect(body.Inset(0.75f, 0.75f), h * 0.5f - 0.75f, color, 1.25f);
    }
}

void Input::PaintExtras(lg::Painter& painter, const lg::Theme& theme, bool prepare) {
    const Metrics m = MetricsOf(size_);
    const bool dark = PageOf(*this, theme).dark;
    const lg::Rect f = Field();
    lg::Color ink = dark ? lg::Color{1.0f, 1.0f, 1.0f, 1.0f} : neutral::k900;
    // 前后缀还会再乘 0.6，禁用数值的单位也应清晰可辨。
    if (!CanInteract()) ink.a *= 0.68f;
    const lg::Color back = PageOf(*this, theme).stage;

    // Start / End：60% 不透明
    if (start_icon_ != lg::Icon::None) {
        if (!prepare) DrawIcon(painter, start_icon_, {f.x + m.pad, f.y + (m.h - m.icon) * 0.5f, m.icon, m.icon}, WithAlpha(ink, 0.6f));
    } else if (!start_text_.empty()) {
        const lg::Point o{f.x + m.pad, f.y + (m.h - start_run_.Size().h) * 0.5f};
        if (prepare) start_run_.Prepare(painter, o, WithAlpha(ink, 0.6f), back);
        else start_run_.Draw(painter, o, WithAlpha(ink, 0.6f), back);
    }
    const float room = Lerp(room_from_, room_to_, EaseSoft(room_t_));
    if (end_icon_ != lg::Icon::None) {
        const float x = f.Right() - m.pad - room - m.icon;
        if (!prepare) DrawIcon(painter, end_icon_, {x, f.y + (m.h - m.icon) * 0.5f, m.icon, m.icon}, WithAlpha(ink, 0.6f));
    } else if (!end_text_.empty()) {
        const lg::Point o{f.Right() - m.pad - room - end_run_.Size().w, f.y + (m.h - end_run_.Size().h) * 0.5f};
        if (prepare) end_run_.Prepare(painter, o, WithAlpha(ink, 0.6f), back);
        else end_run_.Draw(painter, o, WithAlpha(ink, 0.6f), back);
    }

    // 占位符（placeholder:font-normal placeholder:text-current/50）
    if (Text().empty() && !Composing() && !placeholder_text_.empty()) {
        const lg::Point o{f.x + PadLeft(), f.y + (m.h - placeholder_run_.Size().h) * 0.5f};
        const float right = f.Right() - PadRight();
        if (prepare) {
            placeholder_run_.Prepare(painter, o, WithAlpha(ink, 0.5f), back);
        } else {
            painter.PushClip({o.x, f.y, std::max(1.0f, right - o.x), m.h});
            placeholder_run_.Draw(painter, o, WithAlpha(ink, 0.5f), back);
            painter.PopClip();
        }
    }

    // 标签（FieldLabel：bottom-full mb-2 px-4，text-sm font-medium）
    if (!label_text_.empty()) {
        const lg::Point o{f.x + 16.0f, f.y - 8.0f - 20.0f + (20.0f - label_run_.Size().h) * 0.5f};
        if (prepare) label_run_.Prepare(painter, o, ink, back);
        else label_run_.Draw(painter, o, ink, back);
    }

    // 错误胶囊：rounded-full px-3.5 py-1.5 text-sm leading-5 tracking-[0.02em]；
    // 亮 bg #CE2C3C1F 字 #A12D39，暗 bg #FF5C6C29 字 #FFA3AC。位置：框下 8（mt-2）+ 4（top-1），水平居中。
    for (Pill& p : pills_) {
        const PillLook l = LookOf(p);
        if (l.opacity <= 0.003f) continue;
        const lg::Size ts = p.run.Size();
        const float pw = ts.w + 28.0f, ph = 32.0f;
        const float cx = f.x + f.w * 0.5f, top = f.Bottom() + 12.0f + l.y;
        const lg::Rect pr{cx - pw * 0.5f, top, pw, ph};
        const lg::Color fill = dark ? lg::Color{1.0f, 0.361f, 0.424f, 0.161f} : lg::Color{0.808f, 0.173f, 0.235f, 0.122f};
        const lg::Color text = dark ? lg::Color{1.0f, 0.639f, 0.675f, 1.0f} : lg::Color{0.631f, 0.176f, 0.224f, 1.0f};
        const float op = std::clamp(l.opacity, 0.0f, 1.0f);
        const lg::Point center{pr.x + pw * 0.5f, pr.y + ph * 0.5f};
        const bool scaled = std::fabs(l.scale - 1.0f) > 1e-3f;
        if (scaled) painter.PushScale(center, l.scale, l.scale);
        const lg::Point to{pr.x + 14.0f, pr.y + (ph - ts.h) * 0.5f};
        if (prepare) {
            DrawRunBlurred(painter, p.run, to, WithAlpha(text, op), l.blur, true);   // 模糊在局部坐标里，PushScale 自会放大
        } else {
            // 底：模糊时向外晕开（圆角加大、透明度按面积摊薄）。
            const float b = l.blur;
            if (b > 0.3f) {
                const lg::Rect br = pr.Inset(-b * 0.5f, -b * 0.5f);
                painter.FillRoundedRect(br, br.h * 0.5f, WithAlpha(fill, op * (pw * ph) / (br.w * br.h)));
            } else {
                painter.FillRoundedRect(pr, ph * 0.5f, WithAlpha(fill, op));
            }
            DrawRunBlurred(painter, p.run, to, WithAlpha(text, op), b, false);
        }
        if (scaled) painter.PopTransform();
    }
}

void Input::Prepare(lg::Painter& painter, const lg::Theme& theme) {
    Prime();
    const bool dark = PageOf(*this, theme).dark;
    if (dark_ != static_cast<int>(dark)) {
        dark_ = dark ? 1 : 0;
        Foreground(dark ? lg::Color{1.0f, 1.0f, 1.0f, 1.0f} : neutral::k900);
        TextBackdrop(dark ? lg::Color{0.16f, 0.16f, 0.18f, 1.0f} : lg::Color{0.97f, 0.97f, 0.98f, 1.0f});
    }
    const float sx = ShakeX();
    if (sx != 0.0f) painter.PushTranslate(sx, 0.0f);
    TextBox::Prepare(painter, theme);
    if (sx != 0.0f) painter.PopTransform();
    PaintExtras(painter, theme, true);
}

void Input::Draw(lg::Painter& painter, const lg::Theme& theme) {
    const Metrics m = MetricsOf(size_);
    const bool dark = PageOf(*this, theme).dark;
    const lg::Rect f = Field();
    PaintGlass(painter, theme, f, dark);

    // 文字：只在文字区里（网站的 input 元素到让位的 spacer 为止）。
    const float l = f.x + PadLeft() - 1.0f, r = f.Right() - PadRight() + 1.0f;
    painter.PushClip({l, f.y, std::max(1.0f, r - l), m.h});
    const float sx = ShakeX();
    if (sx != 0.0f) painter.PushTranslate(sx, 0.0f);
    TextBox::Draw(painter, theme);
    if (sx != 0.0f) painter.PopTransform();
    painter.PopClip();

    PaintExtras(painter, theme, false);

    // 液滴里的符号：等液滴掐出来再从模糊里出来（scale .4→1，opacity →0.7，blur 6→0）。
    const float p = kit::Saturate(Lerp(cross_from_, cross_to_, EaseSoft(cross_t_)));
    if (HasDrop() && p > 0.003f) {
        lg::Color ink = dark ? lg::Color{1.0f, 1.0f, 1.0f, 1.0f} : neutral::k900;
        ink.a = 0.7f * p;
        const float cx = f.Right() - m.h * 0.5f, cy = f.y + m.h * 0.5f;
        if (action_ == Action::Reveal) {
            // 眼睛：翻面时先收窄模糊再展开（像翻过来的一页）。
            const float fl = kit::Saturate(flip_);
            const float squash = 1.0f - 0.55f * std::sin(fl * 3.14159265f);
            const float s = m.icon * Lerp(0.4f, 1.0f, p);
            const lg::Icon icon = revealed_ ? lg::Icon::ViewOff : lg::Icon::Eye;
            DrawIconBlurred(painter, icon, {cx - s * 0.5f * squash, cy - s * 0.5f, s * squash, s}, ink,
                            Lerp(6.0f, 0.0f, p) + 3.0f * std::sin(fl * 3.14159265f));
        } else if (action_ == Action::Step) {
            const float s = m.icon * 0.78f * Lerp(0.4f, 1.0f, p);
            const float gap = m.h * 0.17f;
            const float up = half_down_ > 0 ? 1.5f * nudge_ : 0.0f, dn = half_down_ < 0 ? 1.5f * nudge_ : 0.0f;
            const lg::Color iu = value_ >= max_ ? lg::Color{ink.r, ink.g, ink.b, ink.a * 0.35f} : ink;
            const lg::Color id = value_ <= min_ ? lg::Color{ink.r, ink.g, ink.b, ink.a * 0.35f} : ink;
            DrawIconBlurred(painter, lg::Icon::KitChevronUp, {cx - s * 0.5f, cy - gap - s * 0.5f - up, s, s}, iu, Lerp(6.0f, 0.0f, p));
            DrawIconBlurred(painter, lg::Icon::KitChevronDown, {cx - s * 0.5f, cy + gap - s * 0.5f + dn, s, s}, id, Lerp(6.0f, 0.0f, p));
        } else {
            const float s = m.icon * Lerp(0.4f, 1.0f, p);
            DrawIconBlurred(painter, lg::Icon::KitCross, {cx - s * 0.5f, cy - s * 0.5f, s, s}, ink, Lerp(6.0f, 0.0f, p));
        }
    }
}

}  // namespace lg
