// action_button.cpp —— 异步动作按钮。液滴的分开 / 融回、点头、成功时的鼓起与内容拉伸逐项照抄
// glass-layer.tsx（droplet / pulse / nod，SPRINGS.dropletOut / dropletIn，PULSE_BEND），
// 文字与图标的更换照抄 glass-action-button.tsx 与 engine.ts TEMPO_CSS（quick）。数值不要随手调。
#include "lg/ActionButton.h"
#include "lg/Type.h"
#include "lg/GlassPaint.h"
#include "lg/Core.h"
#include "lg/Window.h"
#include <algorithm>
#include <cmath>

namespace lg {

namespace {
constexpr uint32_t kVkReturn = 0x0D;
constexpr uint32_t kVkSpace = 0x20;

// glass-layer.tsx
constexpr float kDropletGap = 0.25f;
constexpr float kPulse = 0.16f;
constexpr float kNodAt = 0.15f;
constexpr float kPulseKickX = 24.0f, kPulseKickY = 20.0f;
constexpr float kBendAmount = 0.5f, kBendIn = 30.0f, kBendOut = 5.0f, kBendEven = 4.0f, kBendBack = 12.0f;
constexpr kit::SpringParam kDropletOut{5.0f, 0.72f};
constexpr kit::SpringParam kDropletIn{13.0f, 0.7f};
// glass-action-button.tsx
constexpr float kLetterTime = 0.25f, kLetterGap = 0.01f;   // quick：0.25 s，cubic-bezier(.23,1,.32,1)
constexpr float kRise = 0.25f;                             // glass-in（quick）
constexpr float kCheck = 0.54f;
constexpr float kCheckDelay = 0.12f, kCheckDraw = 0.42f;   // glass-draw：.42s cubic-bezier(.65,0,.35,1) .12s
constexpr float kSuccessWait = 0.6f;
constexpr float kMergedShift = 3.0f;
constexpr float kSpinTurn = 0.8f;                          // glass-spin .8s linear
constexpr float kTransition = 0.3f;                        // duration-300 ease-[cubic-bezier(.2,.8,.2,1)]

float Lerp(float a, float b, float t) noexcept { return a + (b - a) * t; }

// CSS cubic-bezier(x1,y1,x2,y2)：按 x 解出 t 再取 y。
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
float EaseStrong(float x) noexcept { return Bezier(0.23f, 1.0f, 0.32f, 1.0f, x); }
float EaseSoft(float x) noexcept { return Bezier(0.2f, 0.8f, 0.2f, 1.0f, x); }
float EaseDraw(float x) noexcept { return Bezier(0.65f, 0.0f, 0.35f, 1.0f, x); }
}  // namespace

// ---- Tween ----

float ActionButton::Tween::Value() const noexcept { return Lerp(from, to, EaseSoft(t)); }
void ActionButton::Tween::Go(float target) noexcept {
    if (std::fabs(target - to) < 1e-4f) return;
    from = Value();
    to = target;
    t = 0.0f;
}
bool ActionButton::Tween::Step(float dt) noexcept {
    if (t >= 1.0f) return false;
    t = std::min(1.0f, t + dt / kTransition);
    return true;
}

// ---- 构造与属性 ----

ActionButton::ActionButton() = default;

ActionButton::ActionButton(std::wstring_view text, GlassSize size) : text_(text), size_(size) {
    const Metrics m = MetricsOf(size);
    spacer_ = {m.apart - m.merged, m.apart - m.merged, 1.0f};
}

ActionButton::~ActionButton() { *alive_ = false; }

ActionButton& ActionButton::Text(std::wstring_view text) {
    text_ = std::wstring(text);
    RelayoutParent();
    return *this;
}
ActionButton& ActionButton::PendingLabel(std::wstring_view text) {
    pending_ = std::wstring(text);
    return *this;
}
ActionButton& ActionButton::SuccessLabel(std::wstring_view text) {
    success_ = std::wstring(text);
    return *this;
}
ActionButton& ActionButton::ErrorLabel(std::wstring_view text) {
    error_text_ = std::wstring(text);
    return *this;
}
ActionButton& ActionButton::SizeClass(GlassSize size) {
    size_ = size;
    const Metrics m = MetricsOf(size);
    spacer_ = {m.apart - m.merged, m.apart - m.merged, 1.0f};
    if (state_ != ActionState::Idle) spacer_ = {0.0f, 0.0f, 1.0f};
    laid_w_ = -1.0f;
    RelayoutParent();
    return *this;
}
ActionButton& ActionButton::Icon(lg::Icon icon) {
    icon_ = icon;
    Invalidate();
    return *this;
}
ActionButton& ActionButton::Ink(lg::Color color) {
    ink_ = color;
    Invalidate();
    return *this;
}

ActionButton::Metrics ActionButton::MetricsOf(GlassSize size) noexcept {
    switch (size) {
    case GlassSize::Small: return {32.0f, 16.0f, type::kBody, 14.0f, 52.0f, 30.0f};
    case GlassSize::Large:
    case GlassSize::XLarge: return {48.0f, 24.0f, type::kSubtitle, 18.0f, 78.0f, 42.0f};
    default: return {40.0f, 20.0f, type::kBody, 16.0f, 65.0f, 36.0f};
    }
}

const std::wstring& ActionButton::LabelText() const {
    switch (state_) {
    case ActionState::Pending: return pending_.empty() ? text_ : pending_;
    case ActionState::Success: return success_.empty() ? text_ : success_;
    default: return failed_ && !error_text_.empty() ? error_text_ : text_;
    }
}

float ActionButton::HostWidth() const {
    const Metrics m = MetricsOf(size_);
    return m.pl + label_w_.Value() + m.merged + spacer_.Value();
}

lg::Size ActionButton::Measure(lg::Size, const lg::Theme&) {
    const Metrics m = MetricsOf(size_);
    const std::wstring& label = LabelText();
    probe_.Set(label, m.font, 600);
    label_w_target_ = probe_.Size().w;
    if (laid_w_ < 0.0f) {   // 第一次：直接到位（网站：只在第一次按下之后才有动画）
        label_w_ = {label_w_target_, label_w_target_, 1.0f};
        spacer_ = state_ == ActionState::Idle ? Tween{m.apart - m.merged, m.apart - m.merged, 1.0f} : Tween{0, 0, 1.0f};
    }
    laid_w_ = HostWidth();
    return {laid_w_, m.h};
}

// ---- 状态 ----

void ActionButton::SetState(ActionState s) {
    const bool was_idle = state_ == ActionState::Idle;
    state_ = s;
    const Metrics m = MetricsOf(size_);
    const bool idle = s == ActionState::Idle;
    // 文字一个字一个字换（图标从下方升起）；宽度缓动到新文字。
    letters_t_ = 0.0f;
    icon_t_ = 0.0f;
    probe_.Set(LabelText(), m.font, 600);
    label_w_.Go(probe_.Size().w);
    spacer_.Go(idle ? m.apart - m.merged : 0.0f);
    shift_.Go(idle ? 0.0f : 1.0f);
    // 液滴分开 / 融回：玻璃点一下头（融回时等两者合成一块再点）。
    if (was_idle != idle) {
        if (!idle && drop_.x >= kNodAt) nod_due_ = true;
        else PlayNod();
    }
    Animate();
    Invalidate();
}

void ActionButton::PlayNod() {
    nod_due_ = false;
    if (hovered_) {
        gx_.v += kPulseKickX;
        gy_.v += kPulseKickY;
    } else {
        nod_ = kPulse;
    }
}

float ActionButton::Swollen() const {
    const float n = static_cast<float>(LabelText().size());
    const float entrance = touched_ ? kLetterTime + kLetterGap * std::max(0.0f, n - 1.0f) : 0.0f;
    return std::max(entrance, touched_ ? kCheck : 0.0f) + kSuccessWait;
}

void ActionButton::Run() {
    if (state_ != ActionState::Idle || !Enabled()) return;
    const int id = ++run_id_;
    touched_ = true;
    failed_ = false;
    SetState(ActionState::Pending);
    if (!action_ && !sweep_) {
        Land();
        return;
    }
    std::weak_ptr<bool> alive = alive_;
    if (sweep_) {
        // 网站：sweepPage({ ...sweepFrom(button, from), colors, work: 动作, change: 落地成功 + 调用方的 change })。
        auto turn = [this, alive, id]() {
            const auto a = alive.lock();
            if (a && *a && id == run_id_ && state_ == ActionState::Pending) Land();
            if (sweep_change_) sweep_change_();
        };
        SweepDone done;
        if (GlassHost* host = FindGlassHost(*this)) {
            SweepOptions o;
            o.control = AbsoluteBounds();
            o.from = sweep_from_;
            o.colors = sweep_colors_;
            done = host->Sweep(o, turn);
        }
        if (!action_) {
            if (done) done(true);
            else turn();
            return;
        }
        action_([this, alive, id, done, turn](bool ok) {
            const auto a = alive.lock();
            if (!a || !*a || id != run_id_ || state_ != ActionState::Pending) {
                if (done) done(false);
                return;
            }
            if (!ok) {
                // 失败：页面放开，什么都不换。
                if (done) done(false);
                Fail();
                return;
            }
            if (done) done(true);
            else turn();
        });
        return;
    }
    action_([this, alive, id](bool ok) {
        const auto a = alive.lock();
        if (!a || !*a || id != run_id_ || state_ != ActionState::Pending) return;
        if (ok) Land();
        else Fail();
    });
}

void ActionButton::Land() {
    SetState(ActionState::Success);
    // pulse：像同时被悬停和按下一样鼓起，停到文字与勾都到齐再 0.6 s；已悬停时推一下膨胀弹簧。
    if (hovered_) {
        gx_.v += kPulseKickX;
        gy_.v += kPulseKickY;
    }
    settle_ = Swollen();
    // 按钮鼓起时被点亮，像在中心按了一下（GLOW）。
    Flash({0.0f, 0.0f}, Geometry().body, false);
    if (reset_after_ > 0.0f) {
        if (auto* w = WindowOf()) {
            std::weak_ptr<bool> alive = alive_;
            const int id = run_id_;
            Later(*w, reset_after_, [this, alive, id]() {
                const auto a = alive.lock();
                if (!a || !*a || id != run_id_ || state_ != ActionState::Success) return;
                SetState(ActionState::Idle);
            });
        }
    }
}

void ActionButton::Fail() {
    failed_ = true;
    SetState(ActionState::Idle);
    if (error_) error_();
}

void ActionButton::Reset() {
    ++run_id_;
    if (state_ == ActionState::Idle && !failed_) return;
    failed_ = false;
    SetState(ActionState::Idle);
}

// ---- 几何 ----

ActionButton::Frame ActionButton::Geometry() const {
    Frame f;
    const Metrics m = MetricsOf(size_);
    f.h = m.h;
    f.w = absolute_.w;
    f.cx = absolute_.x + f.w * 0.5f;
    f.cy = absolute_.y + absolute_.h * 0.5f;
    const float w = f.w, h = f.h;
    const float max_scale = 1.0f + 2.0f * kit::kMaxGrowPx / std::max(w, 1.0f);
    const float p = std::clamp(press_.x, -0.12f, 1.15f);
    f.sc = std::max(0.5f, scale_.x);
    const float k = Lerp(1.0f, std::min(kit::kPressScale, max_scale), p);
    const float grow = h * kit::kHoverGrow;
    const float t = std::clamp(drop_.x, 0.0f, 1.06f);
    const float pull = h * (1.0f + kDropletGap) * t;
    const float px = pull_.sx, py = pull_.sy;
    const float hy = (h * 0.5f) * k + grow * gy_.x;
    const float hx = ((w * 0.5f - pull * 0.5f) * k + grow * gx_.x) * px;
    const float ox = pull_.x.x, oy = pull_.y.x;
    const float body_x = (-pull * 0.5f) * k * px;
    f.body = CenterRect(f.cx + ox + body_x, f.cy + oy, hx, hy * py);
    if (t > 0.001f) {
        // 鼓起时液滴的端点略偏离本体的端点，两者合一时回到一起。
        const float drop_x = (w * 0.5f - h * 0.5f) * k + grow * Lerp(gx_.x - gy_.x, gx_.x * 0.5f, kit::Smooth(0.0f, 0.15f, t));
        const float r = hy * py;
        f.drop = CenterRect(f.cx + ox + drop_x * px, f.cy + oy, r, r);
        f.drop_r = r;
        // 融合桥随液滴离开打开、断开后合上；融回时只填两者之间的凹陷。
        const float bridge = h * 0.34f * py * kit::Smooth(0.0f, 0.15f, t) * (1.0f - kit::Smooth(0.8f, 1.0f, t));
        const float dip = std::hypot(hy * py, (pull * k * px) * 0.5f) - hy * py;
        f.k = Lerp(bridge, std::min(bridge, 4.0f * dip), closing_);
        f.has_drop = true;
    }
    if (bend_ > 0.0f) {
        const float by = bend_ * kBendAmount * 2.0f * kit::kHoverGrow;
        f.bend_x = 1.0f + (by * (gx_.x - bend_from_) * h) / std::max(w, 1.0f);
        f.bend_y = 1.0f + by * (gy_.x - bend_from_);
    }
    return f;
}

// ---- 弹簧 ----

bool ActionButton::TickMotion(float dt) {
    bool moving = GlassOf::TickMotion(dt);   // press_（含 pulse）、LIGHT、GLOW
    const bool still = MotionScale() <= 0.0f;
    const bool idle = state_ == ActionState::Idle;
    const float w = absolute_.w;
    const float max_scale = 1.0f + 2.0f * kit::kMaxGrowPx / std::max(w, 1.0f);
    if (still) {
        gx_.Snap(0.0f);
        gy_.Snap(0.0f);
        scale_.Snap(1.0f);
        drop_.Snap(idle ? 1.0f : 0.0f);
        closing_ = idle ? 0.0f : 1.0f;
        settle_ = nod_ = bend_ = 0.0f;
        nod_due_ = false;
        bend_from_ = hovered_ ? 1.0f : 0.0f;
        letters_t_ = icon_t_ = 99.0f;
        label_w_.t = spacer_.t = shift_.t = 1.0f;
        if (std::fabs(HostWidth() - laid_w_) > 0.01f) RelayoutParent();
        return state_ == ActionState::Pending;
    }
    const bool greeting = settle_ > 0.0f;
    settle_ = std::max(0.0f, settle_ - dt);
    const bool nodding = nod_ > 0.0f;
    nod_ = std::max(0.0f, nod_ - dt);
    const float hov = (hovered_ && Enabled()) || greeting || nodding ? 1.0f : 0.0f;
    const bool down = pressed_ || greeting;
    const float target = down ? std::min(kit::kPressScale, max_scale) : (hov > 0.0f ? std::min(kit::kHoverScale, max_scale) : 1.0f);
    moving = gx_.Step(hov, kit::kHoverX, dt) || moving;
    moving = gy_.Step(hov, kit::kHoverY, dt) || moving;
    moving = scale_.Step(target, kit::kPress, dt) || moving;
    // 液滴：idle 且没被按住时分开（按下的那一刻就开始融回）。
    const bool apart = idle && !pressed_;
    moving = drop_.Step(apart ? 1.0f : 0.0f, apart ? kDropletOut : kDropletIn, dt) || moving;
    closing_ = kit::Saturate(closing_ + (apart ? -1.0f : 1.0f) * dt * 12.0f);
    if (nod_due_ && (apart || drop_.x < kNodAt)) PlayNod();
    // 内容随 pulse 跟着玻璃拉伸，玻璃停稳后放开。
    bend_ = kit::Saturate(bend_ + ((greeting ? 1.0f : 0.0f) - bend_) * std::min(1.0f, dt * (greeting ? kBendIn : kBendOut)));
    if (!greeting && bend_ < 0.004f) bend_ = 0.0f;
    bend_from_ = kit::Saturate(bend_from_ + (hov - bend_from_) * std::min(1.0f, dt * (hov > bend_from_ ? kBendEven : kBendBack)));
    // PULL：按住拖动时跟随指针。
    const float ppx = pointer_.x - w * 0.5f, ppy = pointer_.y - absolute_.h * 0.5f;
    moving = pull_.Step(pressed_, ppx, ppy, down_at_.x, down_at_.y, w, absolute_.h, dt) || moving;
    // 文字、图标、宽度
    const float n = static_cast<float>(shown_.size());
    if (letters_t_ < kLetterTime + kLetterGap * n) {
        letters_t_ += dt;
        moving = true;
    }
    if (icon_t_ < kCheckDelay + kCheckDraw) {
        icon_t_ += dt;
        moving = true;
    }
    if (state_ == ActionState::Pending) {
        spin_ = std::fmod(spin_ + dt / kSpinTurn, 1.0f);
        moving = true;
    }
    bool sized = label_w_.Step(dt);
    sized = spacer_.Step(dt) || sized;
    moving = shift_.Step(dt) || moving;
    if (sized || std::fabs(HostWidth() - laid_w_) > 0.01f) {
        RelayoutParent();
        moving = true;
    }
    return moving || greeting || nodding || nod_due_ || bend_ > 0.0f;
}

// ---- 指针 / 键盘 ----

void ActionButton::OnMouseDown(lg::Point local, uint32_t) {
    if (!Enabled()) return;
    pointer_ = local;
    down_at_ = {local.x - absolute_.w * 0.5f, local.y - absolute_.h * 0.5f};
    BeginPress(local, absolute_, true);
}

void ActionButton::OnMouseMove(lg::Point local, uint32_t buttons) {
    GlassOf::OnMouseMove(local, buttons);
    if (pressed_) Animate();
}

void ActionButton::OnMouseUp(lg::Point local, uint32_t) {
    if (!pressed_) return;
    EndPress();
    if (LocalInside(absolute_, local)) Run();
}

bool ActionButton::OnKey(uint32_t vk) {
    if (vk == kVkReturn || vk == kVkSpace) {
        if (Enabled() && state_ == ActionState::Idle) Flash({0.0f, 0.0f}, absolute_, false);
        return AutomationInvoke();
    }
    return false;
}

bool ActionButton::AutomationInvoke() {
    if (!Enabled() || state_ != ActionState::Idle) return false;
    Run();
    return true;
}

// ---- 绘制 ----

lg::Color ActionButton::InkColor(const lg::Theme& theme) const {
    lg::Color c = ink_;
    if (c.a <= 0.0f) {
        const lg::Material m = ResolveMaterial();
        if (m.tinted && m.color.a > 0.0f) {
            const float lum = 0.2126f * m.color.r + 0.7152f * m.color.g + 0.0722f * m.color.b;
            c = lum > 0.6f ? neutral::k900 : lg::Color{1.0f, 1.0f, 1.0f, 1.0f};
        } else {
            c = GlassInk(theme);
        }
    }
    if (!Enabled()) c.a *= 0.4f;
    return c;
}

int ActionButton::PushContent(lg::Painter& painter, const Frame& f) const {
    // 内容随宿主缩放并跟着 PULL 走（网站对整个按钮写 CSS scale / translate）。
    int pushed = 0;
    if (std::fabs(pull_.x.x) > 1e-3f || std::fabs(pull_.y.x) > 1e-3f) {
        painter.PushTranslate(pull_.x.x, pull_.y.x);
        ++pushed;
    }
    painter.PushScale({f.cx, f.cy}, f.sc * pull_.sx, f.sc * pull_.sy);
    return pushed + 1;
}

void ActionButton::PaintLabel(lg::Painter& painter, const lg::Theme& theme, const Frame& f, bool prepare) {
    const Metrics m = MetricsOf(size_);
    const std::wstring& label = LabelText();
    if (shown_ != label) {
        shown_ = label;
        chars_.clear();
        chars_.resize(label.size());
        char_x_.assign(label.size(), 0.0f);
        for (size_t i = 0; i < label.size(); ++i) {
            chars_[i].Set(std::wstring_view(label).substr(i, 1), m.font, 600);
            if (i > 0) {
                probe_.Set(std::wstring_view(label).substr(0, i), m.font, 600);
                char_x_[i] = probe_.Size().w;
            }
        }
    }
    const lg::Color ink = InkColor(theme);
    const lg::Color back = Surface(theme);
    const float lw = label_w_.Value();
    const float x0 = absolute_.x + m.pl;
    // 文字框比文字宽出 8px 渐隐（网站 -m-4 p-4 + mask）：宽度缓动时超出的字被裁掉。
    const lg::Rect box{x0 - 8.0f, absolute_.y - 8.0f, lw + 16.0f, absolute_.h + 16.0f};
    const bool bent = std::fabs(f.bend_x - 1.0f) > 1e-4f || std::fabs(f.bend_y - 1.0f) > 1e-4f;
    if (bent) painter.PushScale({x0 + lw * 0.5f, f.cy}, f.bend_x, f.bend_y);
    if (!prepare) painter.PushClip(box);
    probe_.Set(label, m.font, 600);
    const float ty = f.cy - probe_.Size().h * 0.5f;
    for (size_t i = 0; i < chars_.size(); ++i) {
        if (label[i] == L' ') continue;
        float e = 1.0f;
        if (touched_) e = EaseStrong((letters_t_ - kLetterGap * static_cast<float>(i)) / kLetterTime);
        if (e <= 0.002f) continue;
        // 每个字从暗处（brightness 0）淡入。
        const lg::Color c{ink.r * e, ink.g * e, ink.b * e, ink.a * e};
        const lg::Point at{x0 + char_x_[i], ty};
        if (prepare) chars_[i].Prepare(painter, at, c, back);
        else chars_[i].Draw(painter, at, c, back);
    }
    if (!prepare) painter.PopClip();
    if (bent) painter.PopTransform();
}

void ActionButton::PaintIcon(lg::Painter& painter, const lg::Theme& theme, const Frame& f) {
    const Metrics m = MetricsOf(size_);
    const lg::Color ink = InkColor(theme);
    // 液滴盒子 h × h 贴在宿主右端；合一后左移 3px。
    const float cx = absolute_.x + absolute_.w - m.h * 0.5f - kMergedShift * shift_.Value();
    const float cy = f.cy;
    const bool bent = std::fabs(f.bend_x - 1.0f) > 1e-4f || std::fabs(f.bend_y - 1.0f) > 1e-4f;
    if (bent) painter.PushScale({cx, cy}, f.bend_x, f.bend_y);
    // 更换时从下方 4px、透明处升起（glass-in，quick 0.25 s）。
    const float e = touched_ ? EaseStrong(icon_t_ / kRise) : 1.0f;
    const float dy = 4.0f * (1.0f - e);
    lg::Color c = ink;
    c.a *= e;
    const float s = m.icon / 24.0f;   // 24 视口
    auto P = [&](float x, float y) { return lg::Point{cx + (x - 12.0f) * s, cy + dy + (y - 12.0f) * s}; };
    if (state_ == ActionState::Pending) {
        // M21 12 a9 9 0 1 1 -6.22 -8.56：从 0° 顺时针 288°，0.8 s 转一圈。
        painter.DrawArc({cx, cy + dy}, 9.0f * s, spin_ * 360.0f, 288.0f, c, 2.5f * s);
    } else if (state_ == ActionState::Success) {
        // 勾自己画出来（stroke-dasharray 25，.12 s 后 .42 s）。
        const float u = touched_ ? EaseDraw((icon_t_ - kCheckDelay) / kCheckDraw) : 1.0f;
        const lg::Point a = P(4.5f, 12.75f), b = P(10.5f, 18.75f), d = P(19.5f, 5.25f);
        const float l1 = std::hypot(b.x - a.x, b.y - a.y), l2 = std::hypot(d.x - b.x, d.y - b.y);
        float len = u * (l1 + l2);
        if (len > 0.01f) {
            if (len <= l1) {
                const lg::Point e1{a.x + (b.x - a.x) * len / l1, a.y + (b.y - a.y) * len / l1};
                const lg::Point pts[2] = {a, e1};
                painter.StrokeOpenPolyline(pts, 2, c, 2.5f * s);
            } else {
                len -= l1;
                const lg::Point e2{b.x + (d.x - b.x) * len / l2, b.y + (d.y - b.y) * len / l2};
                const lg::Point pts[3] = {a, b, e2};
                painter.StrokeOpenPolyline(pts, 3, c, 2.5f * s);
            }
        }
    } else if (icon_ != lg::Icon::None) {
        DrawIcon(painter, icon_, {cx - m.icon * 0.5f, cy + dy - m.icon * 0.5f, m.icon, m.icon}, c);
    } else {
        // 箭头：M4 12h14、m11 5 7 7-7 7（头更重，整体左移一格才在视觉上居中）。
        const lg::Point shaft[2] = {P(4.0f, 12.0f), P(18.0f, 12.0f)};
        const lg::Point head[3] = {P(11.0f, 5.0f), P(18.0f, 12.0f), P(11.0f, 19.0f)};
        painter.StrokeOpenPolyline(shaft, 2, c, 2.0f * s);
        painter.StrokeOpenPolyline(head, 3, c, 2.0f * s);
    }
    if (bent) painter.PopTransform();
}

void ActionButton::Prepare(lg::Painter& painter, const lg::Theme& theme) {
    const Frame f = Geometry();
    const int pushed = PushContent(painter, f);
    PaintLabel(painter, theme, f, true);
    for (int i = 0; i < pushed; ++i) painter.PopTransform();
}

void ActionButton::Draw(lg::Painter& painter, const lg::Theme& theme) {
    const Frame f = Geometry();
    const bool dark = IsDarkTheme(theme);
    const GlassShape body{f.body, f.body.h * 0.5f};
    const GlassShape drop{f.drop, f.drop_r};
    GlassPaint g;
    g.shape = body;
    g.material = ResolveMaterial();
    g.rest_height = f.h;
    g.press = press_.x;
    g.dark = dark;
    g.surface = Surface(theme);
    g.alpha = Enabled() ? 1.0f : 0.4f;
    FillLight(g, f.body, dark);
    if (f.has_drop) {
        g.neighbors = &drop;
        g.neighbor_count = 1;
        g.smooth_k = f.k;
    }
    PaintGlass(painter, *this, g);
    if (f.has_drop) {
        GlassPaint d = g;
        d.shape = drop;
        d.neighbors = &body;
        d.neighbor_count = 1;
        // 光的位置相对各自玻璃中心。
        const float dx = (f.body.x + f.body.w * 0.5f) - (f.drop.x + f.drop.w * 0.5f);
        d.light.glow.x += dx;
        d.light.light.x += dx;
        PaintGlass(painter, *this, d);
    }
    const int pushed = PushContent(painter, f);
    PaintLabel(painter, theme, f, false);
    PaintIcon(painter, theme, f);
    for (int i = 0; i < pushed; ++i) painter.PopTransform();
    if (FocusVisible()) {
        const lg::Rect r{absolute_.x, absolute_.y, absolute_.w, absolute_.h};
        DrawFocusRing(painter, r, r.h * 0.5f, 2.0f, true);
    }
}

}  // namespace lg
